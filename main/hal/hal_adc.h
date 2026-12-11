#pragma once
#include <stdint.h>
#include <stdbool.h>

void    hal_adc_init(void);
int16_t hal_adc_raw(int channel);          // channel 0..3, ADS1115 #1 (0x48); 0 при ошибке
bool    hal_adc_read(int channel, int16_t *out); // false при ошибке I2C/нет ADS1115
// Аналоговые величины возвращают NAN, если чтение ADS1115 невозможно:
// вызывающий код обязан отличать отказ датчика от честного нуля.
float   hal_adc_pressure_bar(void);        // 4-20 мА → 0-4 бар, NAN при отказе
float   hal_adc_vacuum_mbar(void);         // 0.5-4.5 В → 0-1000 мбар, NAN при отказе
float   hal_adc_spill_voltage(void);       // влажностный, NAN при отказе
float   hal_adc_vapor_ppm(void);           // MQ-3, NAN при отказе

int16_t hal_adc2_raw(int channel);         // channel 0..3, ADS1115 #2 (0x49)
bool    hal_adc2_read(int channel, int16_t *out); // false при ошибке I2C
// Быстрая пачка выборок для RMS (860 SPS); возвращает число отсчётов.
int     hal_adc2_burst(int channel, int16_t *out, int max, uint32_t window_ms);
float   hal_adc2_voltage(int channel);