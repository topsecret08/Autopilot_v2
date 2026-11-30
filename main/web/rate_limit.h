#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_http_server.h"
#include "web/rate_logic.h"

// Token-bucket rate limiting для HTTP API.
//
// Глобальный bucket — API_RATE_LIMIT_BURST / API_RATE_LIMIT_PER_S (backstop).
// Дополнительно каждый IP имеет отдельные bucket'ы по классу маршрута
// (rate_bucket_limits()). Один запрос расходует один токен в каждом.
//
// rate_limit_register() регистрирует обработчик через обёртку: проверяется
// политика маршрута, затем квота клиента и глобальная квота; при превышении
// клиент получает 429 Too Many Requests с корректным Retry-After. WebSocket-
// обработчики (is_websocket) регистрируются без обёртки — их auth проверяет
// сам handler.

void     rate_limit_init(void);
bool     rate_limit_allow(void);
bool     rate_limit_allow_client(httpd_req_t *req, rate_bucket_t bucket);
uint32_t rate_limit_rejected(void);
uint32_t rate_limit_client_count(void);
float    rate_limit_retry_after_s(void);

esp_err_t rate_limit_register(httpd_handle_t srv, const httpd_uri_t *uri);
