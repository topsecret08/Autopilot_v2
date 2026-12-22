#include "ctrl_heater.h"
#include "heater_logic.h"

#include "regulator_driver.h"
#include "verify/shadow.h"
#include "hal/hal_dac.h"
#include "hal/hal_lsa_pwm.h"
#include "hal/hal_1wire.h"
#include "hal/zmpt_rms.h"
#include "predictive_heat.h"
#include "energy_anomaly.h"
#include "control/ctrl_safety.h"
#include "control/ctrl_overflow.h"
#include "core/control_config.h"
#include "core/state.h"
#include "core/events.h"
#include "core/watchdog.h"
#include "core/hw_profile.h"
#include "core/estop.h"
#include "level/level_sensor.h"
#include "config.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <math.h>

static volatile float s_pct = 0.0f;
static volatile float s_auto_pct = 0.0f;
static volatile float s_manual_pct = 0.0f;
static volatile bool  s_manual = false;
static volatile bool  s_trend_cut = false;
static volatile bool  s_overflow_hold = false;
static volatile bool  s_boost = false;
static volatile float s_boost_pct = 0.0f;
static SemaphoreHandle_t s_mtx = NULL;

static void lock(void) {
    if (s_mtx) xSemaphoreTake(s_mtx, portMAX_DELAY);
}
static void unlock(void) {
    if (s_mtx) xSemaphoreGive(s_mtx);
}

static float clamp_power(float pct) {
    if (!isfinite(pct) || pct <= 0.0f) return 0.0f;
    if (pct >= 100.0f) return 100.0f;
    return pct;
}

static bool temp_reading_ok(float t) {
    return isfinite(t) && t > -50.0f && t < 125.0f;
}

// Нагрев без валидного технологического датчика недопустим: при потере
// DS18B20 мощность обязана сниматься, а не оставаться на последней уставке.
static bool heater_temp_ok(void) {
    process_type_t type = state_get()->type;
    // В ректификации главный датчик — колонна: потеря куба нагрев не снимает,
    // она портит только расчёт остатка спирта.
    if (type == PROCESS_RECTIFY) {
        return hw_temp_available(HW_TEMP_COLUMN) &&
               temp_reading_ok(hw_temp_read_fast(HW_TEMP_COLUMN));
    }
    if (hw_temp_available(HW_TEMP_CUBE))
        return temp_reading_ok(hw_temp_read_fast(HW_TEMP_CUBE));

    if (type == PROCESS_FERMENT && hw_temp_available(HW_TEMP_TANK))
        return temp_reading_ok(hw_temp_read_fast(HW_TEMP_TANK));
    if (type == PROCESS_PVK) {
        if (hw_temp_available(HW_TEMP_JACKET))
            return temp_reading_ok(hw_temp_read_fast(HW_TEMP_JACKET));
        if (hw_temp_available(HW_TEMP_TANK))
            return temp_reading_ok(hw_temp_read_fast(HW_TEMP_TANK));
    }
    return false;
}

static bool heater_allowed(float pct) {
    bool process_or_service = state_get()->is_running ||
                              control_config_service_enabled();
    bool level_on = hw_has_device(HW_DEV_LEVEL);
    return heater_power_allowed(pct, estop_actions_blocked(), ctrl_safety_ok(),
                                heater_temp_ok(),
                                level_on && level_is_available(),
                                level_on && level_is_too_low(),
                                level_on && level_is_required_fault(),
                                process_or_service);
}

// Ограничение мощности при росте температуры.
static float trend_guard(float pct) {
    s_trend_cut = false;
    if (pct <= 0.0f) return 0.0f;
    if (hal_1wire_count() <= 0) return pct;

    if (!hw_temp_available(HW_TEMP_CUBE)) return pct;
    if (hw_temp_rising(HW_TEMP_CUBE) && pct > TREND_GUARD_MIN_PCT) {
        float cut = pct * HEATER_TREND_CUT;
        if (cut < TREND_GUARD_MIN_PCT) cut = TREND_GUARD_MIN_PCT;
        if (cut < pct) {
            s_trend_cut = true;
            return cut;
        }
    }
    return pct;
}

static float s_power_v_nom = 220.0f;
static bool  s_zmpt_anomaly = false;
static energy_anomaly_t s_ea;
static bool s_ea_init = false;

static float power_compensate_pct(float pct) {
    if (pct <= 0.0f) return 0.0f;
    if (zmpt_rms_fault()) {
        if (!s_zmpt_anomaly) {
            s_zmpt_anomaly = true;
            events_log(EVENT_WARNING, "ZMPT: fault, power compensation disabled");
        }
        return pct;
    }
    float v = zmpt_rms_ctrl_v();
    if (!isfinite(v) || v < 150.0f || v > 260.0f) return pct;

    bool anomaly = (v < 195.0f || v > 245.0f);
    if (anomaly && !s_zmpt_anomaly) {
        s_zmpt_anomaly = true;
        events_log(EVENT_WARNING, "ZMPT: voltage anomaly %.1fV, compensating", v);
    } else if (!anomaly && s_zmpt_anomaly) {
        s_zmpt_anomaly = false;
        events_log(EVENT_INFO, "ZMPT: voltage back to normal %.1fV", v);
    }

    float ratio = s_power_v_nom / v;
    float compensated = pct * ratio * ratio;
    float max_boost = pct * 1.30f;
    if (compensated > max_boost) compensated = max_boost;
    if (compensated > 100.0f) compensated = 100.0f;
    if (compensated < 0.0f) compensated = 0.0f;
    return compensated;
}

// Применение мощности с компенсацией просадки/аномалий ZMPT. Вызывать под mutex.
static esp_err_t heater_apply(float pct) {
    // Разгон задаёт мощность поверх режима и ручной уставки.
    if (s_boost) pct = s_boost_pct;
    pct = clamp_power(pct);

    if (s_overflow_hold)
        pct = overflow_heat_pct(ctrl_overflow_direct_distill(state_get()->type),
                                pct);

    if (!heater_allowed(pct))
        pct = 0.0f;

    pct = trend_guard(pct);
    // Модельно-предиктивное ограничение: не допускаем прогнозируемый перегрев колонны.
    {
        process_state_t *st = state_get();
        st->predictive_heat_active = false;
        st->mpc_target_c = 0.0f;
        st->mpc_predicted_c = NAN;
        st->mpc_power_pct = pct;
        if (hw_temp_available(HW_TEMP_COLUMN)) {
            float col = hw_temp_read(HW_TEMP_COLUMN);
            float tgt = st->target_column_t;
            if (isfinite(col) && isfinite(tgt) && tgt > 0.0f) {
                pred_heat_in_t pin = {
                    .target_c = tgt,
                    .current_c = col,
                    .rate_c_min = hw_temp_slope(HW_TEMP_COLUMN),
                    .dt_s = 0.5f,
                    .max_power_pct = pct,
                };
                pred_heat_out_t pout = predictive_heat_limit(&pin);
                st->mpc_target_c = tgt;
                st->mpc_predicted_c = pout.predicted_c;
                st->mpc_power_pct = pout.cap_pct;
                st->predictive_heat_active = pout.active;
                if (pout.active && pout.cap_pct < pct) pct = pout.cap_pct;
            }
        }
    }
    float apply_pct = power_compensate_pct(pct);
    s_pct = pct;
    state_get()->power_percent = pct;

    // Внешний регулятор получает логическую мощность; DAC/LSA — компенсированную.
    if (control_config_get_regulator() != REGULATOR_NONE) {
        hal_dac_set_percent(0);
        hal_lsa_pwm_force_off();

        if (!regulator_is_ready()) {
            regulator_emergency_off();
            s_pct = 0.0f;
            state_get()->power_percent = 0.0f;
            return ESP_ERR_INVALID_STATE;
        }

        esp_err_t err = regulator_set_power(pct);
        if (err != ESP_OK) {
            regulator_emergency_off();
            s_pct = 0.0f;
            state_get()->power_percent = 0.0f;
        }
        shadow_tick_heater(s_pct);
        return err;
    }

    // DAC и PWM — альтернативные физические выходы в разных сборках.
    // Достаточно подтверждения хотя бы одного драйвера; если отказали оба,
    // нельзя оставлять запрошенную мощность в телеметрии.
    esp_err_t dac_err = hal_dac_set_percent(apply_pct);
    esp_err_t pwm_err = hal_lsa_pwm_set_duty_pct(apply_pct);
    if (apply_pct > 0.0f && dac_err != ESP_OK && pwm_err != ESP_OK) {
        (void)hal_dac_set_percent(0.0f);
        hal_lsa_pwm_force_off();
        s_pct = 0.0f;
        state_get()->power_percent = 0.0f;
        shadow_tick_heater(0.0f);
        events_log(EVENT_WARNING, "Heater output failure: DAC=%s PWM=%s",
                   esp_err_to_name(dac_err), esp_err_to_name(pwm_err));
        return ESP_ERR_INVALID_STATE;
    }
    shadow_tick_heater(apply_pct);
    return ESP_OK;
}

void ctrl_heater_init(void) {
    if (!s_mtx) s_mtx = xSemaphoreCreateMutex();

    lock();
    s_pct = 0.0f;
    s_auto_pct = 0.0f;
    s_manual_pct = 0.0f;
    s_manual = false;
    s_boost = false;
    s_boost_pct = 0.0f;

    hal_dac_init();
    hal_dac_set_percent(0);
    hal_lsa_pwm_force_off();

    esp_err_t err = regulator_init_from_config();
    if (err != ESP_OK && control_config_get_regulator() != REGULATOR_NONE) {
        ESP_LOGE("HEATER", "regulator init failed: %s; output stays off",
                 esp_err_to_name(err));
        regulator_emergency_off();
        events_log(EVENT_WARNING, "Heater: regulator not ready (%s)",
                   esp_err_to_name(err));
    }
    unlock();
}

void ctrl_heater_set_percent(float pct) {
    pct = clamp_power(pct);

    lock();
    s_auto_pct = pct;
    // Режим продолжает вычисления, но не затирает ручную уставку.
    esp_err_t err = heater_apply(heater_effective_pct(s_manual, s_manual_pct, pct));
    unlock();
    if (err != ESP_OK) ctrl_safety_trigger("HEATER_OUTPUT_IO");
}

esp_err_t ctrl_heater_manual_set(float pct) {
    if (!isfinite(pct)) return ESP_ERR_INVALID_ARG;
    pct = clamp_power(pct);

    if (!heater_allowed(pct))
        return ESP_ERR_INVALID_STATE;

    lock();
    s_boost = false;      // ручная мощность отменяет разгон
    s_manual_pct = pct;
    s_manual = true;
    esp_err_t err = heater_apply(pct);
    if (err != ESP_OK) {
        s_manual = false;
        s_manual_pct = 0.0f;
        (void)heater_apply(0.0f);
    }
    unlock();
    if (err != ESP_OK) ctrl_safety_trigger("HEATER_OUTPUT_IO");
    return err;
}

void ctrl_heater_set_auto(void) {
    lock();
    s_manual = false;
    esp_err_t err = heater_apply(s_auto_pct);
    unlock();
    if (err != ESP_OK) ctrl_safety_trigger("HEATER_OUTPUT_IO");
}

void ctrl_heater_force_off(void) {
    lock();
    s_boost = false;
    s_boost_pct = 0.0f;
    s_manual = false;
    s_manual_pct = 0.0f;
    s_auto_pct = 0.0f;
    s_pct = 0.0f;
    state_get()->power_percent = 0.0f;

    hal_dac_set_percent(0);
    hal_lsa_pwm_force_off();
    regulator_emergency_off();
    unlock();
}

void ctrl_heater_overflow_hold(bool hold) {
    lock();
    s_overflow_hold = hold;
    // Ограничение должно вступить в силу сразу, не ожидая следующего
    // пересчёта режима: переприменяем текущую уставку.
    esp_err_t err = ESP_OK;
    if (hold) err = heater_apply(s_manual ? s_manual_pct : s_auto_pct);
    unlock();
    if (err != ESP_OK) ctrl_safety_trigger("HEATER_OUTPUT_IO");
}

bool ctrl_heater_overflow_hold_active(void) { return s_overflow_hold; }

bool ctrl_heater_manual_active(void) { return s_manual; }
float ctrl_heater_get_percent(void) { return s_pct; }
float ctrl_heater_get_auto_percent(void) { return s_auto_pct; }
bool ctrl_heater_trend_cut_active(void) { return s_trend_cut; }

void ctrl_heater_boost_hold(bool hold, float pct) {
    lock();
    s_boost = hold;
    s_boost_pct = hold ? clamp_power(pct) : 0.0f;
    esp_err_t err = heater_apply(hold ? s_boost_pct
                                      : (s_manual ? s_manual_pct : s_auto_pct));
    unlock();
    if (err != ESP_OK) ctrl_safety_trigger("HEATER_OUTPUT_IO");
}

bool ctrl_heater_boost_active(void) { return s_boost; }

bool ctrl_heater_service_set(float pct) {
    lock();
    esp_err_t err = heater_apply(clamp_power(pct));
    unlock();
    if (err != ESP_OK) ctrl_safety_trigger("HEATER_OUTPUT_IO");
    return err == ESP_OK;
}

void ctrl_heater_task(void *arg) {
    (void)arg;
    wd_register("heater", 3000, false);
    energy_anomaly_init(&s_ea);
    s_ea_init = true;

    bool last_cut = false;
    bool last_ea = false;
    while (1) {
        WD_FEED("heater");

        bool cut = s_trend_cut;
        if (cut != last_cut) {
            last_cut = cut;
            events_log(EVENT_INFO, "Heater: trend guard %s (slope %.1f C/min)",
                       cut ? "ON" : "off",
                       hw_temp_slope(HW_TEMP_CUBE));
        }

        energy_sample_t es = {
            .v = zmpt_rms_ctrl_v(),
            .power_pct = s_pct,
            .temp_cube = hw_temp_read(HW_TEMP_CUBE),
            .dt_s = 0.5f,
        };
        energy_anomaly_tick(&s_ea, &es);
        bool ea = energy_anomaly_any(&s_ea);
        if (ea && !last_ea) {
            events_log(EVENT_WARNING, "Energy anomaly: %s", energy_anomaly_reason(&s_ea));
        }
        last_ea = ea;

        vTaskDelay(pdMS_TO_TICKS(500));
    }
}
