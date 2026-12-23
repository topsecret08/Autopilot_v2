#include "ctrl_safety.h"
#include "ctrl_heater.h"
#include "ctrl_overflow.h"
#include "ctrl_dose.h"
#include "ctrl_stepper.h"
#include "ctrl_phlegm_pump.h"
#include "ctrl_boost.h"
#include "ctrl_cool_guard.h"
#include "ctrl_finish.h"
#include "alcohol_balance.h"
#include "core/control_config.h"
#include "core/estop.h"
#include "core/hw_profile.h"
#include "core/state.h"
#include "core/events.h"
#include "core/event_bus.h"
#include "hal/hal_safety_relay.h"
#include "hal/hal_ext_watchdog.h"
#include "core/flags.h"
#include "core/watchdog.h"
#include "hal/hal_1wire.h"
#include "hal/hal_adc.h"
#include "hal/hal_relay.h"
#include "hal/hal_mcp23017.h"
#include "hal/hal_lsa_pwm.h"
#include "hal/baro.h"
#include "hal/pressure_sensor.h"
#include "hal/pressure_pt506.h"
#include "hal/pressure_xgzp6897d.h"
#include "ctrl_valves.h"
#include "reflux.h"
#include "ctrl_time_predict.h"
#include "level/level_sensor.h"
#include "web/telegram_notify.h"
#include "config.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include <math.h>

static const char *TAG = "safety";

// Период safety-задачи. Все проверки — неблокирующие: датчики читаются
// из кэша (1-Wire опрашивается отдельной задачей), I2C-барометр — из
// своей задачи, проток — из счётчика импульсов.
#define SAFETY_PERIOD_MS 100

// Сколько времени без протока допускается при включённом нагреве.

static volatile bool s_ok = true;
// Heartbeat only proves the task is scheduled; require its first full safety scan.
static volatile bool s_monitor_ready = false;

/* edge-детекторы для уведомлений, чтобы не спамить Telegram */
static bool s_level_low_last = false;
static bool s_run_done_notified = false;
static bool s_dry_run_latched = false;
static bool s_level_fault_latched = false;
static bool s_was_running = false;
static bool s_cube_lost_logged = false;
static char s_reset_error[64] = "";

// Роль считается настроенной, даже если датчик пропал с шины: потеря
// DS18B20 не должна отключать проверку SENSOR_LOST (fail-open).
static bool temp_role_configured(hw_temp_role_t role) {
    return hw_temp_index(role) >= 0 || hw_temp_backup_index(role) >= 0;
}

static esp_err_t reset_refused(const char *why) {
    snprintf(s_reset_error, sizeof(s_reset_error), "%s", why);
    events_log(EVENT_WARNING, "Safety reset refused: %s", why);
    return ESP_ERR_INVALID_STATE;
}

const char *ctrl_safety_reset_error(void) { return s_reset_error; }

void ctrl_safety_init(void) {
    ctrl_overflow_init();
    s_ok = true;
    s_monitor_ready = false;
    s_level_low_last = false;
    s_run_done_notified = false;
    s_dry_run_latched = false;
    s_level_fault_latched = false;
    s_was_running = false;
    s_cube_lost_logged = false;
    s_reset_error[0] = '\0';
}

static bool s_startup_failed;

void ctrl_safety_startup_failed(void) {
    s_startup_failed = true;
    ctrl_safety_trigger("TASK_START_FAILED");
}

bool ctrl_safety_ok(void) { return s_ok && s_monitor_ready && !s_startup_failed; }

void ctrl_safety_trigger(const char *reason) {
    if (!s_ok) {
        // Система уже в аварии: повторно выходы не дёргаем, но сохраняем
        // последнюю причину — она важна для диагностики.
        process_state_t *st = state_get();
        if (reason && strcmp(st->emergency_reason, reason) != 0) {
            strncpy(st->emergency_reason, reason,
                    sizeof(st->emergency_reason) - 1);
            st->emergency_reason[sizeof(st->emergency_reason) - 1] = '\0';
        }
        return;
    }
    s_ok = false;

    ctrl_heater_force_off();
#if !defined(CONFIG_SAFETY_RELAY_ENABLE) || CONFIG_SAFETY_RELAY_ENABLE
    hal_safety_relay_force_open();
#endif
    hal_relay_all_off();
            hal_mcp23017_all_off();
            ctrl_phlegm_pump_force_off();
            hal_lsa_pwm_force_off();
    ctrl_dose_stop();
    ctrl_stepper_stop_all();
    // Флегма/отбор управляются сервой напрямую — закрыть и остановить.
    reflux_enable(false);
    ctrl_valves_close_all();

    process_state_t *st = state_get();
    st->emergency = true;
    strncpy(st->emergency_reason, reason, sizeof(st->emergency_reason) - 1);
    st->emergency_reason[sizeof(st->emergency_reason) - 1] = '\0';
    st->is_running = false;

    events_log(EVENT_EMERGENCY, "SAFETY: %s", reason);
    bus_event_t ev = {
        .prio = EV_CRITICAL,
        .type = reason ? reason : "SAFETY",
        .source_id = 0,
        .msg = reason ? reason : "safety",
        .ts_us = esp_timer_get_time(),
    };
    event_bus_publish(&ev);
    telegram_notify_alert("АВАРИЯ", reason);
}

esp_err_t ctrl_safety_reset(void) {
    if (s_startup_failed) return reset_refused("Не запущены задачи контроллера");
    if (!s_monitor_ready) return reset_refused("Safety monitor не выполнил первую проверку");
    process_state_t *st = state_get();
    if (st->is_running || ctrl_heater_get_percent() > 0.0f)
        return reset_refused("stop the process and cut heating first");
    if (estop_is_pressed())
        return reset_refused("E-STOP active (release the button first)");
    if (estop_bench_mode())
        return reset_refused("SENSOR_ONLY_BENCH: actions blocked");
    if (hal_mcp23017_faulted()) {
        if (ctrl_safety_ok()) return reset_refused("Дождитесь остановки по ошибке MCP23017");
        if (hal_mcp23017_init() != ESP_OK || ctrl_phlegm_pump_init() != ESP_OK)
            return reset_refused("MCP23017: нет подтверждения отключения выходов");
    }
    const bool relay_configured =
        hw_has_device(HW_DEV_COOLING_PUMP) ||
        hw_has_device(HW_DEV_WATER_VALVE) ||
        hw_has_device(HW_DEV_STIRRER) ||
        hw_has_device(HW_DEV_VACUUM_PUMP);
    if (relay_configured && hal_relay_all_off() != ESP_OK)
        return reset_refused("Grove SSR: нет подтверждения отключения выходов");
    if (relay_configured && !hal_relay_fault_clear())
        return reset_refused("Grove SSR: ошибка реле не сброшена");
    if (!relay_configured) (void)hal_relay_fault_clear();
    if (hw_has_device(HW_DEV_VALVES)) {
        ctrl_valves_init();
        if (ctrl_valves_close_all() != ESP_OK)
            return reset_refused("Клапаны: нет подтверждения команды закрытия");
    }
    if (!estop_acknowledge())
        return reset_refused("E-STOP latch is not cleared / forced");
    if (level_is_available() && level_is_too_low() &&
        hw_has_device(HW_DEV_LEVEL))
        return reset_refused("liquid level is still low");
    if (level_is_required_fault() && hw_has_device(HW_DEV_LEVEL))
        return reset_refused("required level sensor is not available");

    s_ok = true;
    s_dry_run_latched = false;
    s_reset_error[0] = '\0';
    ctrl_overflow_clear();
    st->emergency = false;
    st->emergency_reason[0] = '\0';
#if !defined(CONFIG_SAFETY_RELAY_ENABLE) || CONFIG_SAFETY_RELAY_ENABLE
    // Сброс — единственный путь снять защёлку реле. Процесс уже остановлен,
    // E-STOP отпущен, уровень в норме (проверки выше).
    hal_safety_relay_rearm();
#endif
    events_log(EVENT_INFO, "Safety reset");
    return ESP_OK;
}

// Кнопка E-STOP обрабатывается здесь, а не в ISR: ISR только фиксирует
// фронт, а обесточивание исполнителей и уведомление выполняются в задаче.
static bool s_estop_latched = false;

bool ctrl_safety_estop_latched(void) { return s_estop_latched; }

void ctrl_safety_task(void *arg) {
    (void)arg;
    wd_register("safety", 2000, true);

    while (1) {
        WD_FEED("safety");
        if (hal_mcp23017_faulted()) {
            if (ctrl_safety_ok()) ctrl_safety_trigger("MCP23017_IO");
            hal_mcp23017_retry_off();
        }
        const bool relay_configured =
            hw_has_device(HW_DEV_COOLING_PUMP) ||
            hw_has_device(HW_DEV_WATER_VALVE) ||
            hw_has_device(HW_DEV_STIRRER) ||
            hw_has_device(HW_DEV_VACUUM_PUMP);
        if (relay_configured && hal_relay_faulted() && ctrl_safety_ok())
            ctrl_safety_trigger("GROVE_RELAY_IO");
        if (hw_has_device(HW_DEV_VALVES) && ctrl_valves_faulted() &&
            ctrl_safety_ok())
            ctrl_safety_trigger("PCA9685_IO");
        hal_ext_watchdog_kick();
#if !defined(CONFIG_SAFETY_RELAY_ENABLE) || CONFIG_SAFETY_RELAY_ENABLE
        if (ctrl_safety_ok() && !estop_is_pressed())
            hal_safety_relay_heartbeat();
        else
            hal_safety_relay_force_open();
#endif

        // ---- E-STOP / bench mode: наивысший приоритет ----
        process_state_t *pst = state_get();
        pst->estop_active = estop_is_pressed() || estop_bench_mode();
        pst->actions_blocked = estop_actions_blocked();
        pst->bench_mode = estop_bench_mode();
        if (estop_bench_mode()) {
            snprintf(pst->actions_block_reason, sizeof(pst->actions_block_reason),
                     "SENSOR_ONLY_BENCH");
        } else if (estop_is_pressed()) {
            snprintf(pst->actions_block_reason, sizeof(pst->actions_block_reason),
                     "E-STOP active");
        } else if (pst->actions_blocked) {
            snprintf(pst->actions_block_reason, sizeof(pst->actions_block_reason),
                     "blocked");
        } else {
            pst->actions_block_reason[0] = '\0';
        }

        if (estop_is_pressed()) {
            if (!s_estop_latched) {
                s_estop_latched = true;
                events_log(EVENT_EMERGENCY, "SAFETY: E-STOP (hardware)");
                telegram_notify_alert("АВАРИЯ", "Нажата кнопка E-STOP!");
            }
            ctrl_safety_trigger("E-STOP");
        } else if (s_estop_latched) {
            // Кнопку отпустили — снимаем защёлку, но система не запускается
            // автоматически: требуется ctrl_safety_reset().
            s_estop_latched = false;
            events_log(EVENT_WARNING, "SAFETY: E-STOP released");
            telegram_notify_alert("ИНФО", "Кнопка E-STOP отпущена, нужен сброс аварии");
        }

        if (estop_bench_mode()) {
            ctrl_heater_force_off();
            hal_relay_all_off();
            hal_mcp23017_all_off();
            ctrl_phlegm_pump_force_off();
            hal_lsa_pwm_force_off();
            ctrl_dose_stop();
            ctrl_stepper_stop_all();
            hal_safety_relay_force_open();
            pst->is_running = false;
        }

        // Быстрые чтения из кэша; 1-Wire не блокирует safety-задачу.
        float cube = hw_temp_read_fast(HW_TEMP_CUBE);
        float col  = hw_temp_read_fast(HW_TEMP_COLUMN);
        float pres = hw_has_device(HW_DEV_PRESSURE)
                         ? column_pressure_bar() : 0.0f;
        bool  running = state_get()->is_running;

        static uint32_t s_tp_div = 0;
        if (running && ++s_tp_div >= 10) {
            s_tp_div = 0;
            process_type_t type = state_get()->type;
            bool use_column = (type == PROCESS_RECTIFY);
            bool use_jacket = (type == PROCESS_PVK);
            float t_eta = use_jacket ? hw_temp_read_fast(HW_TEMP_JACKET)
                                     : (use_column ? col : cube);
            float target = (use_column || use_jacket)
                               ? state_get()->target_column_t
                               : state_get()->target_cube_t;
            hw_temp_role_t role = use_jacket ? HW_TEMP_JACKET
                                             : (use_column ? HW_TEMP_COLUMN
                                                           : HW_TEMP_CUBE);
            if (isfinite(t_eta) && isfinite(target) && target > 0.0f) {
                time_predict_update(t_eta, target, hw_temp_slope(role), 1.0f);
            }
        }

        if (cube > SAFE_MAX_CUBE_T)   ctrl_safety_trigger("OVERHEAT_CUBE");
        if (hw_temp_available(HW_TEMP_COLUMN) &&
            col > SAFE_MAX_COLUMN_T)  ctrl_safety_trigger("OVERHEAT_COLUMN");
        if (hw_has_device(HW_DEV_PRESSURE) && pres > SAFE_MAX_PRESSURE)
            ctrl_safety_trigger("OVERPRESSURE");
        // Датчик давления был, но перестал отвечать. NAN нельзя молча
        // считать нулём: при работающем процессе это потеря защитного
        // контура, поэтому останавливаемся (fail-safe).
        if (running && hw_has_device(HW_DEV_PRESSURE) && !isfinite(pres))
            ctrl_safety_trigger("SENSOR_LOST_PRESSURE");
#if PT506_ENABLED
        // Давление рубашки ПВК: отдельный датчик 4-20 мА на ADS1115 #2.
        if (pt506_is_ready() && pt506_pressure_bar() > PT506_JACKET_MAX_BAR)
            ctrl_safety_trigger("OVERPRESSURE_JACKET");
#endif
#if XGZP6897D_ENABLED && XGZP6897D_CHOKE_VALID
        // Захлёб/переполнение по давлению куба (XGZP6897D): отдельный порог.
        if (pressure_xgzp6897d_is_ready() &&
            pressure_xgzp6897d_kpa() >= XGZP6897D_CHOKE_KPA) {
            state_get()->flood_active = true;
            ctrl_overflow_engage("XGZP_CHOKE");
        }
#endif

        // -127 °C/NAN — нет ответа от DS18B20. Роль, настроенная в профиле,
        // обязана давать валидное показание даже если датчик исчез с шины
        // (иначе hw_temp_available() становится false и проверка обходится).
        // Отключённая в профиле колонна не должна давать аварию.
        // В ректификации главный датчик — колонна, поэтому потеря куба не
        // авария: процесс идёт дальше, замирает только расчёт спирта.
        bool cube_lost = temp_role_configured(HW_TEMP_CUBE) &&
                         (!isfinite(cube) || cube <= -50.0f || cube > 125.0f);
        if (running && cube_lost && state_get()->type != PROCESS_RECTIFY) {
            ctrl_safety_trigger("SENSOR_LOST_CUBE");
        }
        if (running && cube_lost && state_get()->type == PROCESS_RECTIFY &&
            !s_cube_lost_logged) {
            s_cube_lost_logged = true;
            events_log(EVENT_WARNING,
                       "CUBE sensor lost in rectify: ABV estimate frozen");
        }
        if (!cube_lost) s_cube_lost_logged = false;
        if (running && temp_role_configured(HW_TEMP_COLUMN) &&
            (!isfinite(col) || col <= -50.0f || col > 125.0f)) {
            ctrl_safety_trigger("SENSOR_LOST_COLUMN");
        }

        // ---- Проток охлаждающей воды ----
        // Проверяем только для процессов с водяным охлаждением и только
        // если датчик сконфигурирован (плата без расходомера не должна
        // уходить в аварию).
        process_type_t ptype = state_get()->type;
        bool water_cooled = (ptype == PROCESS_DISTILL || ptype == PROCESS_RECTIFY ||
                             ptype == PROCESS_DOUBLE || ptype == PROCESS_GABRIEL);

        // ---- TSA (трубка связи с атмосферой): нет потока воды/охлаждения ----
        if (hw_has_device(HW_DEV_TSA) && hw_temp_available(HW_TEMP_TSA)) {
            float tsa = hw_temp_read(HW_TEMP_TSA);
            float tsa_thr = control_config_get_tsa_threshold_c();
            if (running && ctrl_heater_get_percent() > 0.0f &&
                isfinite(tsa) && tsa >= tsa_thr) {
                ESP_LOGW(TAG, "TSA %.1fC >= %.1fC - heating off", tsa, tsa_thr);
                events_log(EVENT_EMERGENCY, "TSA overheat: %.1fC >= %.1fC", tsa, tsa_thr);
                ctrl_safety_trigger("TSA_OVERHEAT");
            }
        }

        // ---- Пролив ----
        if (flags_get_by_key("spill_sensor")) {
            float spill = hal_adc_spill_voltage();
            // NAN = датчик пролива не читается; это не «сухо», но и не
            // ложная авария — валидность видна в /api/health (contours).
            if (isfinite(spill) && spill > 2.5f)
                ctrl_safety_trigger("SPILL_DETECTED");
        }

        // ---- Насос охлаждения: нагрев без насоса недопустим ----
        // Для процессов с водяным охлаждением safety сам включает насос,
        // если режим этого не сделал (например, двойная перегонка).
        if (water_cooled && hw_has_device(HW_DEV_COOLING_PUMP) &&
            state_get()->is_running &&
            ctrl_heater_get_percent() > 0 &&
            !hal_relay_get(RELAY_COOLING_PUMP)) {
            hal_relay_set(RELAY_COOLING_PUMP, true);
            events_log(EVENT_WARNING, "Cooling pump enabled by safety");
        }

        // ---- Датчик уровня ----
        bool level_enabled = hw_has_device(HW_DEV_LEVEL);
        // XKC/поплавок нужны и для overflow, даже если роль LEVEL не включена
        // в профиле; опрос дешёвый и не блокирует.
        level_sensor_poll();
    {
        float lvl = level_get_percent();
        state_get()->level_pct = isfinite(lvl) ? lvl : 0.0f;
        state_get()->level_valid = level_is_available() && isfinite(lvl);
    }
        if (level_is_flood()) {
            state_get()->flood_active = true;
            ctrl_overflow_engage("DIOPTER_FLOOD");
        }
        ctrl_phlegm_pump_poll();
        ctrl_boost_poll();
        ctrl_cool_guard_poll((float)SAFETY_PERIOD_MS / 1000.0f);
        ctrl_finish_poll();
        if (level_enabled && level_is_required_fault()) {
            bool was_heating = ctrl_heater_get_percent() > 0.0f;
            ctrl_heater_force_off();
            if ((running || was_heating) && !s_level_fault_latched) {
                s_level_fault_latched = true;
                ctrl_safety_trigger("LEVEL_SENSOR_FAIL");
            }
            if (s_level_low_last != true) {
                s_level_low_last = true;
                events_log(EVENT_EMERGENCY,
                           "Required level sensor unavailable: heating blocked");
            }
        } else if (level_enabled && level_is_too_low()) {
            bool was_heating = ctrl_heater_get_percent() > 0.0f;
            ctrl_heater_force_off();       /* сухой ход: снимаем нагрев */
            // Защёлкиваем аварию, если процесс уже идёт или была запрошена
            // мощность. При пустом кубе в покое нагрев просто блокируется.
            if ((running || was_heating) && !s_dry_run_latched) {
                s_dry_run_latched = true;
                ctrl_safety_trigger("DRY_RUN_LOW_LEVEL");
            }
            if (s_level_low_last != true) {
                s_level_low_last = true;
                events_log(EVENT_WARNING, "LEVEL low: heating blocked");
                telegram_notify_alert("ВНИМАНИЕ", "Уровень жидкости низкий — нагрев заблокирован");
            }
        } else {
            s_level_low_last = false;
            s_level_fault_latched = false;
        }
        if (level_is_available() && level_is_overflow()) {
            // Переполнение приёмной ёмкости не останавливает процесс:
            // закрываем клапаны, уведомляем и ограничиваем нагрев
            // (−10 % в колонных режимах, стоп в прямом перегоне).
            ctrl_overflow_engage("LEVEL_OVERFLOW");
        }

        // ---- Завершение процесса ----
        bool now_running = state_get()->is_running;
        if (s_was_running && !now_running && !s_run_done_notified) {
            s_run_done_notified = true;
            telegram_notify_alert("ГОТОВО", "Процесс завершён");
        }
        if (!s_was_running && now_running) s_run_done_notified = false;
        s_was_running = now_running;

        // Остаток спирта: раз в 500 мс по T куба и абсолютному давлению.
        static int64_t s_last_abv_us = 0;
        int64_t now_abv = esp_timer_get_time();
        if (s_last_abv_us == 0 || (now_abv - s_last_abv_us) >= 500000LL) {
            s_last_abv_us = now_abv;
            float p_hpa = baro_get_pressure_hpa();
            // Прогнать конвейер независимо от того, вызывали ли его режимы.
            if (hw_temp_available(HW_TEMP_CUBE))
                (void)hw_temp_read_compensated(HW_TEMP_CUBE, p_hpa);
            if (hw_temp_available(HW_TEMP_COLUMN))
                (void)hw_temp_read_compensated(HW_TEMP_COLUMN, p_hpa);
            abv_update(cube, p_hpa);
            state_get()->abv_estimate_valid = abv_get_estimate_valid();
        }

        // The heartbeat above is intentionally earlier; publish readiness only
        // after this iteration has checked E-STOP, sensors and output interlocks.
        s_monitor_ready = true;
        vTaskDelay(pdMS_TO_TICKS(SAFETY_PERIOD_MS));
    }
}
