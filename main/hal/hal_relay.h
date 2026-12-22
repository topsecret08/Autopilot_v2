#pragma once
#include <stdbool.h>
#include "esp_err.h"

void hal_relay_init(void);
esp_err_t hal_relay_set(int ch, bool on);
bool hal_relay_get(int ch); // подтверждённое последнее состояние команды, не физический readback
bool hal_relay_faulted(void);
bool hal_relay_fault_clear(void);
esp_err_t hal_relay_all_off(void);