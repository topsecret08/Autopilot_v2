#pragma once
#include <stdbool.h>
#include <stdint.h>

// Сторож резкого роста температуры колонны (царги).
//
// Скорость роста считается по реальному интервалу между НОВЫМИ показаниями
// датчика, а не по шагу опроса: 1-Wire обновляется раз в 1–3 с, поэтому
// одинаковое значение из кэша не должно обнулять накопление и не должно
// растягивать его во времени.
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
    float   prev_c;      // температура последнего учтённого показания
    int64_t prev_us;     // время последнего учтённого показания, 0 = нет
    int64_t last_us;     // время предыдущего вызова
    float   rise_s;      // накопленный непрерывный рост, с
    float   calm_s;      // накопленное спокойствие, с
    bool    active;
} column_rise_t;

void column_rise_init(column_rise_t *g);
void column_rise_reset(column_rise_t *g);

// t_c       — текущая температура (кэш датчика);
// sample_us — время нового показания датчика (hw_temp_last_update_us), 0 = нет данных;
// now_us    — текущее время.
// Возвращает новое состояние сторожа.
bool column_rise_sample(column_rise_t *g, float t_c, int64_t sample_us, int64_t now_us);

bool column_rise_active(const column_rise_t *g);
