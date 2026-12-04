#include "hmi_wifi_reserve.h"

#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>
#include <unistd.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "../../protocol/wifi_hmi/wifi_hmi_proto.h"

static const char *TAG = "hmi_wifi_reserve";

#define HMI_WIFI_RESERVE_STACK 4096
#define HMI_WIFI_RESERVE_PRIO  4
#define HMI_WIFI_RESERVE_RXBUF (WIFI_HMI_FRAME_MAX_PAYLOAD + WIFI_HMI_FRAME_OVERHEAD + 16)

static char s_host[64] = "192.168.4.1";
static uint16_t s_port = 3333;
static volatile bool s_running;
static TaskHandle_t s_task;
static int s_sock = -1;
static hmi_wifi_reserve_rx_cb_t s_rx_cb;

static void client_task(void *arg)
{
    (void)arg;
    while (s_running) {
        struct hostent *he = gethostbyname(s_host);
        if (!he) { vTaskDelay(pdMS_TO_TICKS(2000)); continue; }

        int sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock < 0) { vTaskDelay(pdMS_TO_TICKS(2000)); continue; }

        struct sockaddr_in addr = {0};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(s_port);
        memcpy(&addr.sin_addr, he->h_addr, he->h_length);

        if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
            close(sock);
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }
        s_sock = sock;
        ESP_LOGI(TAG, "connected to %s:%u", s_host, s_port);

        uint8_t buf[HMI_WIFI_RESERVE_RXBUF];
        wifi_hmi_parser_t parser;
        wifi_hmi_parser_init(&parser);
        while (s_running) {
            int n = recv(sock, buf, sizeof(buf), 0);
            if (n <= 0) break;
            int done = wifi_hmi_parser_feed(&parser, buf, (size_t)n);
            if (done > 0 && s_rx_cb) {
                s_rx_cb(parser.payload, parser.payload_len);
                wifi_hmi_parser_init(&parser);
            }
        }
        close(sock);
        s_sock = -1;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    vTaskDelete(NULL);
}

esp_err_t hmi_wifi_reserve_init(const char *host, uint16_t port)
{
    if (host && host[0]) {
        strncpy(s_host, host, sizeof(s_host) - 1);
        s_host[sizeof(s_host) - 1] = '\0';
    }
    if (port) s_port = port;
    if (s_running) return ESP_OK;
    s_running = true;
    BaseType_t rc = xTaskCreate(client_task, "hmi_wifi_res", HMI_WIFI_RESERVE_STACK,
                                NULL, HMI_WIFI_RESERVE_PRIO, &s_task);
    if (rc != pdPASS) { s_running = false; return ESP_ERR_NO_MEM; }
    return ESP_OK;
}

void hmi_wifi_reserve_stop(void)
{
    s_running = false;
    if (s_sock >= 0) { close(s_sock); s_sock = -1; }
    if (s_task) { vTaskDelay(pdMS_TO_TICKS(50)); s_task = NULL; }
}

bool hmi_wifi_reserve_connected(void) { return s_sock >= 0; }

esp_err_t hmi_wifi_reserve_send(const uint8_t *payload, size_t payload_len)
{
    if (s_sock < 0) return ESP_ERR_INVALID_STATE;
    uint8_t frame[WIFI_HMI_FRAME_MAX_PAYLOAD + WIFI_HMI_FRAME_OVERHEAD];
    size_t flen = 0;
    if (!wifi_hmi_frame_encode(frame, &flen, payload, payload_len)) return ESP_ERR_INVALID_SIZE;
    size_t sent = 0;
    while (sent < flen) {
        int n = send(s_sock, frame + sent, flen - sent, 0);
        if (n <= 0) return ESP_FAIL;
        sent += (size_t)n;
    }
    return ESP_OK;
}

void hmi_wifi_reserve_set_rx_callback(hmi_wifi_reserve_rx_cb_t cb) { s_rx_cb = cb; }