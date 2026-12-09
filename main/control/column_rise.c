#include "column_rise.h"

#include <math.h>

void column_rise_init(column_rise_t *g) {
    if (!g) return;
    g->prev_c = NAN;
    g->rise_s = 0.0f;
    g->calm_s = 0.0f;
    g->active = false;
}

void column_rise_reset(column_rise_t *g) {
    column_rise_init(g);
}

bool column_rise_tick(column_rise_t *g, float t_c, float dt_s) {
    if (!g) return false;
    if (!isfinite(t_c) || !isfinite(dt_s) || dt_s <= 0.0f) {
        // Пропуск измерения рвёт «непрерывный рост» и приближает снятие.
        g->rise_s = 0.0f;
        g->prev_c = NAN;
        if (g->active && isfinite(dt_s) && dt_s > 0.0f) {
            g->calm_s += dt_s;
            if (g->calm_s >= COLUMN_RISE_RELEASE_S) g->active = false;
        }
        return g->active;
    }

    float rate = 0.0f;
    if (isfinite(g->prev_c)) rate = (t_c - g->prev_c) / dt_s;
    g->prev_c = t_c;

    if (rate >= COLUMN_RISE_RATE_C_S) {
        g->rise_s += dt_s;
        g->calm_s = 0.0f;
    } else {
        // Любая остановка роста сбрасывает накопление: нужен непрерывный рост.
        g->rise_s = 0.0f;
        if (fabsf(rate) < COLUMN_RISE_RELEASE_RATE_C_S) g->calm_s += dt_s;
        else g->calm_s = 0.0f;
    }

    if (g->rise_s >= COLUMN_RISE_HOLD_S) g->active = true;
    if (g->active && g->calm_s >= COLUMN_RISE_RELEASE_S) g->active = false;
    return g->active;
}

bool column_rise_active(const column_rise_t *g) {
    return g ? g->active : false;
}
