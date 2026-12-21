#pragma once
#include "esp_err.h"
#include "esp_http_server.h"

#include <stddef.h>

typedef enum {
    ROUTE_POLICY_OPEN = 0,       // открытый доступ
    ROUTE_POLICY_SKILL,          // секрет Алисы проверяется внутри /alice
    ROUTE_POLICY_SERVICE,        // только сервисный режим
    ROUTE_POLICY_COUNT
} route_policy_t;

typedef enum {
    RL_BUCKET_API = 0,
    RL_BUCKET_AUTH,
    RL_BUCKET_OTA,
    RL_BUCKET_CONFIG,
    RL_BUCKET_WS,
    RL_BUCKET_COUNT
} rate_bucket_t;

typedef struct {
    const char       *uri;
    httpd_method_t    method;
    const char       *handler;
    route_policy_t    policy;
    rate_bucket_t     bucket;
} route_policy_entry_t;

size_t route_policy_count(void);
const route_policy_entry_t *route_policy_lookup(const char *uri,
                                                httpd_method_t method);
const char *route_policy_name(route_policy_t policy);
const char *rate_bucket_name(rate_bucket_t bucket);
esp_err_t route_policy_check(httpd_req_t *req,
                             const route_policy_entry_t *entry);
