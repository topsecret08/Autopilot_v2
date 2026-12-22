#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <math.h>

#include "config.h"

// NTC-термисторы на ADS1115 #3 (0x4A) и #4 (0x4B).
// Делитель: VREF -- R_series -- узел (AINx) -- NTC -- GND.
// Каналы 0..3 — #3, 4..7 — #4.

// Сопротивление NTC по напряжению делителя. NAN при коротком замыкании,
// обрыве или неверной конфигурации.
static inline float ntc_ohms_from_voltage(float v, float vref, float r_series) {
    if (!(vref > 0.0f) || !(r_series > 0.0f)) return NAN;
    if (!(v > 0.0f) || !(v < vref)) return NAN;
    return r_series * v / (vref - v);
}

// Beta-уравнение: R(T) = R25 * exp(B * (1/T - 1/T25)).
static inline float ntc_beta_celsius(float r_ohms, float r25, float beta) {
    if (!(r_ohms > 0.0f) || !(r25 > 0.0f) || !(beta > 1.0f)) return NAN;
    const float t25_k = 298.15f;
    float inv_t = 1.0f / t25_k + logf(r_ohms / r25) / beta;
    if (!(inv_t > 0.0f)) return NAN;
    return 1.0f / inv_t - 273.15f;
}

// Весь путь: напряжение -> сопротивление -> температура, °C.
static inline float ntc_voltage_to_celsius(float v, float vref, float r_series,
                                           float r25, float beta) {
    return ntc_beta_celsius(ntc_ohms_from_voltage(v, vref, r_series), r25, beta);
}

void ntc_init(void);

// Прочитать канал (0..NTC_CHANNELS-1) с кэшем NTC_CACHE_MS.
// false: канал не сконфигурирован, ADS1115 не отвечает, обрыв или КЗ.
bool ntc_read(int channel, float *celsius);
float ntc_read_c(int channel);          // NAN при ошибке
bool ntc_channel_ok(int channel);       // последнее чтение валидно и свежее
// Только чтение свежего кэша; никогда не запускает преобразование ADS1115.
bool ntc_read_cached(int channel, float *celsius);
int64_t ntc_last_update_us(int channel);
int ntc_online_channels(void);          // каналы с валидным чтением
int ntc_devices_present(void);          // 0..2 микросхемы на шине

// Калибровка на канал: R25 и B. Без вызова используются значения из config.h.
void ntc_set_calib(int channel, float r25, float beta);
void ntc_get_calib(int channel, float *r25, float *beta);
