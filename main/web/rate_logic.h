#pragma once

#include <stdbool.h>
#include <stdint.h>

// Чистое пополнение token bucket. Сохраняет семантику прошивки:
// пополнение только при dt > 0, ёмкость ограничена burst, запрос
// потребляет один токен при tokens >= 1.0.
static inline bool rate_bucket_take(float *tokens, int64_t now_us,
                                    int64_t *last_us, float rate_per_s,
                                    float burst) {
    if (!tokens || !last_us) return false;
    if (!(rate_per_s > 0.0f) || !(burst > 0.0f)) return false;

    int64_t dt = now_us - *last_us;
    if (dt > 0) {
        *tokens += ((float)dt / 1e6f) * rate_per_s;
        if (*tokens > burst) *tokens = burst;
        *last_us = now_us;
    }

    if (*tokens >= 1.0f) {
        *tokens -= 1.0f;
        return true;
    }
    return false;
}

// Retry-After без утечки состояния клиента: минимум 1 с, как в HTTP-ответе.
static inline float rate_bucket_retry_after_s(float tokens, float rate_per_s) {
    if (!(rate_per_s > 0.0f)) return 1.0f;
    float need = 1.0f - tokens;
    if (!(need > 0.0f)) return 0.0f;
    float s = need / rate_per_s;
    return (s < 1.0f) ? 1.0f : s;
}
