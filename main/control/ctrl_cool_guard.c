#include "ctrl_cool_guard.h"
#include "column_rise.h"

#include "config.h"
#include "core/events.h"
#include "core/hw_profile.h"
#include "core/state.h"
#include "control/ctrl_phlegm_pump.h"
#include "hal/hal_relay.h"

#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "COOL_GUARD";

static column_rise_t s_rise;
static bool          s_active = false;
static bool          s_float_high = false;

static bool mode_guarded(process_type_t t) {
    return t == PROCESS_RECTIFY || t == PROCESS_DISTILL ||
           t == PROCESS_DOUBLE || t == PROCESS_GABRIEL;
}

void ctrl_cool_guard_init(void) {
    column_rise_init(&s_rise);
    s_active = false;
    s_float_high = false;
}

static void cooling_on(void) {
    if (hw_has_device(HW_DEV_COOLING_PUMP)) {
        hal_relay_set(RELAY_COOLING_PUMP, true);
        ESP_LOGW(TAG, "cooling pump ON");
    }
    if (hw_has_device(HW_DEV_WATER_VALVE)) {
        hal_relay_set(RELAY_WATER_VALVE, true);
        ESP_LOGW(TAG, "water valve ON");
    }
}

// Выходом управляет только ctrl_phlegm_pump_poll, здесь — журнал.
static void log_float(void) {
    if (!ctrl_phlegm_pump_level_valid()) return;
    bool high = ctrl_phlegm_pump_level_high();
    if (high && !s_float_high) {
        events_log(EVENT_WARNING, "Phlegm float HIGH: pump follows level");
    }
    s_float_high = high;
}

void ctrl_cool_guard_poll(float dt_s) {
    (void)dt_s;
    process_state_t *st = state_get();

    if (!st->is_running || !mode_guarded(st->type) ||
        !hw_temp_available(HW_TEMP_COLUMN)) {
        column_rise_reset(&s_rise);
        s_active = false;
        s_float_high = false;
        st->cool_guard_active = false;
        return;
    }

    // Флегма: следим за поплавком всю ректификацию, не только при срабатывании.
    if (st->type == PROCESS_RECTIFY) log_float();

    float col = hw_temp_read_fast(HW_TEMP_COLUMN);
    int64_t sample_us = hw_temp_last_update_us(HW_TEMP_COLUMN);
    bool was = s_active;
    s_active = column_rise_sample(&s_rise, col, sample_us, esp_timer_get_time());
    st->cool_guard_active = s_active;

    if (s_active && !was) {
        cooling_on();
        if (st->type == PROCESS_RECTIFY) {
            bool level_high = ctrl_phlegm_pump_level_high();
            events_log(EVENT_WARNING,
                       "Column rise %.1f C: cooling ON, phlegm float %s",
                       col, !ctrl_phlegm_pump_level_valid() ? "нет данных" :
                            (level_high ? "HIGH" : "OK"));
        } else {
            events_log(EVENT_WARNING, "Column rise %.1f C: cooling ON", col);
        }
    } else if (!s_active && was) {
        events_log(EVENT_INFO, "Column rise cleared; cooling stays ON");
    }
}

bool ctrl_cool_guard_active(void) { return s_active; }
