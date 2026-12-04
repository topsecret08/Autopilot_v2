#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "pid_params.h"

#define PID_STORE_NS "pid"

/* Загрузить параметры PID из NVS (или значения по умолчанию). */
esp_err_t pid_store_load(pid_params_t *out);

/* Сохранить параметры PID в NVS. */
esp_err_t pid_store_save(const pid_params_t *in);

/* Значения по умолчанию. */
void pid_store_defaults(pid_params_t *out);

/* Проверка допустимости коэффициентов/лимитов. */
bool pid_params_valid(const pid_params_t *p);

/* Применить параметры к ctrl_pid (tunings/setpoint/limits/sample time). */
void pid_store_apply(const pid_params_t *p);