#include "api_auth.h"
#include "web/auth_logic.h"
#include "web/telegram_bot.h"

#include "esp_http_server.h"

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
