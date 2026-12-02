#include "ctrl_overflow.h"

#include "ctrl_heater.h"
#include "ctrl_valve_control.h"
#include "core/events.h"
#include "core/state.h"
#include "web/telegram_notify.h"

static bool s_active = false;

void ctrl_overflow_init(void) {
    s_active = false;
    state_get()->overflow_latched = false;
    valve_overflow_lock(false);
    ctrl_heater_overflow_hold(false);
}

void ctrl_overflow_engage(const char *source) {
    bool first = !s_active;
    s_active = true;
    state_get()->overflow_latched = true;

    // Порядок важен: сначала закрываем отбор (замок сам закрывает клапаны),
    // затем ограничиваем нагрев.
    valve_overflow_lock(true);
    ctrl_heater_overflow_hold(true);

    if (first) {
        const char *reason = source ? source : "volume";
        events_log(EVENT_WARNING,
                   "Overflow (%s): valves closed, heating limited", reason);
        telegram_notify_alert("ПРЕДУПРЕЖДЕНИЕ",
                              "Переполнение ёмкости: клапаны закрыты, "
                              "нагрев ограничен");
    }
}

bool ctrl_overflow_active(void) { return s_active; }

void ctrl_overflow_clear(void) {
    s_active = false;
    state_get()->overflow_latched = false;
    valve_overflow_lock(false);
    ctrl_heater_overflow_hold(false);
}
