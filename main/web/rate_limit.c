#include "rate_limit.h"
#include "core/mem_attr.h"
#include "web/rate_logic.h"
#include "route_policy.h"
#include "config.h"

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "lwip/sockets.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static SemaphoreHandle_t s_mtx = NULL;
static int64_t s_last_us = 0;
static float   s_tokens = 0.0f;
static uint32_t s_rejected = 0;
static float   s_retry_s = 1.0f;

// Per-client квоты: ключ — IP клиента, по классу маршрута отдельный bucket.
#define RL_CLIENTS        32u
#define RL_CLIENT_TTL_US  (10LL * 60LL * 1000000LL)

typedef struct {
    uint8_t  ip[16];
    uint8_t  ip_len;
    float    tokens[RL_BUCKET_COUNT];
    int64_t  last_us[RL_BUCKET_COUNT];
    int64_t  seen_us;
} client_bucket_t;

static LARGE_BSS_ATTR client_bucket_t s_clients[RL_CLIENTS];

void rate_limit_init(void) {
    if (s_mtx) return;
    s_mtx = xSemaphoreCreateMutex();
    s_last_us = esp_timer_get_time();
    s_tokens = (float)API_RATE_LIMIT_BURST;
}

static bool client_ip_key(httpd_req_t *r, uint8_t out[16], uint8_t *out_len) {
    int fd = httpd_req_to_sockfd(r);
    if (fd < 0) return false;

    struct sockaddr_storage peer;
    socklen_t len = sizeof(peer);
    if (getpeername(fd, (struct sockaddr *)&peer, &len) != 0) return false;

    if (peer.ss_family == AF_INET) {
        const struct sockaddr_in *in = (const struct sockaddr_in *)&peer;
        memcpy(out, &in->sin_addr, 4);
        *out_len = 4;
        return true;
    }
#ifdef CONFIG_LWIP_IPV6
    if (peer.ss_family == AF_INET6) {
        const struct sockaddr_in6 *in6 = (const struct sockaddr_in6 *)&peer;
        memcpy(out, &in6->sin6_addr, 16);
        *out_len = 16;
        return true;
    }
#endif
    return false;
}

// Вызывается только под s_mtx.
static client_bucket_t *client_slot(httpd_req_t *r, int64_t now) {
    uint8_t ip[16] = {0};
    uint8_t ip_len = 0;
    if (!client_ip_key(r, ip, &ip_len)) return NULL;  // global limiter ещё есть

    client_bucket_t *oldest = NULL;
    client_bucket_t *expired = NULL;
    for (unsigned i = 0; i < RL_CLIENTS; i++) {
        client_bucket_t *c = &s_clients[i];
        if (c->ip_len && c->ip_len == ip_len && memcmp(c->ip, ip, ip_len) == 0) {
            c->seen_us = now;
            return c;
        }
        if (!c->ip_len) {
            expired = c;  // свободный слот — лучший кандидат
            break;
        }
        if (!oldest || c->seen_us < oldest->seen_us) oldest = c;
        if ((now - c->seen_us) >= RL_CLIENT_TTL_US && !expired) expired = c;
    }

    // Свободный/просроченный слот предпочтительнее, иначе вытесняем самого
    // старого клиента.
    client_bucket_t *slot = expired ? expired : oldest;
    if (!slot) return NULL;
    memset(slot, 0, sizeof(*slot));
    memcpy(slot->ip, ip, ip_len);
    slot->ip_len = ip_len;
    slot->seen_us = now;
    for (unsigned b = 0; b < RL_BUCKET_COUNT; b++) {
        float rate, cap;
        rate_bucket_limits((rate_bucket_t)b, &rate, &cap);
        slot->tokens[b] = cap;
        slot->last_us[b] = now;
    }
    return slot;
}

// Вызывается только под s_mtx.
static bool global_take_locked(int64_t now) {
    bool ok = rate_bucket_take(&s_tokens, now, &s_last_us,
                               (float)API_RATE_LIMIT_PER_S,
                               (float)API_RATE_LIMIT_BURST);
    if (!ok) {
        s_retry_s = rate_bucket_retry_after_s(s_tokens,
                                              (float)API_RATE_LIMIT_PER_S);
        s_rejected++;
    }
    return ok;
}

bool rate_limit_allow(void) {
    if (!s_mtx) rate_limit_init();
    if (!s_mtx) return true;

    xSemaphoreTake(s_mtx, portMAX_DELAY);
    bool ok = global_take_locked(esp_timer_get_time());
    xSemaphoreGive(s_mtx);
    return ok;
}

bool rate_limit_allow_client(httpd_req_t *r, rate_bucket_t bucket) {
    if (!s_mtx) rate_limit_init();
    if (!s_mtx) return true;

    xSemaphoreTake(s_mtx, portMAX_DELAY);
    int64_t now = esp_timer_get_time();

    client_bucket_t *c = r ? client_slot(r, now) : NULL;
    if (c) {
        float rate, cap;
        rate_bucket_limits(bucket, &rate, &cap);
        if (!rate_bucket_take(&c->tokens[bucket], now, &c->last_us[bucket],
                              rate, cap)) {
            s_retry_s = rate_bucket_retry_after_s(c->tokens[bucket], rate);
            s_rejected++;
            xSemaphoreGive(s_mtx);
            return false;
        }
    }

    bool ok = global_take_locked(now);
    xSemaphoreGive(s_mtx);
    return ok;
}

uint32_t rate_limit_rejected(void) { return s_rejected; }

float rate_limit_retry_after_s(void) { return s_retry_s; }

uint32_t rate_limit_client_count(void) {
    if (!s_mtx) return 0;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    uint32_t n = 0;
    for (unsigned i = 0; i < RL_CLIENTS; i++) {
        if (s_clients[i].ip_len) n++;
    }
    xSemaphoreGive(s_mtx);
    return n;
}

// ------------------------------------------------------------------
// Регистрация обработчиков через обёртку с кодом 429.
// ------------------------------------------------------------------
#define RL_MAX_HANDLERS 160

static esp_err_t (*s_handlers[RL_MAX_HANDLERS])(httpd_req_t *);
static int s_handler_count = 0;

static esp_err_t rl_dispatch(httpd_req_t *r) {
    // Политика маршрута проверяется до списания квоты: отказ не должен
    // расходовать токены легитимного клиента.
    const route_policy_entry_t *entry = route_policy_lookup(r->uri, r->method);
    esp_err_t policy_err = route_policy_check(r, entry);
    if (policy_err != ESP_OK) {
        httpd_resp_send_err(r, HTTPD_403_FORBIDDEN,
                            "{\"error\":\"service mode required\"}");
        return ESP_FAIL;
    }

    if (!rate_limit_allow_client(r, entry->bucket)) {
        char retry[16];
        int sec = (int)(rate_limit_retry_after_s() + 0.999f);
        if (sec < 1) sec = 1;
        snprintf(retry, sizeof(retry), "%d", sec);
        httpd_resp_set_status(r, "429 Too Many Requests");
        httpd_resp_set_type(r, "application/json");
        httpd_resp_set_hdr(r, "Retry-After", retry);
        httpd_resp_sendstr(r, "{\"error\":\"rate limit exceeded\"}");
        return ESP_FAIL;
    }

    int idx = (int)(intptr_t)r->user_ctx;
    if (idx < 0 || idx >= s_handler_count || !s_handlers[idx]) {
        httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, "handler");
        return ESP_FAIL;
    }
    return s_handlers[idx](r);
}

esp_err_t rate_limit_register(httpd_handle_t srv, const httpd_uri_t *uri) {
    if (!srv || !uri) return ESP_ERR_INVALID_ARG;
    if (!s_mtx) rate_limit_init();

    // WebSocket-апгрейд нельзя оборачивать: httpd проверяет флаги сам.
    if (uri->is_websocket) return httpd_register_uri_handler(srv, uri);

    // Один handler может регистрироваться на нескольких серверах (HTTP/HTTPS)
    // и на разных URI/методах — переиспользуем слот, чтобы не исчерпать таблицу.
    int idx = -1;
    for (int i = 0; i < s_handler_count; i++) {
        if (s_handlers[i] == uri->handler) {
            idx = i;
            break;
        }
    }
    if (idx < 0) {
        if (s_handler_count >= RL_MAX_HANDLERS) return ESP_ERR_NO_MEM;
        idx = s_handler_count++;
        s_handlers[idx] = uri->handler;
    }

    httpd_uri_t copy = *uri;
    copy.handler = rl_dispatch;
    copy.user_ctx = (void *)(intptr_t)idx;

    return httpd_register_uri_handler(srv, &copy);
}
