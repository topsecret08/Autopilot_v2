#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Чистая проверка снимка сессии. При невалидных часах возраст не проверяется:
// лучше предложить продолжить сессию, чем потерять данные (как в session.c).
static inline bool session_snapshot_valid(size_t len, size_t expected_len,
                                          uint32_t magic,
                                          uint32_t expected_magic,
                                          int64_t saved_at, int64_t now,
                                          bool time_valid,
                                          int64_t max_age_sec) {
    if (len != expected_len || magic != expected_magic) return false;
    if (saved_at > 0 && time_valid) {
        int64_t age = now - saved_at;
        if (age < 0 || age > max_age_sec) return false;
    }
    return true;
}
