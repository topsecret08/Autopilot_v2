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

// NTC-каналы (ADS1115 #3 0x4A и #4 0x4B).
int16_t hal_adc3_raw(int channel);         // channel 0..3, ADS1115 #3
bool    hal_adc3_read(int channel, int16_t *out);
int16_t hal_adc4_raw(int channel);         // channel 0..3, ADS1115 #4
bool    hal_adc4_read(int channel, int16_t *out);

// Общий доступ по номеру микросхемы 1..4. range_v выбирает PGA:
// 4.096 В для NTC, 6.144 В по умолчанию. Возвращает код АЦП и
// напряжение через vref_mv в hal_ads_range_mv().
bool    hal_ads_read(int dev, int channel, float range_v, int16_t *out);
// Напряжение на входе по последнему коду, В; NAN при ошибке.
float   hal_ads_voltage(int dev, int channel, float range_v);
// Микросхема отвечает на шине (для карты оборудования).
bool    hal_ads_present(int dev);
