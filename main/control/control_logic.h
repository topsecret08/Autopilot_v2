#pragma once

#include <math.h>
#include <stdbool.h>
#include <stdint.h>

// Чистые правила валидации входов регулятора. Не меняют поведение прошивки:
// повторяют проверки, уже используемые в ctrl_pid.c / ctrl_dose.c.
static inline bool pid_input_valid(float value) {
    return isfinite(value) && value > -50.0f;
}

static inline double pid_gain_or_default(float value, double fallback) {
    return (value > 0.0f) ? (double)value : fallback;
}

static inline double pid_sample_ms_or_default(float value, double fallback) {
    return (value > 0.0f) ? (double)value : fallback;
}

static inline float dose_rate_clamp(float rate_mlmin, float fallback,
                                    float max_rate) {
    if (!isfinite(rate_mlmin)) {
        // +Inf округляется до максимума (как старое сравнение > max),
        // -Inf и NaN — к безопасному fallback.
        rate_mlmin = (isnan(rate_mlmin) || signbit(rate_mlmin))
                         ? fallback : max_rate;
    } else if (rate_mlmin <= 0.0f) {
        rate_mlmin = fallback;
    }
    if (rate_mlmin > max_rate) rate_mlmin = max_rate;
    return rate_mlmin;
}

static inline uint32_t dose_step_period_us(float rate_mlmin,
                                           uint32_t steps_per_ml,
                                           float fallback_rate,
                                           float max_rate,
                                           uint32_t min_us) {
    if (steps_per_ml == 0) return 1000000u;

    float rate = dose_rate_clamp(rate_mlmin, fallback_rate, max_rate);
    float steps_per_s = (rate / 60.0f) * (float)steps_per_ml;
    if (!isfinite(steps_per_s) || steps_per_s < 0.1f) steps_per_s = 0.1f;

    float us = 1000000.0f / steps_per_s;
    if (!isfinite(us)) us = 1000000.0f;
    if (us < (float)min_us) us = (float)min_us;
    if (us > 1000000.0f) us = 1000000.0f;
    return (uint32_t)us;
}

// Заявка на дозу отклоняется при невалидном объёме, отсутствии устройства,
// активном safety/estop или занятой очереди. Проверка isfinite усилена:
// NaN раньше проходил условие volume_ml <= 0 и попадал в преобразование
// в uint32_t (неопределённое поведение).
static inline bool dose_volume_valid(float volume_ml) {
    return isfinite(volume_ml) && volume_ml > 0.0f;
}

static inline bool dose_request_valid(float volume_ml, bool hw_ok,
                                      bool safety_ok, bool estop_blocked,
                                      bool queue_ok) {
    if (!hw_ok || !safety_ok || estop_blocked || !queue_ok) return false;
    return dose_volume_valid(volume_ml);
}

// Направление насоса переключается только когда дозатор свободен.
static inline bool dose_dir_change_allowed(bool busy) { return !busy; }
