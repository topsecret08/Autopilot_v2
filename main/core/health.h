#pragma once
#include <stdbool.h>

// Самодиагностика / health-check.
//
// /api/health доступен БЕЗ X-API-Key, но отдаёт только минимальный набор
// (level/version/uptime_s) — этого достаточно мониторингу и проверке
// «устройство в сети», в том числе до провижининга ключа. Полная
// диагностика (heap, RSSI, reset reason, этап процесса, контуры) —
// только по ключу через health_json().

typedef enum {
    HEALTH_OK = 0,
    HEALTH_DEGRADED,   // работает, но подсистема отсутствует (например, SD)
    HEALTH_FAIL,       // критический сбой
} health_level_t;

void              health_init(void);
health_level_t    health_level(void);
bool              health_check_healthy(void);
const char       *health_level_name(void);
const char       *health_json(void);         // полный (требует X-API-Key)
const char       *health_public_json(void);  // level/version/uptime_s
const char       *health_last_reason(void);
