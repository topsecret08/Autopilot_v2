#include "pressure_pt506.h"
#include "hal_adc.h"
#include "config.h"
#include <math.h>

static bool  s_ready = false;
static float s_bar = NAN;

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
    if (bar < 0.0f) bar = 0.0f;
    s_bar = bar;
    s_ready = (mA > 2.0f); // обрыв провода: ток ниже ~2 мА
}

float pt506_pressure_bar(void) {
#if !PT506_ENABLED
    return NAN;
#else
    return s_ready ? s_bar : NAN;
#endif
}

bool pt506_is_ready(void) { return s_ready; }
