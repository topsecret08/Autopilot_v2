#include "route_policy.h"
#include "core/control_config.h"
#include "web/route_match.h"

#include <string.h>

static const route_policy_entry_t s_routes[] = {
#include "web/route_policy_table.inc"
};

size_t route_policy_count(void) {
    return sizeof(s_routes) / sizeof(s_routes[0]);
}

const route_policy_entry_t *route_policy_at(size_t index) {
    if (index >= route_policy_count()) return NULL;
    return &s_routes[index];
}

const route_policy_entry_t *route_policy_lookup(const char *uri,
                                                 httpd_method_t method) {
    if (!uri) return NULL;
    for (size_t i = 0; i < route_policy_count(); i++) {
        if (s_routes[i].method != method) continue;
        if (route_uri_match(s_routes[i].uri, uri)) return &s_routes[i];
    }
    return NULL;
}

const char *route_policy_name(route_policy_t policy) {
    switch (policy) {
    case ROUTE_POLICY_OPEN:    return "open";
    case ROUTE_POLICY_SKILL:   return "skill-secret";
    case ROUTE_POLICY_SERVICE: return "service";
    default:                   return "?";
    }
}

const char *rate_bucket_name(rate_bucket_t bucket) {
    switch (bucket) {
    case RL_BUCKET_API:    return "api";
    case RL_BUCKET_AUTH:   return "auth";
    case RL_BUCKET_OTA:    return "ota";
    case RL_BUCKET_CONFIG: return "config";
    case RL_BUCKET_WS:     return "ws";
    default:               return "?";
    }
}

esp_err_t route_policy_check(httpd_req_t *req,
                             const route_policy_entry_t *entry) {
    if (!req || !entry) return ESP_ERR_NOT_FOUND;

    switch (entry->policy) {
    case ROUTE_POLICY_SERVICE:
        if (!control_config_service_enabled()) return ESP_FAIL;
        return ESP_OK;

    case ROUTE_POLICY_SKILL:
        // Секрет Алисы проверяется внутри handler'а (/alice).
        return ESP_OK;

    case ROUTE_POLICY_OPEN:
    default:
        return ESP_OK;
    }
}
