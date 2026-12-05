#include "hmi_wifi_reserve.h"

#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>
#include <unistd.h>

#include "esp_log.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "wifi_hmi/wifi_hmi_proto.h"

static const char *TAG = "hmi_wifi_reserve";

#define HMI_WIFI_RESERVE_STACK 8192
#define HMI_WIFI_RESERVE_PRIO  4
#define HMI_WIFI_RESERVE_RXBUF (WIFI_HMI_FRAME_MAX_PAYLOAD + WIFI_HMI_FRAME_OVERHEAD + 16)

static char s_host[64] = "192.168.4.1";
static uint16_t s_port = 3333;
static volatile bool s_running;
static TaskHandle_t s_task;
static int s_sock = -1;
static hmi_wifi_reserve_rx_cb_t s_rx_cb;

/* The receive buffer (2069 B) and the streaming parser (2060 B, it embeds a
 * 2047-byte payload) used to live on the task stack: 4129 B of locals on a
 * 4096 B stack. The task overflowed on entry, smashed the heap and lwIP
 * aborted later in sys_sem_signal() (xSemaphoreGive on a clobbered handle).
 * There is exactly one client task, so file scope is enough. */
static uint8_t s_rx_buf[HMI_WIFI_RESERVE_RXBUF];
static wifi_hmi_parser_t s_parser;

/* The configured peer is normally a plain IPv4 literal, so resolve it without
 * lwIP's DNS path (gethostbyname allocates a semaphore and talks to the tcpip
 * thread for every call). Only real host names go through gethostbyname. */
static bool resolve_host(struct in_addr *out)
{
    esp_ip4_addr_t ip4;
    if (esp_netif_str_to_ip4(s_host, &ip4) == ESP_OK) {
        out->s_addr = ip4.addr;
        return true;
    }
    struct hostent *he = gethostbyname(s_host);
    if (!he || he->h_addrtype != AF_INET || !he->h_addr ||
        he->h_length != (int)sizeof(out->s_addr)) {
        return false;
    }
    memcpy(out, he->h_addr, sizeof(out->s_addr));
    return true;
}

static void client_task(void *arg)
{
    (void)arg;
    while (s_running) {
        struct sockaddr_in addr = {0};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(s_port);
        if (!resolve_host(&addr.sin_addr)) { vTaskDelay(pdMS_TO_TICKS(2000)); continue; }

        int sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock < 0) { vTaskDelay(pdMS_TO_TICKS(2000)); continue; }

        if (connect(sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
            close(sock);
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }
        s_sock = sock;
        ESP_LOGI(TAG, "connected to %s:%u", s_host, s_port);

        wifi_hmi_parser_init(&s_parser);
        while (s_running) {
            int n = recv(sock, s_rx_buf, sizeof(s_rx_buf), 0);
            if (n <= 0) break;
            int done = wifi_hmi_parser_feed(&s_parser, s_rx_buf, (size_t)n);
            if (done > 0 && s_rx_cb) {
                s_rx_cb(s_parser.payload, s_parser.payload_len);
                wifi_hmi_parser_init(&s_parser);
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