#pragma once
#include "core/valve_config.h"

void  valve_control_init(void);
void  valve_set_pct(int idx, float pct);
void  valve_set_pct_raw(int idx, float pct);
float valve_get_pct(int idx);
float valve_get_effective_pct(int idx);

// Замок переполнения: пока взведён, любой запрос открытия клапана
// принудительно превращается в 0. Снимается только явным сбросом.
void  valve_overflow_lock(bool locked);
bool  valve_overflow_lock_active(void);