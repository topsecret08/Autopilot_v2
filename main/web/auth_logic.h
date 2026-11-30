#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Constant-time сравнение двух строк. NULL считается несовпадением: во
// внешнем API пустой/невалидный токен никогда не должен проходить проверку.
static inline bool auth_token_eq(const char *a, const char *b) {
    if (!a || !b || !a[0] || !b[0]) return false;

    size_t la = strlen(a), lb = strlen(b);
    uint8_t diff = (uint8_t)(la ^ lb);
    size_t n = (la < lb) ? la : lb;
    for (size_t i = 0; i < n; i++) diff |= (uint8_t)(a[i] ^ b[i]);
    return diff == 0;
}

// Чистое правило проверки WS-токена. bootstrap_open=true сохраняет текущее
// поведение прошивки (до выдачи ключа handshake разрешён); политика маршрута
// решает, когда этот флаг выключается.
static inline bool auth_ws_token_ok(const char *token, const char *expected,
                                    int64_t now_us, int64_t expires_us,
                                    bool bootstrap_open) {
    if (bootstrap_open) return true;
    if (!token || !token[0] || !expected || !expected[0]) return false;
    if (now_us > expires_us) return false;
    return auth_token_eq(token, expected);
}
