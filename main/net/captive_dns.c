#include "captive_dns.h"
#include "captive_dns_logic.h"
#include "net/wifi_prov.h"
#include "core/mem_attr.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

#include <string.h>

static const char *TAG = "CAPTIVE_DNS";

#define CAPTIVE_DNS_PORT      53
#define CAPTIVE_DNS_RECV_MS   500
#define CAPTIVE_DNS_TASK_STACK 4096

static const uint8_t AP_IP4[4] = {192, 168, 4, 1};

static LARGE_BSS_ATTR uint8_t s_rx[CAPTIVE_DNS_MAX_PACKET];
static LARGE_BSS_ATTR uint8_t s_tx[CAPTIVE_DNS_MAX_PACKET];

static bool setup_mode_active(void)
{
    wifi_state_t st = wifi_prov_state();
    return st == WIFI_STATE_PROVISIONING || st == WIFI_STATE_FALLBACK_AP;
}

static int open_dns_socket(void)
{
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
    if (sock < 0) return -1;

    struct timeval tv = {
        .tv_sec = 0,
        .tv_usec = CAPTIVE_DNS_RECV_MS * 1000,
    };
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(CAPTIVE_DNS_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(sock);
        return -1;
    }
    return sock;
}

static void captive_dns_task(void *arg)
{
    (void)arg;
    int sock = -1;

    for (;;) {
        if (!setup_mode_active()) {
            if (sock >= 0) {
                close(sock);
                sock = -1;
                ESP_LOGI(TAG, "stopped: setup mode is off");
            }
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }

        if (sock < 0) {
            sock = open_dns_socket();
            if (sock < 0) {
                ESP_LOGW(TAG, "cannot bind UDP %d, retry", CAPTIVE_DNS_PORT);
                vTaskDelay(pdMS_TO_TICKS(2000));
                continue;
            }
            ESP_LOGI(TAG, "listening on UDP %d for setup clients", CAPTIVE_DNS_PORT);
        }

        struct sockaddr_in from;
        socklen_t from_len = sizeof(from);
        int n = recvfrom(sock, s_rx, sizeof(s_rx), 0,
                         (struct sockaddr *)&from, &from_len);
        if (n <= 0) continue;   /* таймаут приёма: снова проверяем режим */

        uint8_t client[4];
        memcpy(client, &from.sin_addr.s_addr, sizeof(client));
        if (!captive_dns_is_ap_client(client)) continue;

        size_t len = captive_dns_build_reply(s_rx, (size_t)n, s_tx, sizeof(s_tx), AP_IP4);
        if (len > 0) {
            sendto(sock, s_tx, len, 0, (struct sockaddr *)&from, from_len);
        }
    }
}

esp_err_t captive_dns_init(void)
{
    BaseType_t ok = xTaskCreatePinnedToCoreWithCaps(
        captive_dns_task, "captive_dns", CAPTIVE_DNS_TASK_STACK, NULL, 2, NULL, 0,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (ok != pdPASS) {
        ok = xTaskCreatePinnedToCore(captive_dns_task, "captive_dns",
                                     CAPTIVE_DNS_TASK_STACK, NULL, 2, NULL, 0);
    }
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "task create failed: captive portal DNS disabled");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
