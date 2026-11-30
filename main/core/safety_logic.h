#pragma once

#include <stdbool.h>

// Класс модуля для чистого правила safety gate. Значения совпадают с
// safety_class_t из safety_gate.h, но имеют отдельные имена, чтобы хедер
// можно было включать в host-тесты без ESP-IDF.
typedef enum {
    SAFETY_POL_CRITICAL = 0,
    SAFETY_POL_QUALITY,
    SAFETY_POL_EXPERIMENTAL,
} safety_pol_class_t;

static inline bool safety_policy_allows(safety_pol_class_t cls,
                                        bool verified, bool verify_enabled,
                                        bool shadow_off, bool safety_ok,
                                        bool estop) {
    if (!safety_ok || estop) return false;
    if (!verify_enabled) return cls == SAFETY_POL_CRITICAL;
    if (cls != SAFETY_POL_CRITICAL && !verified) return false;
    if (cls == SAFETY_POL_EXPERIMENTAL && shadow_off) return false;
    return true;
}
