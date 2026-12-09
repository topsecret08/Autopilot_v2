#include "ctrl_cool_guard.h"
#include "column_rise.h"

#include "config.h"
#include "core/events.h"
#include "core/hw_profile.h"
#include "core/state.h"
#include "control/ctrl_phlegm_pump.h"
#include "hal/hal_mcp23017.h"
#include "hal/hal_relay.h"

#include "esp_log.h"

static const char *TAG = "COOL_GUARD";

static column_rise_t s_rise;
static bool          s_active = false;

static bool mode_guarded(process_type_t t) {
    return t == PROCESS_RECTIFY || t == PROCESS_DISTILL ||
           t == PROCESS_DOUBLE || t == PROCESS_GABRIEL;
}

void ctrl_cool_guard_init(void) {
    column_rise_init(&s_rise);
    s_active = false;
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

void ctrl_cool_guard_poll(float dt_s) {
    process_state_t *st = state_get();

    if (!st->is_running || !mode_guarded(st->type) ||
        !hw_temp_available(HW_TEMP_COLUMN)) {
        column_rise_reset(&s_rise);
        s_active = false;
        st->cool_guard_active = false;
        return;
    }

    float col = hw_temp_read_fast(HW_TEMP_COLUMN);
    bool was = s_active;
    s_active = column_rise_tick(&s_rise, col, dt_s);
    st->cool_guard_active = s_active;

    if (s_active && !was) {
        cooling_on();
        if (st->type == PROCESS_RECTIFY) {
            bool level_high = ctrl_phlegm_pump_level_high();
            // Насос флегмы ведёт поплавок; здесь только страхуем высокий
            // уровень, если насос ещё не включился.
            if (level_high && !ctrl_phlegm_pump_is_on() &&
                hal_mcp23017_is_ready()) {
                hal_mcp23017_write_pin(MCP23017_SSR_PHLEGM_CH, true);
            }
            events_log(EVENT_WARNING,
                       "Column rise %.1f C: cooling ON, phlegm float %s",
                       col, level_high ? "HIGH" : "OK");
        } else {
            events_log(EVENT_WARNING, "Column rise %.1f C: cooling ON", col);
        }
    } else if (!s_active && was) {
        events_log(EVENT_INFO, "Column rise cleared; cooling stays ON");
    }
}

bool ctrl_cool_guard_active(void) { return s_active; }
