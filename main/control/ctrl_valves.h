#pragma once
#include <stdbool.h>
#include "esp_err.h"

void ctrl_valves_init(void);
void ctrl_valves_task(void *arg);               // медленный ШИМ SSR-клапанов
bool ctrl_valves_using_ssr(void);
bool ctrl_valves_faulted(void);
esp_err_t ctrl_valve_set_pct(int idx, float pct); // 0-100 → серва/SSR
void ctrl_valve_pulse(int idx, float pct);
esp_err_t ctrl_valves_close_all(void);