#include "api_auth.h"
#include "web/auth_logic.h"
#include "core/control_config.h"
#include "core/events.h"
#include "net/wifi_prov.h"
#include "ui/ui_headless.h"
#include "web/telegram_bot.h"

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "API_AUTH";

// Не более одного предупреждения в секунду на запрос без ключа. URI нужен,
// чтобы по журналу было видно, какой именно опрос PWA получает отказ.
static void log_reject(httpd_req_t *req, const char *why) {
    static int64_t last_us = 0;
    int64_t now = esp_timer_get_time();
    if (now - last_us < 1000000) return;
    last_us = now;
    events_log(EVENT_WARNING, "API 401: %s (%s)",
               why ? why : "no key", req ? req->uri : "?");
}

esp_err_t api_check_auth(httpd_req_t *req) {
    if (!req) return ESP_FAIL;
    if (!control_config_ready()) return ESP_ERR_INVALID_STATE;

    if (!control_config_api_has_key()) {
        log_reject(req, "api_key not provisioned");
        return ESP_ERR_INVALID_STATE;
    }

    char key[64] = {0};
    size_t len = sizeof(key);
    esp_err_t err = httpd_req_get_hdr_value_len(req, API_KEY_HEADER) > 0
                        ? httpd_req_get_hdr_value_str(req, API_KEY_HEADER, key, len)
                        : ESP_ERR_NOT_FOUND;
    if (err != ESP_OK || key[0] == '\0') {
        log_reject(req, "header missing");
        return ESP_FAIL;
    }

    if (!control_config_api_check(key)) {
        log_reject(req, "key mismatch");
        return ESP_FAIL;
    }

    return ESP_OK;
}

esp_err_t api_check_read_auth(httpd_req_t *req) {
    // Bootstrap закрыт политикой маршрутов: до issued ключа чтение недоступно.
    return api_check_auth(req);
}

esp_err_t api_check_setup_auth(httpd_req_t *req) {
    // Setup AP поднимается только когда нет STA-креденшелов (или пользователь
    // явно сбросил Wi-Fi). В этом состоянии PWA должна уметь просканировать
    // сети, применить креденшелы и восстановить API-ключ без сохранённого
    // в браузере ключа. FALLBACK_AP добавляем на случай, если менеджер
    // provisioning не стартовал, но AP уже поднят. Вне setup AP доступ
    // остаётся только по ключу.
    wifi_state_t state = wifi_prov_state();
    if (state == WIFI_STATE_PROVISIONING || state == WIFI_STATE_FALLBACK_AP)
        return ESP_OK;
    return api_check_auth(req);
}

esp_err_t api_reject_unauthorized(httpd_req_t *req) {
    httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED,
                        "{\"error\":\"unauthorized\",\"hint\":\"send X-API-Key\"}");
    return ESP_FAIL;
}

static char s_ws_token[33] = "";
static int64_t s_ws_expires_us = 0;

esp_err_t api_auth_ws_token_issue(char *out, size_t out_len) {
    if (!out || out_len < sizeof(s_ws_token)) return ESP_ERR_INVALID_ARG;

    uint8_t rnd[16];
    esp_fill_random(rnd, sizeof(rnd));
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 16; i++) {
        s_ws_token[i * 2] = hex[rnd[i] >> 4];
        s_ws_token[i * 2 + 1] = hex[rnd[i] & 0xF];
    }
    s_ws_token[32] = '\0';
    s_ws_expires_us = esp_timer_get_time() + 60LL * 1000000LL;

    snprintf(out, out_len, "%s", s_ws_token);
    return ESP_OK;
}

bool api_auth_ws_token_check(const char *token) {
    // Bootstrap WS закрыт: токен выдаётся только после issued ключа.
    return auth_ws_token_ok(token, s_ws_token, esp_timer_get_time(),
                            s_ws_expires_us, false);
}

bool api_auth_ws_handshake_ok(httpd_req_t *req) {
    if (!req) return false;

    char hdr[128];
    if (httpd_req_get_hdr_value_str(req, "Sec-WebSocket-Protocol",
                                     hdr, sizeof(hdr)) == ESP_OK) {
        char *p = strstr(hdr, "autopilot");
        if (p) {
            p += strlen("autopilot");
            while (*p == ',' || *p == ' ') p++;
            if (*p && api_auth_ws_token_check(p)) return true;
        }
    }

    char auth[96];
    if (httpd_req_get_hdr_value_str(req, "Authorization", auth, sizeof(auth)) == ESP_OK) {
        const char *b = strstr(auth, "Bearer ");
        if (b && api_auth_ws_token_check(b + 7)) return true;
    }
    return false;
}

bool api_check_telegram_secret(httpd_req_t *req) {
    char expected[65] = {0};
    size_t len = sizeof(expected);
    if (!telegram_get_webhook_secret(expected, &len)) return false;

    char got[72] = {0};
    if (httpd_req_get_hdr_value_len(req, "X-Telegram-Bot-Api-Secret-Token") <= 0)
        return false;
    if (httpd_req_get_hdr_value_str(req, "X-Telegram-Bot-Api-Secret-Token",
                                    got, sizeof(got)) != ESP_OK)
        return false;

    return auth_token_eq(got, expected);
}

void api_auth_get_key(char *out, size_t out_len) {
    control_config_api_copy(out, out_len);
}

void api_auth_show_qr(void) {
    char key[API_KEY_LEN];
    api_auth_get_key(key, sizeof(key));
    if (key[0] == '\0') {
        ESP_LOGW(TAG, "QR requested but API key is empty");
        qr_show_custom("API-ключ", "API: not provisioned");
        return;
    }

    char payload[128];
    snprintf(payload, sizeof(payload), "API:/api/%s", key);
    // payload не должен раскрываться в журнале событий — qr_show_custom
    // пишет только заголовок.
    qr_show_custom("API-ключ", payload);
}
