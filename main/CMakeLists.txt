# PWA-оболочка. Файлы лежат в ../littlefs, потому что эта папка уже
# собирается образом раздела `assets` (littlefs, 1 МБ). Чтобы не дублировать
# хранение, используем двойной подход:
#   1) EMBED_FILES — актуальная сборка, встроенная как /lfs в бинарнике
#      прошивки (источник правды для HTTP-обработчиков);
#   2) autopilot_littlefs_image — образ build/assets.bin: позволяет
#      обновлять PWA-файлы по отдельности прошивки раздела.
set(WEB_DIR "${CMAKE_CURRENT_LIST_DIR}/../littlefs")

idf_component_register(
    SRCS
        "main.c" "selftest.c" "can_hmi.c"
        "core/control_config.c" "core/estop.c" "core/skill_auth.c"
        "core/flash_fs.c" "core/nvs_migration.c" "core/config_backup.c"
        "core/health.c" "core/event_log.c" "core/alerts.c" "core/run_report.c"
        "core/i18n.c" "core/profiles.c" "core/sd_resilience.c"
        "core/session_recovery.c"
        "level/level_sensor.c"
        "core/state.c" "core/events.c" "core/roles.c" "core/flags.c"
        "core/eq_lock.c" "core/trust_dashboard.c" "core/boil_table.c"
        "core/boil_table_lookup.c" "core/antoine.c" "core/vle_ew.c"
        "core/stab_detect.c" "core/hampel.c" "core/pump_cal.c"
        "core/event_bus.c"
        "core/loop_verify.c" "core/loop_verify_glue.c"
        "core/stepper_proto.c" "core/hw_profile.c" "core/hw_profile_rules.c"
        "core/session_manager.c"
        "core/storage.c" "core/watchdog.c" "core/valve_config.c"
        "core/process_control.c"
        "core/menu_engine.c" "core/menu_tree.c"
        "core/menu_callbacks.c" "core/menu_validator.c"
        "core/help_db.c" "core/learning.c" "core/recipes_db.c"
        "core/sd_content.c"
        "net/wifi_prov.c" "net/time_sync.c" "net/mdns_service.c" "net/wifi_reserve.c"
        "net/captive_dns.c" "net/captive_dns_logic.c"
        "hal/hal_i2c.c" "hal/i2c_stepper.c" "hal/hal_1wire.c" "hal/temp_filter.c" "hal/sensor_pipeline.c"
        "hal/sensor_trust.c" "hal/zone_consensus.c"
        "hal/hal_actuator_readback.c" "hal/hal_safety_relay.c" "hal/hal_ext_watchdog.c"
        "hal/hal_adc.c" "hal/hal_dac.c" "hal/ntc.c" "hal/sensor_trim.c"
        "hal/hal_relay.c" "hal/hal_headless.c"
        "hal/hal_status_io.c"
        "hal/hal_mcp23017.c" "hal/hal_lsa_pwm.c"
        "hal/hal_sd.c" "hal/hal_hx711.c" "hal/hal_usb.c"
        "hal/baro.c" "hal/pressure_sensor.c"
        "hal/pressure_xgzp6897d.c" "hal/pressure_pt506.c" "hal/zmpt_rms.c"
        "control/ctrl_safety.c" "control/ctrl_overflow.c" "control/ctrl_phlegm_pump.c" "control/ctrl_boost.c" "control/ctrl_cool_guard.c" "control/ctrl_finish.c" "control/boost_logic.c" "control/column_rise.c" "control/ctrl_pid.c" "control/autopid_glue.cpp"
        "control/ctrl_heater.c" "control/ctrl_dose.c" "control/ctrl_stepper.c" "control/pump_doser.c"
        "control/ctrl_valves.c" "control/ctrl_valve_control.c"
        "control/ctrl_forecast.c" "control/valve_calibration.c"
        "control/ctrl_scale.c" "control/ctrl_autolearn.c" "control/volume_feedback.c" "control/flood_detector.c" "control/energy_anomaly.c" "control/predictive_heat.c" "control/sensor_fusion.c" "control/mass_balance.c" "control/quality_metrics.c"
        "control/ctrl_time_predict.c"
        "control/ctrl_sensor_calib.c"
        "control/fraction_logic.c" "control/fraction_periodic.c" "control/alcohol_balance.c"
        "control/param_registry.c"
        "control/profile_logic.c" "control/ota_chunk_logic.c" "control/profile_store.c"
        "control/pid_store.c" "control/mode_settings_store.c"
        "net/wifi_cfg_store.c" "ota/ota_hmi.c"
        "control/select_algorithm.c"
        "control/regulator_driver.c"
        "control/safety_gate.c"
        "control/adaptive_pid.c"
        "verify/verify_config.c"
        "verify/verify_db.c"
        "verify/shadow.c"
        "verify/pid_metrics.c"
        "verify/verify_fuzz.c"
        "control/reflux.c"
        "control/pid_autotune.c"
        "modes/mode_base.c" "modes/mode_registry.c"
        "modes/mode_distill.c" "modes/mode_rectify.c" "modes/mode_beer.c"
        "modes/mode_pvk.c" "modes/mode_nbk.c" "modes/mode_vacuum.c"
        "modes/mode_double.c" "modes/mode_ferment.c"
        "modes/beer_recipe.c" "modes/beer_callbacks.c"
        "modes/beer_presets.c" "modes/distill_presets.c"
        "modes/rectify_presets.c" "modes/pvk_presets.c" "modes/nbk_presets.c"
        "script/lua_engine.c"
        "script/capability.c"
        "ai/anomaly.c"
        "ui/ui_headless.c"
        "db/db_manager.c" "db/db_logger.c" "db/db_psram_alloc.c"
        "db/db_migrations.c" "db/db_export.c" "db/db_import.c" "db/db_queries.c"
        "web/web_server.c" "web/web_api.c" "web/hmi_data_caps.c" "web/web_alice.c" "web/api_auth.c"
        "web/actuator_test.c" "web/rate_limit.c" "web/route_policy.c" "web/tg_backup.c"
        "web/brewfather.c" "web/calendar.c"
        "web/mqtt_client.c" "web/telegram_bot.c" "web/telegram_commands.c"
        "web/telegram_notify.c" "web/web_push.c" "web/ws_telemetry.c"
        "web/remote.c" "web/remote_blynk.c" "web/remote_mqtt.c"
        "web/ws_handler.c"
        "web/https_server.c"
        "ota/fota.c" "ota/ota_manager.c" "ota/ota_sd.c" "ota/ota_url.c"
        "ota/ota_qr.c" "ota/ota_verify.c" "ota/secure_ota.c" "ota/ota_guard.c"
        "ota/ota_signature.c"
        "third_party/qrcodegen.c"
    INCLUDE_DIRS "." "third_party"
    # Тестовый компонент main_test (Unity) живёт в test/ и включается
    # отдельным проектом test_app (см. test/README.md).
    # PWA-оболочка: индекс, стили, скрипты, manifest, service worker,
    # офлайн-страница и иконки. Символы _binary_*_start/end не меняются,
    # потому что IDF берёт только basename файла.
    EMBED_FILES
        "${WEB_DIR}/index.html" "${WEB_DIR}/js/app.js" "${WEB_DIR}/js/ux.js" "${WEB_DIR}/js/ux-v3.js"
        "${WEB_DIR}/js/qr.js" "${WEB_DIR}/js/menu.js"
        "${WEB_DIR}/js/gestures.js" "${WEB_DIR}/js/tab-swipe.js"
        "${WEB_DIR}/js/swipe-delete.js" "${WEB_DIR}/js/pull-refresh.js"
        "${WEB_DIR}/js/session-widget.js" "${WEB_DIR}/js/storage-status.js"
        "${WEB_DIR}/js/device-settings.js" "${WEB_DIR}/js/hmi-service.js"
        "${WEB_DIR}/widget.html" "${WEB_DIR}/js/widget.js"
        "${WEB_DIR}/css/tokens.css" "${WEB_DIR}/css/tokens.generated.css"
        "${WEB_DIR}/css/components.css" "${WEB_DIR}/css/widget.css"
        "${WEB_DIR}/vendor/uPlot.iife.min.js" "${WEB_DIR}/vendor/uPlot.min.css"
        "${WEB_DIR}/manifest.json" "${WEB_DIR}/sw.js" "${WEB_DIR}/offline.html"
        "${WEB_DIR}/icons/icon-192.png" "${WEB_DIR}/icons/icon-512.png"
        "${WEB_DIR}/icons/icon-maskable-512.png"
        "${WEB_DIR}/icons/apple-touch-icon.png"
    REQUIRES
        nvs_flash esp_wifi esp_http_server esp_https_server esp_timer
        can_hmi wifi_hmi
        esp_netif json driver fatfs sdmmc spi_flash
        app_update mqtt esp_http_client spiffs vfs esp_event esp_https_ota
        mbedtls lwip wifi_provisioning
        esp_sqlite3 espressif__esp_tinyusb
        espressif__onewire_bus espressif__ds18b20
        espressif__lua hayschan__autopid_for_esp_idf joltwallet__littlefs
)

target_compile_options(${COMPONENT_LIB} PRIVATE
    "$<$<COMPILE_LANGUAGE:C>:-Werror=incompatible-pointer-types;-Werror=int-conversion>")

# Образ littlefs для раздела `assets` (1 МБ, см. partitions.csv).
# Содержимое — PWA-оболочка из ../littlefs: index/app/style, manifest.json,
# sw.js, offline.html, icons/. Образ собирается при каждом `idf.py build`
# в build/assets.bin и прошивается вместе с приложением.
#
# ВНИМАНИЕ: `idf.py flash` перезаписывает раздел assets целиком. Если на
# устройстве уже лежат пользовательские скрипты/профили в /lfs, сделайте
# резервную копию (POST /api/config/export) до прошивки.
#
# FLASH_IN_PROJECT — включать образ в `idf.py flash`. Если нужен только
# бинарник без авто-прошивки раздела, уберите этот флаг.

# littlefs_create_partition_image() из joltwallet__littlefs создаёт venv и
# ставит littlefs-python==0.11.0 из sdist. На Python 3.14 sdist собирается
# только MSVC, которого на машине сборки может не быть. Поэтому заранее
# готовим venv с 0.19.0: для неё публикуется готовый wheel cp314-win_amd64,
# а CLI (create/extract/list) совместим с 0.11.0.
set(LITTLEFS_PY_VENV "${CMAKE_BINARY_DIR}/littlefs_py_venv")
if(CMAKE_HOST_WIN32)
    set(LITTLEFS_PY "${LITTLEFS_PY_VENV}/Scripts/littlefs-python.exe")
    set(LITTLEFS_PYTHON "${LITTLEFS_PY_VENV}/Scripts/python.exe")
else()
    set(LITTLEFS_PY "${LITTLEFS_PY_VENV}/bin/littlefs-python")
    set(LITTLEFS_PYTHON "${LITTLEFS_PY_VENV}/bin/python")
endif()
if(NOT EXISTS "${LITTLEFS_PY}")
    message(STATUS "Preparing littlefs-python venv (prebuilt wheel)")
    execute_process(COMMAND ${PYTHON} -m venv "${LITTLEFS_PY_VENV}"
                    RESULT_VARIABLE _lfs_venv_rc)
    if(_lfs_venv_rc EQUAL 0)
        # Сначала локальный wheel из репозитория: сборка не должна зависеть от
        # доступности PyPI (без сети pip ждёт таймауты на каждой попытке).
        set(_lfs_wheels "${CMAKE_CURRENT_LIST_DIR}/../tools/wheels")
        set(_lfs_pip_rc 1)
        if(EXISTS "${_lfs_wheels}")
            execute_process(
                COMMAND "${LITTLEFS_PYTHON}" -m pip install
                        --disable-pip-version-check --no-input
                        --no-index --find-links "${_lfs_wheels}" --no-deps
                        --only-binary=:all: "littlefs-python==0.19.0"
                RESULT_VARIABLE _lfs_pip_rc)
        endif()
        if(NOT _lfs_pip_rc EQUAL 0)
            # Платформа или версия Python не совпала с локальным wheel —
            # пробуем индекс, но с короткими таймаутами.
            execute_process(
                COMMAND "${LITTLEFS_PYTHON}" -m pip install
                        --disable-pip-version-check --no-input
                        --only-binary=:all: --retries 2 --timeout 15
                        "littlefs-python==0.19.0"
                RESULT_VARIABLE _lfs_pip_rc)
        endif()
        if(NOT _lfs_pip_rc EQUAL 0)
            message(WARNING "littlefs-python install failed; image build may fail")
        endif()
    else()
        message(WARNING "cannot create littlefs venv; image build may fail")
    endif()
endif()

# Своя цель вместо компонентной: компонентная привязывает OUTPUT к каталогу
# venv. Если pip внутри неё падает (нет MSVC), ninja не пишет запись в
# .ninja_log и запускает команду заново на каждой сборке. Здесь образ
# собирается напрямую уже готовым littlefs-python, а интеграция с
# `idf.py flash` повторяет логику компонента.
function(autopilot_littlefs_image partition base_dir)
    set(options FLASH_IN_PROJECT)
    cmake_parse_arguments(arg "${options}" "" "" ${ARGN})

    get_filename_component(base_dir_full_path "${base_dir}" ABSOLUTE)
    partition_table_get_partition_info(size "--partition-name ${partition}" "size")
    partition_table_get_partition_info(offset "--partition-name ${partition}" "offset")
    if(NOT size OR NOT offset)
        message(FATAL_ERROR "partition '${partition}' not found in partition table")
    endif()

    set(image_file "${CMAKE_BINARY_DIR}/${partition}.bin")

    add_custom_target(littlefs_${partition}_bin ALL
        COMMAND "${LITTLEFS_PY}" create "${base_dir_full_path}" "${image_file}"
                -v --fs-size=${size} --name-max=${CONFIG_LITTLEFS_OBJ_NAME_LEN}
                --block-size=4096
        COMMENT "Building littlefs image for '${partition}'"
        VERBATIM)

    set_property(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" APPEND PROPERTY
                 ADDITIONAL_CLEAN_FILES "${image_file}")

    idf_component_get_property(main_args esptool_py FLASH_ARGS)
    idf_component_get_property(sub_args esptool_py FLASH_SUB_ARGS)
    esptool_py_flash_target(${partition}-flash "${main_args}" "${sub_args}")
    esptool_py_flash_target_image(${partition}-flash "${partition}"
                                  "${offset}" "${image_file}")
    add_dependencies(${partition}-flash littlefs_${partition}_bin)

    if(arg_FLASH_IN_PROJECT)
        esptool_py_flash_target_image(flash "${partition}" "${offset}" "${image_file}")
        add_dependencies(flash littlefs_${partition}_bin)
    endif()
endfunction()

autopilot_littlefs_image(assets "${WEB_DIR}" FLASH_IN_PROJECT)
