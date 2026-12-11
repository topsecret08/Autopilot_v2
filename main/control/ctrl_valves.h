#pragma once
#include <stdbool.h>

void ctrl_valves_init(void);
void ctrl_valves_task(void *arg);               // медленный ШИМ SSR-клапанов
void ctrl_valve_set_pct(int idx, float pct);    // 0-100 → серва/SSR
void ctrl_valve_pulse(int idx, float pct);
void ctrl_valves_close_all(void);