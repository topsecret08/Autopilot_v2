#include "wifi_reserve.h"

#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <unistd.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "wifi_hmi/wifi_hmi_proto.h"

static const char *TAG = "wifi_reserve";

#define WIFI_RESERVE_PORT     3333
#define WIFI_RESERVE_STACK    4096
#define WIFI_RESERVE_PRIO     4
#define WIFI_RESERVE_RXBUF    (WIFI_HMI_FRAME_MAX_PAYLOAD + WIFI_HMI_FRAME_OVERHEAD + 16)

static volatile bool s_running;
static TaskHandle_t s_task;
static int s_listen_sock = -1;
static int s_client_sock = -1;
static wifi_reserve_rx_cb_t s_rx_cb;

static void dispatch_frame(const uint8_t *payload, size_t payload_len, void *ctx)
{
    (void)ctx;
    if (s_rx_cb) s_rx_cb(payload, payload_len);
}

static void handle_client(int sock)
{
    uint8_t buf[WIFI_RESERVE_RXBUF];
    wifi_hmi_parser_t parser;
    wifi_hmi_parser_init(&parser);

    while (s_running) {
        int n = recv(sock, buf, sizeof(buf), 0);
        if (n <= 0) {
            if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
                ESP_LOGW(TAG, "recv error: %d", errno);
            }
            break;
        }
        /* One recv() may carry several frames (the controller answers a poll
         * with the whole telemetry snapshot); feed_all keeps the parser state
         * and delivers every one of them. */
        (void)wifi_hmi_parser_feed_all(&parser, buf, (size_t)n, dispatch_frame, NULL);
    }
    close(sock);
    s_client_sock = -1;
}

static void server_task(void *arg)
{
    (void)arg;
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(WIFI_RESERVE_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    s_listen_sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s_listen_sock < 0) {
        ESP_LOGE(TAG, "socket() failed");
        s_running = false;
        vTaskDelete(NULL);
        return;
    }
    int opt = 1;
    setsockopt(s_listen_sock, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    if (bind(s_listen_sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        ESP_LOGE(TAG, "bind() failed");
        close(s_listen_sock); s_listen_sock = -1;
        s_running = false;
        vTaskDelete(NULL);
        return;
    }
    if (listen(s_listen_sock, 1) != 0) {
        ESP_LOGE(TAG, "listen() failed");
        close(s_listen_sock); s_listen_sock = -1;
        s_running = false;
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGI(TAG, "TCP server listening on port %d", WIFI_RESERVE_PORT);

    while (s_running) {
        struct sockaddr_in caddr = {0};
        socklen_t clen = sizeof(caddr);
        int csock = accept(s_listen_sock, (struct sockaddr *)&caddr, &clen);
        if (csock < 0) {
            if (s_running) vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        /* The telemetry mirror is sent from the CAN task; a peer that stops
         * reading must not block it for the lwIP send timeout. */
        struct timeval io_tv = { .tv_sec = 0, .tv_usec = 200 * 1000 };
        (void)setsockopt(csock, SOL_SOCKET, SO_SNDTIMEO, &io_tv, sizeof(io_tv));

        s_client_sock = csock;
        handle_client(csock);
    }

    if (s_listen_sock >= 0) { close(s_listen_sock); s_listen_sock = -1; }
    vTaskDelete(NULL);
}

esp_err_t wifi_reserve_server_start(void)
{
    if (s_running) return ESP_OK;
    s_running = true;
    BaseType_t rc = xTaskCreate(server_task, "wifi_reserve", WIFI_RESERVE_STACK,
                                NULL, WIFI_RESERVE_PRIO, &s_task);
    if (rc != pdPASS) {
        s_running = false;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void wifi_reserve_server_stop(void)
{
    s_running = false;
    if (s_client_sock >= 0) { close(s_client_sock); s_client_sock = -1; }
    if (s_listen_sock >= 0) { close(s_listen_sock); s_listen_sock = -1; }
    if (s_task) { vTaskDelay(pdMS_TO_TICKS(50)); s_task = NULL; }
}

bool wifi_reserve_server_running(void) { return s_running; }

bool wifi_reserve_client_connected(void) { return s_client_sock >= 0; }

esp_err_t wifi_reserve_send(const uint8_t *payload, size_t payload_len)
{
    uint8_t frame[WIFI_HMI_FRAME_MAX_PAYLOAD + WIFI_HMI_FRAME_OVERHEAD];
    size_t flen = 0;
    if (!wifi_hmi_frame_encode(frame, &flen, payload, payload_len)) return ESP_ERR_INVALID_SIZE;
    int sock = s_client_sock;
    if (sock < 0) return ESP_ERR_INVALID_STATE;
    size_t sent = 0;
    while (sent < flen) {
        int n = send(sock, frame + sent, flen - sent, 0);
        if (n <= 0) {
            /* Drop the peer so the client loop reconnects instead of leaving a
             * half-dead socket behind; handle_client() owns the close(). The
             * flag also keeps later telemetry mirrors from blocking on it. */
            s_client_sock = -1;
            (void)shutdown(sock, SHUT_RDWR);
            return ESP_FAIL;
        }
        sent += (size_t)n;
    }
    return ESP_OK;
}

void wifi_reserve_set_rx_callback(wifi_reserve_rx_cb_t cb) { s_rx_cb = cb; }