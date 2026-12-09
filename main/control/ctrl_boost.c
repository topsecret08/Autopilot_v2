#include "ctrl_boost.h"
#include "boost_logic.h"

#include "config.h"
#include "control/ctrl_heater.h"
#include "control/ctrl_safety.h"
#include "core/control_config.h"
#include "core/estop.h"
#include "core/events.h"
#include "core/hw_profile.h"
#include "core/state.h"
#include "hal/hal_mcp23017.h"

#include <math.h>

#include "esp_log.h"

static const char *TAG = "BOOST";

static bool        s_active = false;
static bool        s_second_on = false;
static const char *s_reason = "";

static void second_heater(bool on) {
    if (s_second_on == on) return;
    if (!hal_mcp23017_is_ready()) return;
    hal_mcp23017_write_pin(MCP23017_SSR_BOOST_3PH_CH, on);
    s_second_on = on;
    ESP_LOGI(TAG, "second heater %s", on ? "ON" : "OFF");
}

// Разгон греет только в запущенном процессе (или в сервисном режиме),
// когда защиты разрешают нагрев.
static bool can_heat(void) {
    return (state_get()->is_running || control_config_service_enabled()) &&
           ctrl_safety_ok() && !estop_actions_blocked();
}

esp_err_t ctrl_boost_init(void) {
    s_active = false;
    s_reason = "";
    s_second_on = false;
    state_get()->boost_active = false;
    if (hal_mcp23017_is_ready())
        hal_mcp23017_write_pin(MCP23017_SSR_BOOST_3PH_CH, false);
    return ESP_OK;
}

esp_err_t ctrl_boost_start(void) {
    if (s_active) return ESP_OK;
    if (!can_heat()) return ESP_ERR_INVALID_STATE;

    s_active = true;
    s_reason = "";
    events_log(EVENT_USER_ACTION,
               "Boost ON: main %.0f%%, second heater ON, stop cube %.1f C / column %.1f C",
               control_config_get_boost_power_pct(),
               control_config_get_boost_stop_cube_c(),
               control_config_get_boost_stop_column_c());
    state_get()->boost_active = true;
    (void)ctrl_heater_boost_hold(true, control_config_get_boost_power_pct());
    // Второй ТЭН включается только если основной реально греет: при низком
    // уровне, пропаже датчика или запрете защиты мощность равна нулю.
    second_heater(ctrl_heater_get_percent() > 0.0f);
    return ESP_OK;
}

void ctrl_boost_stop(const char *reason) {
    if (!s_active) return;
    s_active = false;
    s_reason = reason ? reason : "";
    state_get()->boost_active = false;
    ctrl_heater_boost_hold(false, 0.0f);
    second_heater(false);
    events_log(EVENT_INFO, "Boost OFF (%s)", s_reason);
}

void ctrl_boost_poll(void) {
    if (!s_active) return;

    if (!can_heat()) {
        ctrl_boost_stop("safety or process stopped");
        return;
    }

    float cube = hw_temp_read_fast(HW_TEMP_CUBE);
    float col  = hw_temp_read_fast(HW_TEMP_COLUMN);
    if (boost_temp_reached(cube, col,
                           control_config_get_boost_stop_cube_c(),
                           control_config_get_boost_stop_column_c())) {
        ctrl_boost_stop("temperature reached");
        return;
    }

    // Держим уставку: режим продолжает считать свою мощность, а разгон
    // остаётся поверх неё.
    (void)ctrl_heater_boost_hold(true, control_config_get_boost_power_pct());
    second_heater(ctrl_heater_get_percent() > 0.0f);
}

bool ctrl_boost_active(void) { return s_active; }
const char *ctrl_boost_stop_reason(void) { return s_reason; }
