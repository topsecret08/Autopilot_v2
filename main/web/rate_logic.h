#pragma once

#include <stdbool.h>
#include <stdint.h>

// Класс квоты маршрута. Находится здесь (а не в route_policy.h), чтобы
// конфигурация лимитов оставалась чистой и тестировалась на host.
typedef enum {
    RL_BUCKET_API = 0,
    RL_BUCKET_AUTH,
    RL_BUCKET_OTA,
    RL_BUCKET_CONFIG,
    RL_BUCKET_WS,
    RL_BUCKET_COUNT,
} rate_bucket_t;

// Лимиты на один класс квот. Значения подобраны так, чтобы поднять стоимость
// перебора ключей/WS-токенов и не ограничивать обычную работу PWA.
static inline void rate_bucket_limits(rate_bucket_t bucket, float *rate_per_s,
                                      float *burst) {
    float rate = 10.0f;
    float cap = 20.0f;
    switch (bucket) {
    case RL_BUCKET_AUTH:
        rate = 2.0f;
        cap = 5.0f;
        break;
    case RL_BUCKET_OTA:
        rate = 1.0f;
        cap = 2.0f;
        break;
    case RL_BUCKET_CONFIG:
        rate = 3.0f;
        cap = 6.0f;
        break;
    case RL_BUCKET_WS:
        rate = 5.0f;
        cap = 10.0f;
        break;
    case RL_BUCKET_API:
    default:
        break;
    }
    if (rate_per_s) *rate_per_s = rate;
    if (burst) *burst = cap;
}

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
