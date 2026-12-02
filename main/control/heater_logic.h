#pragma once

#include <stdbool.h>

// Чистая логика приоритета ручной/автоматической уставки.
static inline float heater_effective_pct(bool manual, float manual_pct,
                                         float auto_pct) {
    float v = manual ? manual_pct : auto_pct;
    if (!(v > 0.0f)) return 0.0f;
    if (v > 100.0f) return 100.0f;
    return v;
}

// Единая проверка блокировок нагрева. pct <= 0 всегда разрешено (это
// безопасное состояние). Отсутствующий необязательный датчик уровня не
// блокирует нагрев; обязательный неинициализированный — блокирует.
// Нагрев вне процесса разрешён только в сервисном режиме.
// temp_ok: есть валидное показание технологического датчика температуры.
// Без него нагрев запрещён — иначе сервисный/ручной нагрев работает вслепую.
static inline bool heater_power_allowed(float pct, bool estop,
                                        bool safety_ok, bool temp_ok,
                                        bool level_available,
                                        bool level_too_low,
                                        bool level_required_fault,
                                        bool process_or_service) {
    if (!(pct > 0.0f)) return true;
    if (estop || !safety_ok) return false;
    if (!temp_ok) return false;
    if (level_required_fault) return false;
    if (!process_or_service) return false;
    if (level_available && level_too_low) return false;
    return true;
}

// Поведение нагрева при переполнении приёмной ёмкости.
// Колонные режимы (ректификация, НБК, вакуум) сохраняют равновесие:
// мощность снижается на 10 %, чтобы колонна не захлебнулась.
// Прямой перегон (дистилляция, двойная, Габриэль) греться не должен.
#define OVERFLOW_DERATE_FACTOR 0.90f

static inline float overflow_heat_pct(bool direct_distill, float pct) {
    if (!(pct > 0.0f)) return 0.0f;
    if (direct_distill) return 0.0f;
    return pct * OVERFLOW_DERATE_FACTOR;
}
