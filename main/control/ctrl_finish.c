#include "ctrl_finish.h"

#include "config.h"
#include "control/ctrl_dose.h"
#include "control/ctrl_heater.h"
#include "control/ctrl_phlegm_pump.h"
#include "control/ctrl_safety.h"
#include "control/ctrl_stepper.h"
#include "core/estop.h"
#include "core/events.h"
#include "core/hw_profile.h"
#include "core/session_recovery.h"
#include "core/state.h"
#include "hal/hal_mcp23017.h"
#include "hal/hal_relay.h"
#include "modes/mode_base.h"

#include "esp_log.h"
#include "esp_timer.h"

#include <stdio.h>

static const char *TAG = "FINISH";

static bool    s_active = false;
static int64_t s_until_us = 0;
static bool    s_log_saved = false;
static int     s_log_lines = 0;
static char    s_log_path[64] = "";

void ctrl_finish_init(void) {
    s_active = false;
    s_until_us = 0;
    s_log_saved = false;
    s_log_lines = 0;
    s_log_path[0] = '\0';
    process_state_t *st = state_get();
    st->finish_active = false;
    st->finish_left_s = 0;
}

static void cooling_on(void) {
    if (hw_has_device(HW_DEV_COOLING_PUMP)) hal_relay_set(RELAY_COOLING_PUMP, true);
    if (hw_has_device(HW_DEV_WATER_VALVE)) hal_relay_set(RELAY_WATER_VALVE, true);
}

static void cooling_off(void) {
    if (hw_has_device(HW_DEV_COOLING_PUMP)) hal_relay_set(RELAY_COOLING_PUMP, false);
    if (hw_has_device(HW_DEV_WATER_VALVE)) hal_relay_set(RELAY_WATER_VALVE, false);
}

bool ctrl_finish_start(void) {
    if (estop_actions_blocked()) return false;
    if (!ctrl_safety_ok()) return false;

    process_state_t *st = state_get();
    float cube = hw_temp_read_fast(HW_TEMP_CUBE);
    float col  = hw_temp_read_fast(HW_TEMP_COLUMN);

    // 1. Остановка процесса: нагрев, дозатор, клапаны, режим.
    ctrl_heater_force_off();
    ctrl_dose_stop();
    ctrl_stepper_stop_all();
    if (mode_get() && mode_get()->stop) mode_get()->stop();
    st->is_running = false;
    st->is_paused = false;

    // 2. Все выходы выключены, кроме охлаждения и насоса флегмы.
    hal_relay_all_off();
    hal_mcp23017_all_off();
    ctrl_phlegm_pump_force_off();   // дальше насос ведёт поплавок
    cooling_on();

    // 3. Логи: итоговая запись, запись журнала в файл, снимок сессии.
    events_log(EVENT_USER_ACTION,
               "WORK FINISH: %.1f C cube, %.1f C column, %.0f ml; cooling + phlegm for %d s",
               cube, col,
               st->heads_collected_ml + st->body_collected_ml + st->tails_collected_ml,
               CTRL_FINISH_COOL_S);

    char path[64] = "";
    s_log_lines = events_save_log(path, sizeof(path));
    s_log_saved = (s_log_lines >= 0);
    if (s_log_saved) {
        snprintf(s_log_path, sizeof(s_log_path), "%s", path);
        events_log(EVENT_INFO, "Log saved: %s (%d events)", s_log_path, s_log_lines);
    } else {
        s_log_lines = 0;
        s_log_path[0] = '\0';
        events_log(EVENT_WARNING, "Log save failed: internal flash not mounted");
    }
    session_save_now();

    s_until_us = esp_timer_get_time() + (int64_t)CTRL_FINISH_COOL_S * 1000000LL;
    s_active = true;
    st->finish_active = true;
    st->finish_left_s = CTRL_FINISH_COOL_S;
    ESP_LOGW(TAG, "work finish: cooling for %d s", CTRL_FINISH_COOL_S);
    return true;
}

void ctrl_finish_cancel(void) {
    if (!s_active) return;
    s_active = false;
    s_until_us = 0;
    process_state_t *st = state_get();
    st->finish_active = false;
    st->finish_left_s = 0;
    events_log(EVENT_INFO, "Work finish cancelled");
}

void ctrl_finish_poll(void) {
    if (!s_active) return;

    if (estop_actions_blocked() || !ctrl_safety_ok()) {
        // Защита уже сняла выходы; выдержку не продолжаем.
        s_active = false;
        s_until_us = 0;
        process_state_t *st = state_get();
        st->finish_active = false;
        st->finish_left_s = 0;
        return;
    }

    if (state_get()->is_running) {
        // Процесс снова запустили — выдержка больше не нужна.
        ctrl_finish_cancel();
        return;
    }

    int64_t left_us = s_until_us - esp_timer_get_time();
    process_state_t *st = state_get();
    if (left_us <= 0) {
        cooling_off();
        s_active = false;
        s_until_us = 0;
        st->finish_active = false;
        st->finish_left_s = 0;
        events_log(EVENT_INFO, "Work finish done: cooling OFF");
        return;
    }

    st->finish_active = true;
    st->finish_left_s = (uint8_t)((left_us + 999999LL) / 1000000LL);

    // Держим охлаждение включённым всю выдержку.
    cooling_on();
}

bool ctrl_finish_active(void) { return s_active; }

bool ctrl_finish_log_saved(void) { return s_log_saved; }
int  ctrl_finish_log_lines(void) { return s_log_lines; }
const char *ctrl_finish_log_path(void) { return s_log_path; }

int ctrl_finish_left_s(void) {
    if (!s_active) return 0;
    int64_t left_us = s_until_us - esp_timer_get_time();
    if (left_us <= 0) return 0;
    return (int)((left_us + 999999LL) / 1000000LL);
}
