#pragma once

#include <stdbool.h>
#include <stdint.h>

// Поправки датчиков. Все коэффициенты хранятся в NVS (namespace "calib"),
// по умолчанию — нулевое смещение и единичная шкала, то есть поправка не
// меняет показания.
//
// Линейная модель для давления/вакуума/пролива/рубашки:
//     показание = (сырое + zero) * span
// Для MQ-3:      показание = сырое * span + zero
// Для XGZP/BMP:  показание = сырое + zero
// Для ZMPT:      показание = сырое * span

#define TRIM_NTC_CHANNELS 8

typedef struct {
    float zero;
    float span;
} trim_lin_t;

void sensor_trim_init(void);
void sensor_trim_save(void);

// Текущие коэффициенты.
const trim_lin_t *sensor_trim_pressure(void);
const trim_lin_t *sensor_trim_vacuum(void);
const trim_lin_t *sensor_trim_spill(void);
const trim_lin_t *sensor_trim_vapor(void);
const trim_lin_t *sensor_trim_pt506(void);
const trim_lin_t *sensor_trim_xgzp(void);
const trim_lin_t *sensor_trim_baro(void);
const trim_lin_t *sensor_trim_zmpt(void);
float sensor_trim_ntc_offset(int channel);

// Установка коэффициентов (значения проверяются вызывающим кодом).
void sensor_trim_set_pressure(float zero, float span);
void sensor_trim_set_vacuum(float zero, float span);
void sensor_trim_set_spill(float zero, float span);
void sensor_trim_set_vapor(float zero, float span);
void sensor_trim_set_pt506(float zero, float span);
void sensor_trim_set_xgzp(float zero, float span);
void sensor_trim_set_baro(float zero, float span);
void sensor_trim_set_zmpt(float zero, float span);
void sensor_trim_set_ntc_offset(int channel, float offset_c);
void sensor_trim_reset_all(void);

// Применение поправок. Все функции сохраняют NAN.
float sensor_trim_apply_lin(float raw, const trim_lin_t *c);
float sensor_trim_apply_add(float raw, const trim_lin_t *c);
float sensor_trim_apply_mul(float raw, const trim_lin_t *c);
float sensor_trim_apply_ntc(int channel, float raw);
