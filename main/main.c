#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"

#include "config.h"
#include "can_hmi.h"
#include "core/core_pinning.h"
#include "core/control_config.h"
#include "core/config_backup.h"
#include "core/estop.h"
#include "core/event_log.h"
#include "core/health.h"
#include "core/hw_profile.h"
#include "core/nvs_migration.h"
#include "core/state.h"
#include "core/session_manager.h"
#include "control/param_registry.h"
#include "control/profile_store.h"
#include "core/events.h"
#include "core/roles.h"
#include "core/flags.h"
#include "core/storage.h"
#include "core/watchdog.h"
#include "core/menu_tree.h"
#include "core/menu_validator.h"
#include "core/help_db.h"
#include "core/learning.h"
#include "core/recipes_db.h"
#include "core/sd_content.h"
#include "core/flash_fs.h"
#include "core/i18n.h"
#include "core/profiles.h"
#include "core/sd_resilience.h"
#include "core/session_recovery.h"
#include "core/event_bus.h"

#include <stdio.h>
#include <string.h>

#include "net/mdns_service.h"
#include "net/time_sync.h"
#include "net/wifi_prov.h"
#include "net/wifi_reserve.h"

#include "hal/hal_i2c.h"
#include "hal/hal_touch.h"
#include "hal/hal_1wire.h"
#include "hal/hal_adc.h"
#include "hal/sensor_trim.h"
#include "hal/ntc.h"
#include "hal/hal_dac.h"
#include "hal/hal_relay.h"
#include "hal/hal_status_io.h"
#include "hal/hal_mcp23017.h"
#include "hal/hal_lsa_pwm.h"
#include "hal/hal_actuator_readback.h"
#include "hal/hal_safety_relay.h"
#include "hal/hal_ext_watchdog.h"
#include "hal/hal_display.h"
#include "hal/hal_hx711.h"
#include "hal/hal_usb.h"
#include "hal/baro.h"
#include "hal/pressure_sensor.h"
#include "hal/pressure_xgzp6897d.h"
#include "hal/pressure_pt506.h"
#include "hal/zmpt_rms.h"

#include "control/ctrl_safety.h"
#include "control/ctrl_phlegm_pump.h"
#include "control/fraction_periodic.h"
#include "control/alcohol_balance.h"
#include "control/ctrl_heater.h"
#include "control/ctrl_boost.h"
#include "control/ctrl_cool_guard.h"
#include "control/ctrl_finish.h"
#include "control/ctrl_dose.h"
#include "control/ctrl_stepper.h"
#include "control/ctrl_valves.h"
#include "control/ctrl_valve_control.h"
#include "control/valve_calibration.h"
#include "control/ctrl_scale.h"
#include "control/ctrl_autolearn.h"
#include "control/ctrl_time_predict.h"
#include "control/predictive_heat.h"
#include "control/ctrl_sensor_calib.h"
#include "control/pid_autotune.h"
#include "control/reflux.h"

#include "modes/mode_base.h"
#include "modes/beer_recipe.h"

#include "ai/anomaly.h"

#include "ui/ui_headless.h"

#include "db/db_manager.h"
#include "db/db_logger.h"
#include "verify/verify_config.h"
#include "verify/verify_db.h"
#include "verify/shadow.h"
#include "web/web_server.h"
#include "web/mqtt_app.h"
#include "web/telegram_bot.h"
#include "web/brewfather.h"
#include "web/calendar.h"
#include "web/remote.h"
#include "web/telegram_notify.h"
#include "web/web_push.h"
#include "web/ws_telemetry.h"
#include "web/tg_backup.h"
#include "level/level_sensor.h"
#include "script/lua_engine.h"
#include "ota/ota_manager.h"
#include "ota/fota.h"

static const char *TAG = "MAIN";

static EventGroupHandle_t startup_gate;

static void start_when_ready(void *arg) {
    TaskFunction_t fn = *(TaskFunction_t *)arg;
    EventBits_t state = xEventGroupWaitBits(startup_gate, BIT0 | BIT1,
                                           pdFALSE, pdFALSE, portMAX_DELAY);
    if (state & BIT0) fn(NULL);
    vTaskDelete(NULL);
}

// Не запускаем управление по частям: все задачи должны получить стек.
#define SPAWN(fn, name, stack, prio, core) do { \
    static TaskFunction_t entry = (fn); \
    if (xTaskCreatePinnedToCore(start_when_ready, name, stack, &entry, \
                                prio, NULL, core) != pdPASS) { \
        ESP_LOGE(TAG, "Не создана задача %s, запуск заблокирован", name); \
        ctrl_safety_startup_failed(); \
        xEventGroupSetBits(startup_gate, BIT1); \
        return; \
    } \
} while (0)

// Стек в PSRAM для фоновых сетевых/вычислительных задач, которым не нужна
// внутренняя RAM. При отказе PSRAM — обычный откат во внутреннюю RAM.
#define SPAWN_PSRAM(fn, name, stack, prio, core) do { \
    static TaskFunction_t entry = (fn); \
    BaseType_t rc = xTaskCreatePinnedToCoreWithCaps( \
        start_when_ready, name, stack, &entry, prio, NULL, core, \
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); \
    if (rc != pdPASS) \
        rc = xTaskCreatePinnedToCore(start_when_ready, name, stack, &entry, \
                                     prio, NULL, core); \
    if (rc != pdPASS) { \
        ESP_LOGE(TAG, "Не создана задача %s, запуск заблокирован", name); \
        ctrl_safety_startup_failed(); \
        xEventGroupSetBits(startup_gate, BIT1); \
        return; \
    } \
} while (0)

static void log_internal_ram(const char *phase) {
    const uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    ESP_LOGI(TAG, "%s: RAM свободно=%u минимум=%u блок=%u байт", phase,
             (unsigned)heap_caps_get_free_size(caps),
             (unsigned)heap_caps_get_minimum_free_size(caps),
             (unsigned)heap_caps_get_largest_free_block(caps));
}

/* Require the five safety/control tasks to register and feed watchdog before
 * reporting the controller as started or running post-start self-tests. */
#define STARTUP_READY_TIMEOUT_MS 10000U
#define STARTUP_READY_POLL_MS      100U

static bool wait_for_critical_tasks(void) {
    const int64_t deadline_us = esp_timer_get_time() +
        (int64_t)STARTUP_READY_TIMEOUT_MS * 1000;

    do {
        if (wd_healthy()) return true;
        vTaskDelay(pdMS_TO_TICKS(STARTUP_READY_POLL_MS));
    } while (esp_timer_get_time() < deadline_us);

    return wd_healthy();
}

static void events_log_sink(const bus_event_t *e) {
    if (!e) return;
    events_log(EVENT_INFO, "%s: %s", e->type ? e->type : "EVENT",
               e->msg ? e->msg : "");
}

static void verify_trace_sink(const bus_event_t *e) {
    if (!e) return;
    // event_bus_publish() может вызываться из safety/control. Здесь только
    // неблокирующая передача копии события в очередь фонового писателя.
    (void)shadow_log_event(e->type, (uint8_t)e->prio, e->ts_us);
}
int64_t g_current_process_id = 0;

void vApplicationIdleHook(void) {
    ui_cpu_idle_hook();
}

// Порядок инициализации (V0.9):
//   nvs_flash_init → nvs_migration_run → control_config_init → ota_manager_init
//   → event_log/health → estop_init → level_sensor_init → lua_engine_init
//   → telegram_notify_init → ... → web_start() (регистрация HTTP/WS)
// ota_manager_init() вызывается до создания задач: если образ новый, он
// помечает раздел PENDING_VERIFY и запускает окно health-check. Само
// подтверждение делает ota_manager_task (не по таймауту, а по здоровью).
static void expansion_sensors_task(void *arg) {
    (void)arg;
    wd_register("exp_sens", 5000, true);
    uint32_t last_xgzp = 0;
    uint32_t last_ntc = 0;
    while (1) {
        WD_FEED("exp_sens");
        // PT-506 и ZMPT делят ADS1115 #2 и опрашиваются по очереди:
        // одна фаза ZMPT (≈200 мс) + PT-506 кэшируется для safety/CAN.
        pt506_poll();
        if (ZMPT_ENABLED) zmpt_rms_poll();
        uint32_t now = (uint32_t)(esp_timer_get_time() / 1000);
        if (now - last_ntc >= 100) {
            hw_temp_poll_ntc();
            last_ntc = now;
        }
        if (XGZP6897D_ENABLED && (now - last_xgzp >= XGZP6897D_POLL_MS)) {
            pressure_xgzp6897d_poll();
            last_xgzp = now;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

static void wifi_reserve_rx(const uint8_t *payload, size_t len)
{
    if (len >= 4 && memcmp(payload, "RCP1", 4) == 0) {
        can_hmi_handle_wifi_recipe(payload, len);
        return;
    }
    if (len >= 4 && len <= 8 && memcmp(payload, "PING", 4) == 0) {
        uint8_t reply[8] = { 'P', 'O', 'N', 'G', 0, 0, 0, 0 };
        if (len > 4) memcpy(&reply[4], &payload[4], len - 4);
        (void)wifi_reserve_send(reply, len);
        return;
    }
    if (len > 8 && memcmp(payload, "OTA1", 4) == 0) {
        can_hmi_handle_wifi_ota(payload, len);
        return;
    }
    can_hmi_handle_wifi_frame(payload, len);
}

void app_main(void) {
    ESP_LOGI(TAG, "=========== %s ===========", FW_NAME);
    ESP_LOGI(TAG, "Build: %s %s", __DATE__, __TIME__);

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    // 0. События/журнал и базовая конфигурация.
    events_init();
    event_bus_reset();
    event_bus_register(events_log_sink, EV_INFO);
    i18n_init();
    if (nvs_migration_run() != ESP_OK) {
        ESP_LOGW(TAG, "NVS migration skipped — settings may be at old schema");
    }
    event_log_add(EVENT_INFO, "Boot v" FW_VERSION);

    esp_err_t cfg = control_config_init();
    if (cfg != ESP_OK) {
        ESP_LOGE(TAG, "control_config_init failed: %s — работа без NVS", esp_err_to_name(cfg));
    }

    // 1. OTA: зафиксировать, что мы загрузились с рабочего раздела, и
    //    запустить окно проверки, если образ новый (PENDING_VERIFY).
    ota_manager_init();

    roles_init();
    flags_init();
    hal_status_io_init();
    state_init();
    session_init();
    param_registry_init();
    wd_init();

    // 2. Аппаратная аварийная кнопка — раньше любых исполнителей.
    if (estop_init() != ESP_OK) {
        ESP_LOGE(TAG, "E-STOP init failed: heating will stay blocked");
    }

    // 3. Датчик уровня: защита от сухого хода и переполнения.
    if (level_sensor_init() != ESP_OK) {
        ESP_LOGE(TAG, "required level sensor unavailable: heating blocked");
    }

    // 4. Скриптовый движок (ядро 0). Если упал — система работает без Lua.
    if (lua_engine_init() != ESP_OK) {
        ESP_LOGW(TAG, "lua_engine_init failed, scripts disabled");
    }

    // 5. Очередь асинхронных уведомлений Telegram (ядро 0).
    if (telegram_notify_init() != ESP_OK) {
        ESP_LOGW(TAG, "telegram notify queue unavailable");
    }
    if (web_push_init() != ESP_OK) {
        ESP_LOGW(TAG, "web push init failed");
    }

    // Аппаратные ошибки не должны валить всю прошивку: без датчика или
    // дисплея устройство остаётся доступным по Wi-Fi и сообщает об ошибке.
    esp_err_t hw = hal_i2c_init();
    if (hw != ESP_OK) {
        ESP_LOGE(TAG, "I2C init failed: %s", esp_err_to_name(hw));
        events_log(EVENT_ERROR, "I2C init failed: %s", esp_err_to_name(hw));
    }
    sensor_trim_init();
    hal_adc_init();
    ntc_init();
    hw = hal_1wire_init();
    if (hw != ESP_OK) {
        ESP_LOGE(TAG, "1-Wire init failed: %s", esp_err_to_name(hw));
        events_log(EVENT_ERROR, "1-Wire init failed: %s", esp_err_to_name(hw));
    }

    if (hal_mcp23017_init() != ESP_OK) {
        ESP_LOGW(TAG, "MCP23017 unavailable (expansion module)");
    }
    if (hal_lsa_pwm_init() != ESP_OK) {
        ESP_LOGW(TAG, "LSA PWM init failed");
    }

    // Барометр/давление/проток и часы: каждый модуль деградирует
    // независимо, отсутствие датчика не блокирует запуск.
    if (baro_init() != ESP_OK) {
        ESP_LOGW(TAG, "barometer unavailable");
    }
    pressure_sensor_init();
    pressure_xgzp6897d_init();
    zmpt_rms_init();
    time_sync_init();

    ctrl_heater_init();
    hal_relay_init();
    if (hal_display_init() != ESP_OK) {
        ESP_LOGE(TAG, "дисплей не запущен: контроллер работает без экрана");
    }
    hal_touch_init();
    storage_init();
    flash_fs_init();
    profiles_init();
    profile_store_init();
    /* CDC включается при старте, чтобы конфигуратор на ПК находил плату
     * по COM-порту без ручного выбора режима в меню. */
    hal_usb_init(USB_MODE_CDC);
    learning_init();
    help_init();
    recipes_init();

    valve_control_init();
    valve_calib_init();
    if (ctrl_dose_init() != ESP_OK) {
        ESP_LOGE(TAG, "doser init failed: queue unavailable");
        events_log(EVENT_ERROR, "Doser init failed: unavailable state");
    }
    ctrl_stepper_init();
    /* scale_init должен идти до hw_profile_init: профиль определяет
     * наличие весов через scale_is_ready(). */
    scale_init(PIN_HX711_DOUT, PIN_HX711_SCK);
    hw_profile_init();
    sensor_calib_init();
#if !defined(CONFIG_ACTUATOR_READBACK_ENABLE) || CONFIG_ACTUATOR_READBACK_ENABLE
    hal_actuator_readback_init_defaults();
#endif
#if !defined(CONFIG_SAFETY_RELAY_ENABLE) || CONFIG_SAFETY_RELAY_ENABLE
    hal_safety_relay_init(SAFETY_RELAY_GPIO, SAFETY_RELAY_TIMEOUT_MS);
    hal_ext_watchdog_init(EXT_WDT_DONE_GPIO);
#endif

    ctrl_safety_init();
    ctrl_phlegm_pump_init();
    ctrl_boost_init();
    ctrl_cool_guard_init();
    ctrl_finish_init();
    fsel_init();
    verify_config_init();
    alcohol_init_t abv_cfg;
    abv_config_load(&abv_cfg);
    abv_init(&abv_cfg);
    pid_autotune_init();
    autolearn_init();
    predictive_heat_init();
    time_predict_init();
    session_recovery_init();
    reflux_init(REFLUX_RATIO_DEFAULT);

    db_init();
    verify_db_init();
    shadow_init();
    event_bus_register(verify_trace_sink, EV_MINOR);

    anomaly_init();

    fota_init();
    beer_recipe_init();

    brewfather_init();
    calendar_init();
    telegram_init();
    mqtt_init();
    remote_init();

    // Сеть: provisioning (SoftAP + captive portal), SNTP-задача и mDNS
    // запускаются после инициализации netif.
    if (wifi_prov_init() != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi/provisioning init failed");
    }
    tg_backup_init();

    // Приемник событий Telegram подписывается на журнал — стартует после
    // того, как журнал и учётные данные уже готовы.
    health_init();

    menu_validate_all();
    can_hmi_init();
    wifi_reserve_set_rx_callback(wifi_reserve_rx);
    if (wifi_reserve_server_start() != ESP_OK) {
        ESP_LOGW(TAG, "Wi-Fi reserve server not started");
    }

    startup_gate = xEventGroupCreate();
    if (!startup_gate) {
        ctrl_safety_startup_failed();
        return;
    }
    log_internal_ram("До запуска задач");
    ESP_LOGI(TAG, "Starting CORE 0 tasks (network/AI)...");
    // HTTP-обработчики /api/* и /api/diag/* регистрируются здесь же.
    SPAWN(web_start,          "web",       STACK_WEB,         PRIO_HTTP,         CORE_NETWORK_AI);
    SPAWN(wifi_prov_task,     "wifi",      4096,              PRIO_WIFI,         CORE_NETWORK_AI);
    SPAWN(time_sync_task,     "time",      3072,              2,                 CORE_NETWORK_AI);
    SPAWN(baro_task,          "baro",      3072,              2,                 CORE_NETWORK_AI);
    SPAWN(expansion_sensors_task, "exp_sens", 4096,          2,                 CORE_NETWORK_AI);
    SPAWN_PSRAM(pid_autotune_task, "autotune", 3072,         2,                 CORE_NETWORK_AI);
    SPAWN_PSRAM(anomaly_task, "anomaly",  STACK_ANOMALY,    PRIO_ANOMALY,      CORE_NETWORK_AI);
    SPAWN_PSRAM(autolearn_task, "autolearn", STACK_AUTOLEARN, PRIO_AUTOLEARN,  CORE_NETWORK_AI);
    SPAWN(db_logger_task,     "dblog",     4096,              PRIO_EVENTS,       CORE_NETWORK_AI);
    SPAWN(events_task,        "events",    STACK_EVENTS,      PRIO_EVENTS,       CORE_NETWORK_AI);
    SPAWN(hal_usb_task,       "usb",       3072,              2,                 CORE_NETWORK_AI);
    SPAWN(wd_task,            "wd",        4096,              2,                 CORE_NETWORK_AI);
    SPAWN(ctrl_dose_task,     "doser",     4096,              PRIO_DOSER,        CORE_NETWORK_AI);
    SPAWN(ctrl_stepper_task,  "stepper",   STACK_STEPPER,     PRIO_STEPPER,      CORE_NETWORK_AI);
    SPAWN_PSRAM(remote_task, "remote",   6144,               3,                 CORE_NETWORK_AI);
    SPAWN(ota_manager_task,   "ota_mgr",   4096,              3,                 CORE_NETWORK_AI);

    if (flags_get_by_key("mqtt"))
        SPAWN_PSRAM(mqtt_task, "mqtt",    4096,               PRIO_HTTP,         CORE_NETWORK_AI);
    SPAWN_PSRAM(telegram_task, "telegram", 4096,              PRIO_HTTP,         CORE_NETWORK_AI);
    SPAWN_PSRAM(telegram_bot_task, "tg_bot", 8192,            3,                 CORE_NETWORK_AI);

    log_internal_ram("После задач ядра 0");
    ESP_LOGI(TAG, "Starting CORE 1 tasks (realtime/UI)...");
    // safety и estop — максимальный приоритет на ядре 1.
    SPAWN(estop_task,         "estop",     STACK_ESTOP,       PRIO_ESTOP,        CORE_REALTIME_UI);
    SPAWN(ctrl_safety_task,   "safety",    STACK_SAFETY,      PRIO_SAFETY,       CORE_REALTIME_UI);
    SPAWN(fsel_task,          "fsel",      4096,              5,                 CORE_REALTIME_UI);
    SPAWN(mode_task,          "mode",      STACK_MODE,        PRIO_MODE,         CORE_REALTIME_UI);
    SPAWN_PSRAM(ws_telemetry_task, "ws_tel", 4096,           PRIO_TELEMETRY,    CORE_REALTIME_UI);
    SPAWN(scale_task,         "scale",     STACK_SCALE,       PRIO_SCALE,        CORE_REALTIME_UI);
    SPAWN(ctrl_heater_task,   "heater",    3072,              PRIO_SCALE,        CORE_REALTIME_UI);
    SPAWN(valve_calib_task,   "vcalib",    STACK_VALVE_CALIB, PRIO_VALVE_CALIB,  CORE_REALTIME_UI);
    SPAWN(ctrl_valves_task,   "valves",    3072,              3,                 CORE_REALTIME_UI);
    SPAWN(reflux_task,        "reflux",    3072,              3,                 CORE_REALTIME_UI);
    SPAWN(hal_status_io_task, "status_io", 3072,              2,                 CORE_REALTIME_UI);
    SPAWN(session_recovery_task, "session", 3072,             2,                 CORE_REALTIME_UI);

    log_internal_ram("После задач ядра 1");
    xEventGroupSetBits(startup_gate, BIT0);

    if (!wait_for_critical_tasks()) {
        // Fail-safe outputs first; diagnostics must never delay the shutdown.
        ctrl_safety_startup_failed();
        events_log(EVENT_EMERGENCY,
                   "Startup readiness timeout: safety/estop/mode/scale/exp_sens");
        ESP_LOGE(TAG, "Критические задачи не подтвердили готовность через watchdog");
        return;
    }

    ESP_LOGI(TAG, "Критические задачи подтвердили готовность");
    ESP_LOGI(TAG, "=========== System started (dual-core) ===========");
    ESP_LOGI(TAG, "  CORE 0: web, anomaly, autolearn, dblog, events, usb, ota, wd, doser, remote, mqtt, telegram, lua");
    ESP_LOGI(TAG, "  CORE 1: estop, safety, fsel, mode, ws_tel, scale, heater, vcalib, valves, reflux, status_io, session, sensors");

    vTaskDelay(pdMS_TO_TICKS(5000));
    extern void selftest_run_all(void);
    selftest_run_all();

    // Возврат освобождает стек app_main после самопроверки.
}
