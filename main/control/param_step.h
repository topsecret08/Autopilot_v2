#pragma once

#include <stdint.h>

/* Шаг ручного ввода равен последнему разряду отображаемого значения.
 * Источник — decimals из реестра параметров, а не строчное форматирование UI.
 * Функция чистая и доступна host-тестам без ESP-IDF.
 */
static inline float param_step_from_decimals(uint8_t decimals)
{
    float step = 1.0f;
    if (decimals > 6) decimals = 6;
    for (uint8_t i = 0; i < decimals; ++i) step /= 10.0f;
    return step;
}
