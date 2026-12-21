#pragma once
#include "esp_err.h"
#include "esp_http_server.h"

#include <stdbool.h>

// Webhook-исключение: Telegram присылает запросы сам, поэтому для него
// проверяется секрет в заголовке X-Telegram-Bot-Api-Secret-Token.
bool api_check_telegram_secret(httpd_req_t *req);
