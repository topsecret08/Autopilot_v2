#include "route_policy.h"

#include "api_auth.h"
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
    case ROUTE_POLICY_KEY:            return "key";
    case ROUTE_POLICY_READ:           return "read";
    case ROUTE_POLICY_WS:             return "ws-token";
    case ROUTE_POLICY_WS_ISSUE:       return "ws-token-issue";
    case ROUTE_POLICY_PUBLIC_HEALTH:  return "public-health";
    case ROUTE_POLICY_BOOTSTRAP_ONCE: return "bootstrap-once";
    case ROUTE_POLICY_SKILL:          return "skill-secret";
    case ROUTE_POLICY_SERVICE:        return "service";
    case ROUTE_POLICY_SETUP_LOCAL:    return "setup-local";
    default:                          return "?";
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
    case ROUTE_POLICY_PUBLIC_HEALTH:
        return ESP_OK;

    case ROUTE_POLICY_WS:
        return api_auth_ws_handshake_ok(req) ? ESP_OK : ESP_FAIL;

    case ROUTE_POLICY_BOOTSTRAP_ONCE: {
        // Только первая генерация ключа без аутентификации. После успешной
        // генерации маркер в NVS запрещает повторный анонимный bootstrap,
        // в том числе после /api/config/clear-key. Исключение — setup AP:
        // пользователь физически подключён к устройству без STA-сети и может
        // восстановить потерянный ключ.
        if (!control_config_api_has_key() &&
            !control_config_api_bootstrap_used()) {
            return ESP_OK;
        }
        if (api_check_setup_auth(req) == ESP_OK) return ESP_OK;
        // Сервисный режим — локальное физическое подтверждение, не сеть.
        return control_config_service_enabled() ? ESP_OK : ESP_FAIL;
    }

    case ROUTE_POLICY_SETUP_LOCAL:
        return api_check_setup_auth(req);

    case ROUTE_POLICY_SERVICE:
        if (!control_config_service_enabled()) return ESP_FAIL;
        return api_check_auth(req);

    case ROUTE_POLICY_SKILL:
        // Секрет Алисы проверяется внутри handler'а (/alice).
        return ESP_OK;

    case ROUTE_POLICY_READ:
    case ROUTE_POLICY_WS_ISSUE:
    case ROUTE_POLICY_KEY:
    default:
        return api_check_auth(req);
    }
}
