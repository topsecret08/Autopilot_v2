#include "wifi_reserve.h"

#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <unistd.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "core/mem_attr.h"

#include "wifi_hmi/wifi_hmi_proto.h"

static const char *TAG = "wifi_reserve";

#define WIFI_RESERVE_PORT     3333
#define WIFI_RESERVE_STACK    4096
#define WIFI_RESERVE_PRIO     4
#define WIFI_RESERVE_RXBUF    (WIFI_HMI_FRAME_MAX_PAYLOAD + WIFI_HMI_FRAME_OVERHEAD + 16)
#define WIFI_RESERVE_TXBUF    (WIFI_HMI_FRAME_MAX_PAYLOAD + WIFI_HMI_FRAME_OVERHEAD)

static volatile bool s_running;
static TaskHandle_t s_task;
static int s_listen_sock = -1;
static int s_client_sock = -1;
static SemaphoreHandle_t s_sock_mtx;
static SemaphoreHandle_t s_tx_mtx;
static wifi_reserve_rx_cb_t s_rx_cb;

/* Large receive/transmit buffers live in PSRAM (LARGE_BSS_ATTR), not on the
 * task stack. Previously handle_client() alone used 4176 bytes on a 4096-byte
 * stack, and every reply added a 2096-byte frame buffer. */
static LARGE_BSS_ATTR uint8_t s_rx_buf[WIFI_RESERVE_RXBUF];
static LARGE_BSS_ATTR uint8_t s_tx_buf[WIFI_RESERVE_TXBUF];
static LARGE_BSS_ATTR wifi_hmi_parser_t s_parser;

static void dispatch_frame(const uint8_t *payload, size_t payload_len, void *ctx)
{
    (void)ctx;
    if (s_rx_cb) s_rx_cb(payload, payload_len);
}

static int client_socket_get(void)
{
    if (!s_sock_mtx) return -1;
    xSemaphoreTake(s_sock_mtx, portMAX_DELAY);
    int sock = s_client_sock;
    xSemaphoreGive(s_sock_mtx);
    return sock;
}

static void client_socket_set(int sock)
{
    if (!s_sock_mtx) { s_client_sock = sock; return; }
    xSemaphoreTake(s_sock_mtx, portMAX_DELAY);
    s_client_sock = sock;
    xSemaphoreGive(s_sock_mtx);
}

static void handle_client(int sock)
{
    wifi_hmi_parser_init(&s_parser);
    int64_t last_rx = esp_timer_get_time();
    while (s_running) {
        int n = recv(sock, s_rx_buf, sizeof(s_rx_buf), 0);
        if (n > 0) last_rx = esp_timer_get_time();
        if (n <= 0) {
            if (n < 0 && errno == EAGAIN && s_running) {
                if (esp_timer_get_time() - last_rx > 10000000LL) {
                    ESP_LOGW(TAG, "HMI idle timeout, closing socket");
                    break;
                }
                continue;
            }
            if (n < 0 && errno != EWOULDBLOCK && errno != EINTR) {
                ESP_LOGW(TAG, "recv error: %d", errno);
            }
            break;
        }
        (void)wifi_hmi_parser_feed_all(&s_parser, s_rx_buf, (size_t)n,
                                       dispatch_frame, NULL);
    }
    if (client_socket_get() == sock) client_socket_set(-1);
    close(sock);
}

static void server_task(void *arg)
{
    (void)arg;
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(WIFI_RESERVE_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    int ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls < 0) {
        ESP_LOGE(TAG, "socket() failed");
        s_running = false;
        s_task = NULL;
        vTaskDelete(NULL);
        return;
    }
    int opt = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    s_listen_sock = ls;

    if (bind(ls, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
        listen(ls, 1) != 0) {
        ESP_LOGE(TAG, "bind/listen failed");
        close(ls);
        s_listen_sock = -1;
        s_running = false;
        s_task = NULL;
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGI(TAG, "TCP server listening on port %d", WIFI_RESERVE_PORT);

    while (s_running) {
        struct sockaddr_in caddr = {0};
        socklen_t clen = sizeof(caddr);
        int csock = accept(ls, (struct sockaddr *)&caddr, &clen);
        if (csock < 0) {
            if (!s_running) break;
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        struct timeval rcv_tv = { .tv_sec = 0, .tv_usec = 500 * 1000 };
        struct timeval snd_tv = { .tv_sec = 0, .tv_usec = 200 * 1000 };
        (void)setsockopt(csock, SOL_SOCKET, SO_RCVTIMEO, &rcv_tv, sizeof(rcv_tv));
        (void)setsockopt(csock, SOL_SOCKET, SO_SNDTIMEO, &snd_tv, sizeof(snd_tv));
        client_socket_set(csock);
        handle_client(csock);
    }

    if (ls >= 0) close(ls);
    s_listen_sock = -1;
    s_task = NULL;
    vTaskDelete(NULL);
}

esp_err_t wifi_reserve_server_start(void)
{
    if (s_running) return ESP_OK;
    if (!s_sock_mtx) s_sock_mtx = xSemaphoreCreateMutex();
    if (!s_tx_mtx) s_tx_mtx = xSemaphoreCreateMutex();
    if (!s_sock_mtx || !s_tx_mtx) return ESP_ERR_NO_MEM;
    s_running = true;
    BaseType_t rc = xTaskCreate(server_task, "wifi_reserve", WIFI_RESERVE_STACK,
                                NULL, WIFI_RESERVE_PRIO, &s_task);
    if (rc != pdPASS) {
        s_running = false;
        s_task = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void wifi_reserve_server_stop(void)
{
    s_running = false;
    if (s_sock_mtx) xSemaphoreTake(s_sock_mtx, portMAX_DELAY);
    int csock = s_client_sock;
    int ls = s_listen_sock;
    if (csock >= 0) (void)shutdown(csock, SHUT_RDWR);
    if (ls >= 0) (void)shutdown(ls, SHUT_RDWR);
    if (s_sock_mtx) xSemaphoreGive(s_sock_mtx);
    /* Socket owner closes descriptors in its task; wait briefly for exit. */
    for (int i = 0; i < 200 && s_task; ++i) vTaskDelay(pdMS_TO_TICKS(10));
    if (s_task) {
        ESP_LOGW(TAG, "server task did not stop in time");
        s_task = NULL;
    }
}

bool wifi_reserve_server_running(void) { return s_running; }

bool wifi_reserve_client_connected(void) { return client_socket_get() >= 0; }

int wifi_reserve_stack_min_bytes(void)
{
    if (!s_task) return -1;
    return (int)uxTaskGetStackHighWaterMark(s_task);
}

esp_err_t wifi_reserve_send(const uint8_t *payload, size_t payload_len)
{
    if (!s_tx_mtx) return ESP_ERR_INVALID_STATE;
    if (xSemaphoreTake(s_tx_mtx, pdMS_TO_TICKS(1000)) != pdTRUE)
        return ESP_ERR_TIMEOUT;
    size_t flen = 0;
    esp_err_t err = ESP_OK;
    int sock = client_socket_get();
    if (sock < 0) {
        err = ESP_ERR_INVALID_STATE;
    } else if (!wifi_hmi_frame_encode(s_tx_buf, &flen, payload, payload_len)) {
        err = ESP_ERR_INVALID_SIZE;
    } else {
        size_t sent = 0;
        while (sent < flen) {
            int n = send(sock, s_tx_buf + sent, flen - sent, 0);
            if (n <= 0) {
                err = ESP_FAIL;
                if (client_socket_get() == sock) client_socket_set(-1);
                (void)shutdown(sock, SHUT_RDWR);
                break;
            }
            sent += (size_t)n;
        }
    }
    xSemaphoreGive(s_tx_mtx);
    return err;
}

void wifi_reserve_set_rx_callback(wifi_reserve_rx_cb_t cb) { s_rx_cb = cb; }
