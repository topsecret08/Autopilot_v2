#pragma once

#include "esp_err.h"
#include "esp_http_server.h"

#include <stdbool.h>
#include <stddef.h>

// Политика доступа маршрута. Единственный источник истины — таблица
// route_policy_table.inc, сгенерированная из web_api.c.
typedef enum {
    ROUTE_POLICY_KEY = 0,        // обязателен X-API-Key
    ROUTE_POLICY_READ,           // чтение тоже требует ключ (bootstrap закрыт)
    ROUTE_POLICY_WS,             // WS-handshake по короткоживущему токену
    ROUTE_POLICY_WS_ISSUE,       // выдача WS-токена по ключу
    ROUTE_POLICY_PUBLIC_HEALTH,  // единственный публичный /api-маршрут
    ROUTE_POLICY_BOOTSTRAP_ONCE, // первый ключ до выдачи; дальше только ключ
    ROUTE_POLICY_SKILL,          // /alice: проверка секрета внутри handler'а
    ROUTE_POLICY_SERVICE,        // ключ + сервисный режим
} route_policy_t;

// Класс квоты: используется планом по per-client rate limiting.
typedef enum {
    RL_BUCKET_API = 0,
    RL_BUCKET_AUTH,
    RL_BUCKET_OTA,
    RL_BUCKET_CONFIG,
    RL_BUCKET_WS,
    RL_BUCKET_COUNT,
} rate_bucket_t;

typedef struct {
    const char    *uri;
    httpd_method_t method;
    const char    *handler;
    route_policy_t policy;
    rate_bucket_t  bucket;
} route_policy_entry_t;

// Проверка политики до вызова handler'а. Неизвестный маршрут отклоняется.
esp_err_t route_policy_check(httpd_req_t *req,
                             const route_policy_entry_t *entry);

const route_policy_entry_t *route_policy_lookup(const char *uri,
                                                 httpd_method_t method);
size_t route_policy_count(void);
const route_policy_entry_t *route_policy_at(size_t index);
const char *route_policy_name(route_policy_t policy);
const char *rate_bucket_name(rate_bucket_t bucket);
