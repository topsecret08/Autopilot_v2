#pragma once
#include <stdbool.h>

// Сторож резкого роста температуры колонны (царги).
//
// Срабатывает, когда температура растёт без остановки не меньше
// COLUMN_RISE_HOLD_S секунд со скоростью не ниже COLUMN_RISE_RATE_C_S.
// Снимается, когда рост прекратился на COLUMN_RISE_RELEASE_S секунд.
//
// Сторож только читает температуру и не управляет железом: действия
// (охлаждение, контроль флегмы) выполняет ctrl_cool_guard.

#define COLUMN_RISE_RATE_C_S          5.0f
#define COLUMN_RISE_HOLD_S            5.0f
#define COLUMN_RISE_RELEASE_RATE_C_S  1.0f
#define COLUMN_RISE_RELEASE_S         10.0f

typedef struct {
    float prev_c;
    float rise_s;
    float calm_s;
    bool  active;
} column_rise_t;

void column_rise_init(column_rise_t *g);
void column_rise_reset(column_rise_t *g);
// t_c — текущая температура, dt_s — шаг вызова. Возвращает новое состояние.
bool column_rise_tick(column_rise_t *g, float t_c, float dt_s);
bool column_rise_active(const column_rise_t *g);
