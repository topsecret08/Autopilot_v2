#include "mdns_service.h"
#include "config.h"

#include "core/events.h"
#include "core/watchdog.h"

#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"

#include <ctype.h>
#include <errno.h>
#include <string.h>
#include "core/mem_attr.h"

static const char *TAG = "MDNS";

#define MDNS_PORT        5353
#define MDNS_GROUP       "224.0.0.251"
#define MDNS_TTL         120
#define MDNS_BUF         1024
#define MDNS_RETRY_MS    5000
#define MDNS_TASK_STACK  8192
#define MDNS_QU_BIT      0x8000
#define MDNS_QTYPE_A     1
#define MDNS_QTYPE_AAAA  28
#define MDNS_QTYPE_ANY   255

static volatile bool s_running = false;   /* сокет слушает и отвечает */
static TaskHandle_t  s_task    = NULL;
static char          s_fqdn[64] = "";

bool mdns_service_running(void) { return s_running; }

/* ------------------------------------------------------------------ */
/* DNS helpers                                                        */
/* ------------------------------------------------------------------ */

static int skip_name(const uint8_t *buf, int len, int off) {
    while (off < len) {
        uint8_t l = buf[off];
        if (l == 0) return off + 1;
        if ((l & 0xC0) == 0xC0) return off + 2;   /* compression pointer */
        off += l + 1;
    }
    return -1;
}

static bool name_equals(const uint8_t *buf, int len, int off, const char *want) {
    size_t wi = 0;
    size_t wl = strlen(want);

    while (off < len) {
        uint8_t l = buf[off++];
        if (l == 0) break;
        if ((l & 0xC0) == 0xC0) return false;

        for (int i = 0; i < l; i++) {
            if (off >= len) return false;
            char c = (char)tolower((unsigned char)buf[off++]);
            if (wi >= wl || c != (char)tolower((unsigned char)want[wi])) return false;
            wi++;
        }
        if (wi == wl) {
            return (off < len && buf[off] == 0);
        }
        if (wi >= wl || want[wi] != '.') return false;
        wi++;
    }
    return wi == wl;
}

/* Запись имени в виде меток (без сжатия) — ответ собираем с нуля. */
static int put_name(uint8_t *buf, int o, const char *fqdn) {
    const char *p = fqdn;
    while (*p) {
        const char *dot = strchr(p, '.');
        size_t len = dot ? (size_t)(dot - p) : strlen(p);
        if (len == 0 || len > 63) return -1;
        if (o + 1 + (int)len + 1 > MDNS_BUF) return -1;
        buf[o++] = (uint8_t)len;
        memcpy(buf + o, p, len);
        o += (int)len;
        if (!dot) break;
        p = dot + 1;
    }
    buf[o++] = 0;
    return o;
}

/* Текущий IP STA. raw — в сетевом порядке, как esp_netif; oct — октеты. */
static bool get_sta_ip(uint32_t *raw, uint8_t oct[4]) {
    esp_netif_t *n = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (!n) return false;
    esp_netif_ip_info_t info;
    if (esp_netif_get_ip_info(n, &info) != ESP_OK || info.ip.addr == 0) return false;

    if (raw) *raw = info.ip.addr;
    if (oct) {
        uint32_t a = info.ip.addr;
        oct[0] = (uint8_t)(a & 0xFF);
        oct[1] = (uint8_t)((a >> 8) & 0xFF);
        oct[2] = (uint8_t)((a >> 16) & 0xFF);
        oct[3] = (uint8_t)((a >> 24) & 0xFF);
    }
    return true;
}

/* Ответ: QD=1 (вопрос с запрошенным qtype), AN=1 для A, AN=0 для негативного AAAA. */
static int build_packet(uint8_t *out, uint16_t qtype, bool with_answer,
                        const uint8_t oct[4]) {
    int o = 0;
    out[o++] = 0; out[o++] = 0;                       /* ID = 0 */
    out[o++] = 0x84; out[o++] = 0x00;                 /* QR | AA */
    out[o++] = 0; out[o++] = 1;                       /* QDCOUNT */
    out[o++] = 0; out[o++] = with_answer ? 1 : 0;     /* ANCOUNT */
    out[o++] = 0; out[o++] = 0;                       /* NSCOUNT */
    out[o++] = 0; out[o++] = 0;                       /* ARCOUNT */

    int qname = o;                                    /* = 12 */
    o = put_name(out, o, s_fqdn);
    if (o < 0) return -1;
    out[o++] = (uint8_t)(qtype >> 8); out[o++] = (uint8_t)(qtype & 0xFF);
    out[o++] = 0x00; out[o++] = 0x01;                 /* IN, QU снят */

    if (with_answer) {
        out[o++] = (uint8_t)(0xC0 | ((qname >> 8) & 0x3F));  /* pointer на вопрос */
        out[o++] = (uint8_t)(qname & 0xFF);
        out[o++] = 0x00; out[o++] = 0x01;             /* TYPE A */
        out[o++] = 0x80; out[o++] = 0x01;             /* cache-flush | IN */
        out[o++] = 0x00; out[o++] = 0x00; out[o++] = 0x00; out[o++] = (uint8_t)MDNS_TTL;
        out[o++] = 0x00; out[o++] = 0x04;             /* RDLENGTH */
        out[o++] = oct[0]; out[o++] = oct[1]; out[o++] = oct[2]; out[o++] = oct[3];
    }
    return o;
}

static void send_packet(int sock, const uint8_t *pkt, int len,
                        bool unicast, const struct sockaddr_in *from) {
    struct sockaddr_in dst;
    if (unicast && from) {
        dst = *from;                                  /* ответ только отправителю */
    } else {
        memset(&dst, 0, sizeof(dst));
        dst.sin_family = AF_INET;
        dst.sin_port = htons(MDNS_PORT);
        inet_aton(MDNS_GROUP, &dst.sin_addr);
    }
    sendto(sock, pkt, len, 0, (struct sockaddr *)&dst, sizeof(dst));
}

/* Незатребованное объявление при старте: 2 пакета с интервалом 1 с. */
static void announce(int sock) {
    uint32_t raw;
    uint8_t oct[4];
    if (!get_sta_ip(&raw, oct)) return;

    uint8_t pkt[MDNS_BUF];
    int len = build_packet(pkt, MDNS_QTYPE_A, true, oct);
    if (len <= 0) return;

    for (int i = 0; i < 2; i++) {
        send_packet(sock, pkt, len, false, NULL);
        WD_FEED("mdns");
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

/* ------------------------------------------------------------------ */
/* Обработка запроса                                                  */
/* ------------------------------------------------------------------ */

static void handle_query(int sock, const uint8_t *q, int qlen,
                         const struct sockaddr_in *from) {
    if (qlen < 12) return;

    uint16_t flags = (uint16_t)((q[2] << 8) | q[3]);
    if (flags & 0x8000) return;                 /* ответ, а не запрос */

    uint16_t qd = (uint16_t)((q[4] << 8) | q[5]);
    if (qd == 0) return;                        /* без вопросов отвечать не на что */

    uint32_t raw;
    uint8_t oct[4];
    bool have_ip = get_sta_ip(&raw, oct);

    int off = 12;
    for (uint16_t i = 0; i < qd; i++) {
        if (off < 12 || off >= qlen) return;
        int name_end = skip_name(q, qlen, off);
        if (name_end < 0 || name_end + 4 > qlen) return;

        uint16_t qtype  = (uint16_t)((q[name_end] << 8) | q[name_end + 1]);
        uint16_t qclass = (uint16_t)((q[name_end + 2] << 8) | q[name_end + 3]);

        bool ours    = name_equals(q, qlen, off, s_fqdn);
        /* RFC 6762 §5.4/§6.7: QU-бит или нестандартный порт источника → unicast. */
        bool unicast = (qclass & MDNS_QU_BIT) != 0 ||
                       ntohs(from->sin_port) != MDNS_PORT;

        if (ours && have_ip && (qtype == MDNS_QTYPE_A || qtype == MDNS_QTYPE_ANY)) {
            uint8_t pkt[MDNS_BUF];
            int len = build_packet(pkt, MDNS_QTYPE_A, true, oct);
            if (len > 0) send_packet(sock, pkt, len, unicast, from);
        } else if (ours && qtype == MDNS_QTYPE_AAAA) {
            /* IPv6 у контроллера нет: пустой NOERROR, чтобы клиент не ждал AAAA. */
            uint8_t pkt[MDNS_BUF];
            int len = build_packet(pkt, MDNS_QTYPE_AAAA, false, oct);
            if (len > 0) send_packet(sock, pkt, len, unicast, from);
        }

        off = name_end + 4;
    }
}

/* ------------------------------------------------------------------ */
/* Сокет и задача                                                     */
/* ------------------------------------------------------------------ */

static int open_socket(void) {
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        ESP_LOGE(TAG, "socket: %d", errno);
        return -1;
    }

    int reuse = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#ifdef SO_REUSEPORT
    setsockopt(sock, SOL_SOCKET, SO_REUSEPORT, &reuse, sizeof(reuse));
#endif

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(MDNS_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "bind: %d", errno);
        close(sock);
        return -1;
    }

    uint32_t raw;
    if (!get_sta_ip(&raw, NULL)) {
        ESP_LOGW(TAG, "STA IP ещё нет — responder повторит попытку");
        close(sock);
        return -1;
    }

    struct in_addr ifaddr;
    ifaddr.s_addr = raw;                       /* интерфейс STA, а не INADDR_ANY */
    if (setsockopt(sock, IPPROTO_IP, IP_MULTICAST_IF, &ifaddr, sizeof(ifaddr)) < 0) {
        ESP_LOGW(TAG, "IP_MULTICAST_IF: %d", errno);
    }

    struct ip_mreq mreq;
    memset(&mreq, 0, sizeof(mreq));
    inet_aton(MDNS_GROUP, &mreq.imr_multiaddr);
    mreq.imr_interface = ifaddr;
    if (setsockopt(sock, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) < 0) {
        /* Без membership multicast-запросы не дойдут: это ошибка, а не warning. */
        ESP_LOGE(TAG, "IP_ADD_MEMBERSHIP: %d", errno);
        close(sock);
        return -1;
    }

    uint8_t ttl = 255;
    setsockopt(sock, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));

    struct timeval tv = { .tv_sec = 1, .tv_usec = 0 };
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    return sock;
}

/* Адрес STA мог смениться после переподключения — обновляем интерфейс multicast. */
static bool refresh_multicast_if(int sock) {
    uint32_t raw;
    if (!get_sta_ip(&raw, NULL)) return false;
    struct in_addr ifaddr;
    ifaddr.s_addr = raw;
    setsockopt(sock, IPPROTO_IP, IP_MULTICAST_IF, &ifaddr, sizeof(ifaddr));
    return true;
}

static void mdns_task(void *arg) {
    (void)arg;
    wd_register("mdns", 30000, false);

    snprintf(s_fqdn, sizeof(s_fqdn), "%s.local", MDNS_HOSTNAME);

    // Буфер приёма в статике: 1 КБ на стеке задачи — лишняя нагрузка.
    static LARGE_BSS_ATTR uint8_t s_buf[MDNS_BUF];

    for (;;) {
        int sock = open_socket();
        if (sock < 0) {
            WD_FEED("mdns");
            vTaskDelay(pdMS_TO_TICKS(MDNS_RETRY_MS));
            continue;
        }

        s_running = true;
        ESP_LOGI(TAG, "%s.local responder started", MDNS_HOSTNAME);
        events_log(EVENT_NETWORK, "mDNS: %s.local", MDNS_HOSTNAME);
        announce(sock);

        for (;;) {
            struct sockaddr_in from;
            socklen_t fl = sizeof(from);

            int n = recvfrom(sock, s_buf, sizeof(s_buf), 0,
                             (struct sockaddr *)&from, &fl);
            WD_FEED("mdns");

            if (n > 0) {
                handle_query(sock, s_buf, n, &from);
            } else if (n == 0) {
                continue;
            } else if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
                if (!refresh_multicast_if(sock)) {
                    ESP_LOGW(TAG, "STA IP потерян — перезапуск responder");
                    break;
                }
            } else {
                ESP_LOGW(TAG, "recvfrom: %d — перезапуск сокета", errno);
                break;
            }
        }

        s_running = false;
        close(sock);
        ESP_LOGW(TAG, "responder остановлен, повтор через %d мс", MDNS_RETRY_MS);
        vTaskDelay(pdMS_TO_TICKS(MDNS_RETRY_MS));
    }
}

esp_err_t mdns_service_start(void) {
    if (s_running || s_task) return ESP_OK;

    // Сразу после подъёма Wi-Fi внутренней RAM может не хватить на стек
    // задачи (4 КБ + TCB) — тогда создаём её со стеком в PSRAM.
    BaseType_t ok = xTaskCreatePinnedToCore(
        mdns_task, "mdns", MDNS_TASK_STACK, NULL, 2, &s_task, 0);
    if (ok != pdPASS) {
        ok = xTaskCreatePinnedToCoreWithCaps(
            mdns_task, "mdns", MDNS_TASK_STACK, NULL, 2, &s_task, 0,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (ok != pdPASS) {
        s_task = NULL;
        // Повторяем раз в 30 с, чтобы не заливать журнал каждой секундой.
        static int64_t s_last_log_us = 0;
        int64_t now = esp_timer_get_time();
        if (s_last_log_us == 0 || now - s_last_log_us > 30000000LL) {
            s_last_log_us = now;
            ESP_LOGE(TAG,
                     "failed to start task: internal free=%u (largest=%u), "
                     "psram free=%u",
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_largest_free_block(
                         MALLOC_CAP_INTERNAL),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        }
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
