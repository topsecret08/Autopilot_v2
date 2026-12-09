#include "column_rise.h"

#include <math.h>

// Нижняя граница интервала между показаниями: защита от деления на ноль,
// если датчик отдал два разных значения с одной меткой времени.
#define COLUMN_RISE_MIN_SPAN_S 0.001f

void column_rise_init(column_rise_t *g) {
    if (!g) return;
    g->prev_c = NAN;
    g->prev_us = 0;
    g->last_us = 0;
    g->rise_s = 0.0f;
    g->calm_s = 0.0f;
    g->active = false;
}

void column_rise_reset(column_rise_t *g) {
    column_rise_init(g);
}

bool column_rise_sample(column_rise_t *g, float t_c, int64_t sample_us, int64_t now_us) {
    if (!g) return false;

    // Шаг опроса по реальным часам — нужен только для снятия, когда данных нет.
    float dt_s = 0.0f;
    if (g->last_us > 0 && now_us > g->last_us)
        dt_s = (float)(now_us - g->last_us) / 1000000.0f;
    g->last_us = now_us;

    if (!isfinite(t_c) || sample_us <= 0) {
        // Пропуск измерения рвёт «непрерывный рост» и приближает снятие.
        g->rise_s = 0.0f;
        g->prev_c = NAN;
        g->prev_us = 0;
        if (g->active) {
            g->calm_s += dt_s;
            if (g->calm_s >= COLUMN_RISE_RELEASE_S) g->active = false;
        }
        return g->active;
    }

    // Датчик ещё не обновился: значение из кэша. Ничего не считаем и не
    // сбрасываем — иначе редкие обновления 1-Wire ломают детектор.
    if (sample_us == g->prev_us) return g->active;

    if (g->prev_us > 0 && sample_us > g->prev_us) {
        float span_s = (float)(sample_us - g->prev_us) / 1000000.0f;
        if (span_s < COLUMN_RISE_MIN_SPAN_S) span_s = COLUMN_RISE_MIN_SPAN_S;
        float rate = (t_c - g->prev_c) / span_s;

        if (rate >= COLUMN_RISE_RATE_C_S) {
            g->rise_s += span_s;
            g->calm_s = 0.0f;
        } else {
            // Любая остановка роста сбрасывает накопление: нужен непрерывный рост.
            g->rise_s = 0.0f;
            if (fabsf(rate) < COLUMN_RISE_RELEASE_RATE_C_S) g->calm_s += span_s;
            else g->calm_s = 0.0f;
        }
    } else {
        // Первое показание или время ушло назад: рост не считаем.
        g->rise_s = 0.0f;
    }

    g->prev_c = t_c;
    g->prev_us = sample_us;

    if (g->rise_s >= COLUMN_RISE_HOLD_S) g->active = true;
    if (g->active && g->calm_s >= COLUMN_RISE_RELEASE_S) g->active = false;
    return g->active;
}

bool column_rise_active(const column_rise_t *g) {
    return g ? g->active : false;
}
