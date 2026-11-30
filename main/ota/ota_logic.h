#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

// Результат проверки OTA-guard. Порядок приоритетов совпадает с ota_guard.c.
typedef enum {
    OTA_GUARD_ALLOWED = 0,
    OTA_GUARD_UPDATE_IN_PROGRESS,
    OTA_GUARD_PROCESS_RUNNING,
    OTA_GUARD_SAFETY_ESTOP,
} ota_guard_reason_t;

static inline ota_guard_reason_t ota_guard_evaluate(bool reserved,
                                                    bool web_running,
                                                    bool other_update,
                                                    bool process_running,
                                                    bool safety_ok,
                                                    bool estop) {
    if (reserved || web_running || other_update)
        return OTA_GUARD_UPDATE_IN_PROGRESS;
    if (process_running) return OTA_GUARD_PROCESS_RUNNING;
    if (!safety_ok || estop) return OTA_GUARD_SAFETY_ESTOP;
    return OTA_GUARD_ALLOWED;
}

static inline const char *ota_guard_reason_name(ota_guard_reason_t reason) {
    switch (reason) {
    case OTA_GUARD_UPDATE_IN_PROGRESS: return "update in progress";
    case OTA_GUARD_PROCESS_RUNNING:    return "process is running";
    case OTA_GUARD_SAFETY_ESTOP:       return "safety/estop active";
    default:                           return "allowed";
    }
}

// Резервирование и снятие слоя guard. Повторный reserve всегда неуспешен.
static inline bool ota_guard_reserve(bool *reserved,
                                     ota_guard_reason_t reason) {
    if (!reserved || reason != OTA_GUARD_ALLOWED || *reserved) return false;
    *reserved = true;
    return true;
}

static inline void ota_guard_unreserve(bool *reserved) {
    if (reserved) *reserved = false;
}

// Строгая проверка схемы URL для OTA. Отвергает "httpx://" и пустую строку,
// которые раньше проходили проверку по префиксу "http".
static inline bool ota_url_scheme_allowed(const char *url,
                                          bool allow_plain_http) {
    if (!url || !url[0]) return false;
    if (strncmp(url, "https://", 8) == 0) return true;
    if (allow_plain_http && strncmp(url, "http://", 7) == 0) return true;
    return false;
}
