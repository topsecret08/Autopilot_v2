#include "hmi_wifi_reserve.h"

#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netdb.h>
#include <unistd.h>

#include "esp_log.h"
#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "wifi_hmi/wifi_hmi_proto.h"

static const char *TAG = "hmi_wifi_reserve";

#define HMI_WIFI_RESERVE_STACK 8192
#define HMI_WIFI_RESERVE_PRIO  4
#define HMI_WIFI_RESERVE_RXBUF (WIFI_HMI_FRAME_MAX_PAYLOAD + WIFI_HMI_FRAME_OVERHEAD + 16)
#define HMI_WIFI_RESERVE_IO_TIMEOUT_MS 1000
#define HMI_WIFI_RESERVE_CONNECT_TIMEOUT_S 3
#define HMI_WIFI_RESERVE_RETRY_MS 2000
#define HMI_WIFI_RESERVE_STOP_WAIT_MS 5000

/* Empty = no peer configured. The previous default (192.168.4.1) is the HMI's
 * own SoftAP address, so the client connected to itself and never reached a
 * controller. The host comes from NVS via hmi_link_cfg. */
static char s_host[64] = "";
static uint16_t s_port = 3333;
static volatile bool s_running;
static TaskHandle_t s_task;
static int s_sock = -1;
static SemaphoreHandle_t s_sock_mutex;
static hmi_wifi_reserve_rx_cb_t s_rx_cb;

/* The receive buffer (2069 B) and the streaming parser (2060 B, it embeds a
 * 2047-byte payload) used to live on the task stack: 4129 B of locals on a
 * 4096 B stack. The task overflowed on entry, smashed the heap and lwIP
 * aborted later in sys_sem_signal() (xSemaphoreGive on a clobbered handle).
 * There is exactly one client task, so file scope is enough. */
static uint8_t s_rx_buf[HMI_WIFI_RESERVE_RXBUF];
static wifi_hmi_parser_t s_parser;
/* ???????? ????????????? s_sock_mutex; ????? ??????? ?? ????? ??????. */
static uint8_t s_tx_buf[WIFI_HMI_FRAME_MAX_PAYLOAD + WIFI_HMI_FRAME_OVERHEAD];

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

/* connect() has no SO_*TIMEO equivalent, so dial non-blocking with select()
 * bounded by HMI_WIFI_RESERVE_CONNECT_TIMEOUT_S; otherwise a dead peer would
 * keep the task blocked for the lwIP connect timeout and stop() could never
 * join it. */
static bool connect_with_timeout(int sock, const struct sockaddr *addr, socklen_t addr_len)
{
    int flags = fcntl(sock, F_GETFL, 0);
    if (flags < 0) return false;
    if (fcntl(sock, F_SETFL, flags | O_NONBLOCK) != 0) return false;

    bool ok = false;
    if (connect(sock, addr, addr_len) == 0) {
        ok = true;
    } else if (errno == EINPROGRESS) {
        fd_set wf;
        FD_ZERO(&wf);
        FD_SET(sock, &wf);
        struct timeval tv = { .tv_sec = HMI_WIFI_RESERVE_CONNECT_TIMEOUT_S, .tv_usec = 0 };
        int rc = select(sock + 1, NULL, &wf, NULL, &tv);
        if (rc > 0) {
            int so_err = 0;
            socklen_t len = sizeof(so_err);
            if (getsockopt(sock, SOL_SOCKET, SO_ERROR, &so_err, &len) == 0 && so_err == 0) {
                ok = true;
            } else {
                errno = so_err;
            }
        } else if (rc == 0) {
            errno = ETIMEDOUT;
        }
    }

    (void)fcntl(sock, F_SETFL, flags);
    return ok;
}

static void dispatch_frame(const uint8_t *payload, size_t payload_len, void *ctx)
{
    (void)ctx;
    if (s_rx_cb) s_rx_cb(payload, payload_len);
}

static void client_task(void *arg)
{
    (void)arg;
    while (s_running) {
        struct sockaddr_in addr = {0};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(s_port);
        if (!resolve_host(&addr.sin_addr)) {
            ESP_LOGW(TAG, "cannot resolve peer '%s'", s_host);
            vTaskDelay(pdMS_TO_TICKS(HMI_WIFI_RESERVE_RETRY_MS));
            continue;
        }

        int sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (sock < 0) {
            ESP_LOGW(TAG, "socket() failed: errno=%d", errno);
            vTaskDelay(pdMS_TO_TICKS(HMI_WIFI_RESERVE_RETRY_MS));
            continue;
        }

        /* Bounded blocking so recv() wakes up and the loop can notice stop(). */
        struct timeval io_tv = {
            .tv_sec = HMI_WIFI_RESERVE_IO_TIMEOUT_MS / 1000,
            .tv_usec = (HMI_WIFI_RESERVE_IO_TIMEOUT_MS % 1000) * 1000,
        };
        (void)setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &io_tv, sizeof(io_tv));
        (void)setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &io_tv, sizeof(io_tv));

        if (!connect_with_timeout(sock, (struct sockaddr *)&addr, sizeof(addr))) {
            ESP_LOGW(TAG, "connect %s:%u failed: errno=%d", s_host, (unsigned)s_port, errno);
            close(sock);
            if (!s_running) break;
            vTaskDelay(pdMS_TO_TICKS(HMI_WIFI_RESERVE_RETRY_MS));
            continue;
        }

        if (xSemaphoreTake(s_sock_mutex, portMAX_DELAY) == pdTRUE) {
            s_sock = sock;
            xSemaphoreGive(s_sock_mutex);
        }
        ESP_LOGI(TAG, "connected to %s:%u", s_host, (unsigned)s_port);

        wifi_hmi_parser_init(&s_parser);
        while (s_running) {
            int n = recv(sock, s_rx_buf, sizeof(s_rx_buf), 0);
            if (n == 0) break;
            if (n < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) continue;
                ESP_LOGW(TAG, "recv failed: errno=%d", errno);
                break;
            }
            /* A single recv() can hold a complete telemetry snapshot; deliver
             * every frame instead of dropping the rest of the buffer. */
            (void)wifi_hmi_parser_feed_all(&s_parser, s_rx_buf, (size_t)n,
                                           dispatch_frame, NULL);
        }

        if (xSemaphoreTake(s_sock_mutex, portMAX_DELAY) == pdTRUE) {
            if (s_sock == sock) s_sock = -1;
            xSemaphoreGive(s_sock_mutex);
        }
        close(sock);
        if (!s_running) break;
        vTaskDelay(pdMS_TO_TICKS(1000));
    }

    s_task = NULL;
    vTaskDelete(NULL);
}

esp_err_t hmi_wifi_reserve_init(const char *host, uint16_t port)
{
    if (host && host[0]) {
        strncpy(s_host, host, sizeof(s_host) - 1);
        s_host[sizeof(s_host) - 1] = '\0';
    } else {
        s_host[0] = '\0';
    }
    if (port) s_port = port;

    if (s_host[0] == '\0') {
        ESP_LOGW(TAG, "no peer configured; reserve link disabled");
        return ESP_ERR_INVALID_STATE;
    }
    if (s_running) return ESP_OK;

    if (!s_sock_mutex) {
        s_sock_mutex = xSemaphoreCreateMutex();
        if (!s_sock_mutex) return ESP_ERR_NO_MEM;
    }

    s_running = true;
    BaseType_t rc = xTaskCreate(client_task, "hmi_wifi_res", HMI_WIFI_RESERVE_STACK,
                                NULL, HMI_WIFI_RESERVE_PRIO, &s_task);
    if (rc != pdPASS) { s_running = false; return ESP_ERR_NO_MEM; }
    return ESP_OK;
}

void hmi_wifi_reserve_stop(void)
{
    s_running = false;
    if (s_sock_mutex && xSemaphoreTake(s_sock_mutex, portMAX_DELAY) == pdTRUE) {
        /* Wake a blocked recv(); the client task owns the descriptor and is the
         * only one that close()s it (two owners here would double-close). */
        if (s_sock >= 0) (void)shutdown(s_sock, SHUT_RDWR);
        xSemaphoreGive(s_sock_mutex);
    }
    /* Wait for the task to leave its loop and delete itself, so a later init()
     * does not race two client tasks sharing s_parser/s_sock. */
    for (int i = 0; i < HMI_WIFI_RESERVE_STOP_WAIT_MS / 10 && s_task; ++i) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (s_task) {
        ESP_LOGW(TAG, "client task did not stop in time");
        s_task = NULL;
    }
}

bool hmi_wifi_reserve_connected(void)
{
    return s_sock >= 0;
}

esp_err_t hmi_wifi_reserve_send(const uint8_t *payload, size_t payload_len)
{
    if (!s_sock_mutex) return ESP_ERR_INVALID_STATE;
    /* The client task and CAN/OTA callers share the socket; serialise writes
     * so two senders cannot interleave a frame. */
    if (xSemaphoreTake(s_sock_mutex, pdMS_TO_TICKS(2000)) != pdTRUE) {
        return ESP_ERR_TIMEOUT;
    }
    size_t flen = 0;
    esp_err_t err = ESP_OK;
    if (!wifi_hmi_frame_encode(s_tx_buf, &flen, payload, payload_len)) {
        err = ESP_ERR_INVALID_SIZE;
    } else if (s_sock < 0) {
        err = ESP_ERR_INVALID_STATE;
    } else {
        int sock = s_sock;
        size_t sent = 0;
        while (sent < flen) {
            int n = send(sock, s_tx_buf + sent, flen - sent, 0);
            if (n <= 0) {
                ESP_LOGW(TAG, "send failed: errno=%d", errno);
                err = ESP_FAIL;
                (void)shutdown(sock, SHUT_RDWR);
                break;
            }
            sent += (size_t)n;
        }
    }
    xSemaphoreGive(s_sock_mutex);
    return err;
}

void hmi_wifi_reserve_set_rx_callback(hmi_wifi_reserve_rx_cb_t cb) { s_rx_cb = cb; }
