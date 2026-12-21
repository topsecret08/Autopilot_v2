#include "rate_limit.h"
#include "core/mem_attr.h"
#include "web/rate_logic.h"
#include "route_policy.h"
#include "config.h"

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "lwip/sockets.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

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

static bool ci_prefix(const char *s, const char *prefix) {
    while (*prefix) {
        if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) return false;
        ++s;
        ++prefix;
    }
    return true;
}

static bool split_authority(const char *s, char *host, size_t host_len,
                            bool *has_port, unsigned *port) {
    if (!s || !s[0] || !host || host_len < 2) return false;
    *has_port = false;
    if (port) *port = 0;
    const char *p = s;
    size_t n = 0;
    if (*p == '[') {
        while (*p && *p != ']') {
            if (*p != ':' && *p != '.' && !isxdigit((unsigned char)*p)) return false;
            if (n + 1 >= host_len) return false;
            host[n++] = *p++;
        }
        if (*p != ']') return false;
        if (n + 1 >= host_len) return false;
        host[n++] = *p++;
    } else {
        while (*p && *p != ':') {
            unsigned char ch = (unsigned char)*p;
            if (ch <= 0x20 || ch == '/' || ch == '?' || ch == '#' || ch == '@' || ch == '\\') return false;
            if (n + 1 >= host_len) return false;
            host[n++] = *p++;
        }
    }
    host[n] = '\0';
    if (n == 0) return false;
    if (*p == ':') {
        ++p;
        if (!*p) return false;
        unsigned v = 0;
        while (*p) {
            if (!isdigit((unsigned char)*p)) return false;
            v = v * 10u + (unsigned)(*p - '0');
            if (v > 65535u) return false;
            ++p;
        }
        if (v == 0) return false;
        *has_port = true;
        if (port) *port = v;
    } else if (*p) {
        return false;
    }
    return true;
}

static bool is_ipv4_literal(const char *s) {
    unsigned v = 0;
    int parts = 0, digits = 0;
    for (const char *p = s;; ++p) {
        if (isdigit((unsigned char)*p)) {
            v = v * 10u + (unsigned)(*p - '0');
            if (v > 255u) return false;
            digits = 1;
        } else if (*p == '.') {
            if (!digits) return false;
            ++parts;
            v = 0;
            digits = 0;
        } else if (*p == '\0') {
            return digits && parts == 3;
        } else {
            return false;
        }
    }
}

static bool host_is_allowed(const char *host) {
    if (!host || !host[0]) return false;
    if (host[0] == '[') {
        size_t n = strlen(host);
        return n >= 4 && host[n - 1] == ']';
    }
    if (is_ipv4_literal(host)) return true;
    return strcasecmp(host, "autopilot") == 0 || strcasecmp(host, "autopilot.local") == 0;
}

static bool host_header_allowed(httpd_req_t *r, char *out, size_t out_len) {
    size_t len = httpd_req_get_hdr_value_len(r, "Host");
    if (len == 0 || len >= 96 || len >= out_len) return false;
    if (httpd_req_get_hdr_value_str(r, "Host", out, out_len) != ESP_OK) return false;
    char name[80];
    bool has_port = false;
    unsigned port = 0;
    if (!split_authority(out, name, sizeof(name), &has_port, &port)) return false;
    (void)has_port;
    (void)port;
    return host_is_allowed(name);
}

static bool origin_header_allowed(httpd_req_t *r, const char *host_hdr) {
    size_t len = httpd_req_get_hdr_value_len(r, "Origin");
    if (len == 0) return true; /* curl/Android/Telegram без Origin */
    if (len >= 160) return false;
    char origin[160];
    if (httpd_req_get_hdr_value_str(r, "Origin", origin, 160) != ESP_OK) return false;
    const char *auth = NULL;
    unsigned scheme_port = 0;
    if (ci_prefix(origin, "http://")) {
        auth = origin + 7;
        scheme_port = 80;
    } else if (ci_prefix(origin, "https://")) {
        auth = origin + 8;
        scheme_port = 443;
    } else {
        return false; /* origin null и прочие схемы запрещены */
    }
    if (!auth || !auth[0]) return false;
    for (const char *p = auth; *p; ++p) {
        unsigned char ch = (unsigned char)*p;
        if (ch <= 0x20 || ch == '/' || ch == '?' || ch == '#' || ch == '@' || ch == '\\') return false;
    }
    char hh[80], oh[80];
    bool h_port = false, o_port = false;
    unsigned h_port_num = 0, o_port_num = 0;
    if (!split_authority(host_hdr, hh, sizeof(hh), &h_port, &h_port_num)) return false;
    if (!split_authority(auth, oh, sizeof(oh), &o_port, &o_port_num)) return false;
    if (strcasecmp(hh, oh) != 0) return false;
    if (o_port) return h_port ? (o_port_num == h_port_num) : (o_port_num == scheme_port);
    if (!h_port) return true;
    return h_port_num == scheme_port;
}

static bool media_type_is(httpd_req_t *r, const char *want) {
    char ct[64];
    if (httpd_req_get_hdr_value_len(r, "Content-Type") == 0) return false;
    if (httpd_req_get_hdr_value_str(r, "Content-Type", ct, sizeof(ct)) != ESP_OK) return false;
    if (!ci_prefix(ct, want)) return false;
    char next = ct[strlen(want)];
    return next == '\0' || next == ';' || next == ' ' || next == '\t';
}

static bool uri_is(httpd_req_t *r, const char *path) {
    size_t n = strcspn(r->uri, "?");
    return n == strlen(path) && strncmp(r->uri, path, n) == 0;
}

static esp_err_t rl_deny(httpd_req_t *r, const char *status, const char *code) {
    char body[128];
    snprintf(body, sizeof(body), "{\"error\":\"%s\",\"code\":\"%s\"}", code, code);
    httpd_resp_set_status(r, status);
    httpd_resp_set_type(r, "application/json");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    (void)httpd_resp_sendstr(r, body);
    return ESP_FAIL;
}

static esp_err_t rl_guard_request(httpd_req_t *r) {
    /* /alice — внешний webhook с X-Skill-Token; браузерных Origin у него нет. */
    if (uri_is(r, "/alice")) return ESP_OK;
    char host_hdr[96];
    if (!host_header_allowed(r, host_hdr, sizeof(host_hdr))) {
        return rl_deny(r, "403 Forbidden", "host_not_allowed");
    }
    if (!origin_header_allowed(r, host_hdr)) {
        return rl_deny(r, "403 Forbidden", "origin_not_allowed");
    }
    if (r->method == HTTP_POST || r->method == HTTP_PUT || r->method == HTTP_DELETE) {
        bool ok;
        if (r->method == HTTP_POST && uri_is(r, "/api/ota")) {
            ok = media_type_is(r, "application/json") ||
                 media_type_is(r, "application/octet-stream");
            if (!ok) return rl_deny(r, "415 Unsupported Media Type", "content_type_not_allowed");
        } else {
            ok = media_type_is(r, "application/json");
            if (!ok) return rl_deny(r, "415 Unsupported Media Type", "json_content_type_required");
        }
    }
    return ESP_OK;
}

static esp_err_t rl_dispatch(httpd_req_t *r) {
    esp_err_t guard_err = rl_guard_request(r);
    if (guard_err != ESP_OK) return guard_err;

    const route_policy_entry_t *entry = route_policy_lookup(r->uri, r->method);
    if (!entry) {
        return rl_deny(r, "404 Not Found", "route_not_found");
    }
    // Политика маршрута проверяется до списания квоты: отказ не должен
    // расходовать токены легитимного клиента.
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
