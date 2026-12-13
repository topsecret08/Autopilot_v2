#include "pressure_pt506.h"
#include "hal_adc.h"
#include "sensor_trim.h"
#include "config.h"
#include "esp_timer.h"
#include <math.h>

#define PT506_STALE_US (3000LL * 1000LL)

static bool  s_ready = false;
static float s_bar = NAN;
static int64_t s_last_us = 0;

// Опрос выполняется expansion-задачей; safety/API читают кэш, чтобы не
// блокировать аварийную задачу I2C-транзакцией.
void pt506_poll(void) {
#if !PT506_ENABLED
    return;
#endif
    int16_t raw = 0;
    if (!hal_adc2_read(PT506_ADS_CH, &raw)) {
        s_ready = false;
        s_bar = NAN;
        return;
    }
    float v = ((float)raw / 32768.0f) * 6.144f;
    float mA = (v / PT506_SHUNT_OHMS) * 1000.0f;
    // 4-20mA -> 0..PT506_RANGE_BAR
    float bar = (mA - 4.0f) / 16.0f * PT506_RANGE_BAR;
    if (!isfinite(bar)) {
        s_ready = false;
        s_bar = NAN;
        return;
    }
    bar = sensor_trim_apply_lin(bar, sensor_trim_pt506());
    if (bar < 0.0f) bar = 0.0f;
    s_bar = bar;
    s_ready = (mA > 2.0f); // обрыв провода: ток ниже ~2 мА
    s_last_us = esp_timer_get_time();
}

bool pt506_is_ready(void) {
    if (!s_ready || s_last_us <= 0) return false;
    return (esp_timer_get_time() - s_last_us) < PT506_STALE_US;
}

float pt506_pressure_bar(void) {
#if !PT506_ENABLED
    return NAN;
#else
    return pt506_is_ready() ? s_bar : NAN;
#endif
}
