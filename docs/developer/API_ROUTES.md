# HTTP API

Сгенерировано `tools/gen_api_docs.py` из таблиц маршрутов `main/web/web_api.c`, `main/web/web_push.c` и `firmware_hmi_project/main/hmi_data_service.c`.

Всего маршрутов: 146.

## HTTP API контроллера

| Метод | Путь | Обработчик | Авторизация |
|---|---|---|---|
| `GET` | `/api/ai/status` | `h_ai_status` | ключ |
| `GET` | `/api/alcohol` | `h_alcohol` | ключ |
| `POST` | `/api/alcohol` | `h_alcohol` | ключ |
| `GET` | `/api/alerts` | `h_alerts` | ключ |
| `POST` | `/api/alerts/ack` | `h_alerts_ack` | ключ |
| `GET` | `/api/autotune` | `h_autotune` | ключ |
| `POST` | `/api/autotune` | `h_autotune` | ключ |
| `POST` | `/api/backup/telegram` | `h_backup_telegram` | ключ |
| `GET` | `/api/beer` | `h_beer` | ключ |
| `POST` | `/api/beer` | `h_beer` | ключ |
| `GET` | `/api/boost` | `h_boost` | ключ |
| `POST` | `/api/boost` | `h_boost` | ключ |
| `POST` | `/api/brewfather` | `h_brewfather` | ключ |
| `POST` | `/api/calendar` | `h_calendar` | ключ |
| `GET` | `/api/calib/pump` | `h_calib_pump_get` | ключ |
| `POST` | `/api/calib/pump` | `h_calib_pump_set` | ключ |
| `GET` | `/api/calib/scale/points` | `h_calib_scale_points_get` | ключ |
| `POST` | `/api/calib/scale/points/add` | `h_calib_scale_points_add` | ключ |
| `POST` | `/api/calib/scale/points/apply` | `h_calib_scale_points_apply` | ключ |
| `POST` | `/api/calib/scale/points/clear` | `h_calib_scale_points_clear` | ключ |
| `POST` | `/api/calib/scale/start` | `h_calib_scale_start` | ключ |
| `POST` | `/api/calib/scale/tare` | `h_calib_scale_tare` | ключ |
| `GET` | `/api/calib/sensors` | `h_calib_sensors` | ключ |
| `POST` | `/api/calib/sensors` | `h_calib_sensors` | ключ |
| `POST` | `/api/calib/sensors/abort` | `h_calib_sensors_abort` | ключ |
| `GET` | `/api/calib/state` | `h_calib_state` | ключ |
| `GET` | `/api/config` | `h_config` | ключ |
| `POST` | `/api/config` | `h_config` | ключ |
| `POST` | `/api/config/clear-key` | `h_config_clear_key` | ключ |
| `POST` | `/api/config/export` | `h_config_export` | ключ |
| `POST` | `/api/config/generate-key` | `h_config_generate_key` | setup AP / ключ |
| `POST` | `/api/config/import` | `h_config_import` | ключ |
| `GET` | `/api/control` | `h_control` | ключ |
| `POST` | `/api/control` | `h_control` | ключ |
| `GET` | `/api/diag/i2c` | `h_diag_i2c` | ключ |
| `GET` | `/api/diag/sensors` | `h_diag_sensors` | ключ |
| `GET` | `/api/diag/watchdog` | `h_diag_watchdog` | ключ |
| `POST` | `/api/dose` | `h_dose` | ключ |
| `GET` | `/api/env` | `h_env` | ключ |
| `POST` | `/api/estop` | `h_estop` | ключ |
| `GET` | `/api/events` | `h_events` | ключ |
| `GET` | `/api/hardware` | `h_hardware` | ключ |
| `POST` | `/api/hardware` | `h_hardware` | ключ |
| `GET` | `/api/health` | `h_health` | — / ключ |
| `GET` | `/api/help` | `h_help_get` | ключ |
| `GET` | `/api/history/processes` | `h_history_processes` | ключ |
| `GET` | `/api/hmi/access` | `h_hmi_access` | ключ |
| `GET` | `/api/i18n` | `h_i18n` | ключ |
| `POST` | `/api/i18n` | `h_i18n` | ключ |
| `GET` | `/api/logs/finish` | `h_log_finish` | ключ |
| `POST` | `/api/maint/db` | `h_maint_db` | ключ |
| `POST` | `/api/maint/reset` | `h_maint_reset` | ключ |
| `POST` | `/api/menu/toggle` | `h_menu_toggle` | ключ |
| `GET` | `/api/menu/toggles` | `h_menu_toggles` | ключ |
| `POST` | `/api/mqtt` | `h_mqtt` | ключ |
| `GET` | `/api/ntc` | `h_ntc` | ключ |
| `GET` | `/api/ntc/calib` | `h_ntc_calib` | ключ |
| `POST` | `/api/ntc/calib` | `h_ntc_calib` | ключ |
| `GET` | `/api/ota` | `h_ota_get` | ключ |
| `POST` | `/api/ota` | `h_ota_post` | ключ |
| `POST` | `/api/ota/confirm` | `h_ota_confirm` | ключ |
| `POST` | `/api/ota/secure` | `h_ota_secure` | ключ |
| `POST` | `/api/ota/url` | `h_ota_url` | ключ |
| `GET` | `/api/overflow/reset` | `h_overflow_reset` | ключ |
| `POST` | `/api/overflow/reset` | `h_overflow_reset` | ключ |
| `GET` | `/api/param` | `h_param_get` | ключ |
| `POST` | `/api/param` | `h_param_post` | ключ |
| `POST` | `/api/pause` | `h_pause` | ключ |
| `POST` | `/api/planner/calc` | `h_planner_calc` | ключ |
| `POST` | `/api/power` | `h_power` | ключ |
| `GET` | `/api/preflight` | `h_preflight` | ключ |
| `DELETE` | `/api/profiles` | `h_profiles` | ключ |
| `GET` | `/api/profiles` | `h_profiles` | ключ |
| `POST` | `/api/profiles` | `h_profiles` | ключ |
| `POST` | `/api/push/subscribe` | `h_subscribe` | ключ |
| `POST` | `/api/push/test` | `h_test` | ключ |
| `POST` | `/api/push/unsubscribe` | `h_unsubscribe` | ключ |
| `GET` | `/api/push/vapid` | `h_vapid` | ключ |
| `GET` | `/api/recipe` | `h_recipe_get` | ключ |
| `GET` | `/api/recipes` | `h_recipes_list` | ключ |
| `GET` | `/api/remote` | `h_remote` | ключ |
| `POST` | `/api/remote` | `h_remote` | ключ |
| `POST` | `/api/resume` | `h_resume` | ключ |
| `GET` | `/api/run/report` | `h_run_report` | ключ |
| `GET` | `/api/safety` | `h_safety` | ключ |
| `POST` | `/api/safety` | `h_safety` | ключ |
| `POST` | `/api/script/enable` | `h_script_enable` | ключ |
| `POST` | `/api/script/run` | `h_script_run` | ключ |
| `GET` | `/api/script/state` | `h_script_state` | ключ |
| `POST` | `/api/selection/algo` | `h_fsel_algo` | ключ |
| `GET` | `/api/selection/config` | `h_fsel_config` | ключ |
| `POST` | `/api/selection/config` | `h_fsel_config` | ключ |
| `POST` | `/api/selection/next` | `h_fsel_next` | ключ |
| `POST` | `/api/selection/next_stage` | `h_fsel_next` | ключ |
| `POST` | `/api/selection/options` | `h_fsel_options` | ключ |
| `POST` | `/api/selection/param` | `h_fsel_param` | ключ |
| `GET` | `/api/selection/state` | `h_fsel_state` | ключ |
| `GET` | `/api/session` | `h_session` | ключ |
| `POST` | `/api/session` | `h_session` | ключ |
| `POST` | `/api/session/minimize` | `h_session_minimize` | ключ |
| `POST` | `/api/session/restore` | `h_session_restore` | ключ |
| `GET` | `/api/session/state` | `h_session_state` | ключ |
| `POST` | `/api/session/stop` | `h_session_stop` | ключ |
| `POST` | `/api/settings` | `h_settings` | ключ |
| `POST` | `/api/start` | `h_start` | ключ |
| `GET` | `/api/state` | `h_state` | ключ |
| `GET` | `/api/stepper` | `h_stepper` | ключ |
| `POST` | `/api/stepper` | `h_stepper` | ключ |
| `POST` | `/api/stop` | `h_stop` | ключ |
| `GET` | `/api/storage/status` | `h_storage_status` | ключ |
| `POST` | `/api/telegram` | `h_telegram` | ключ |
| `POST` | `/api/telegram/test` | `h_telegram_test` | ключ |
| `GET` | `/api/trust` | `h_trust` | ключ |
| `GET` | `/api/usb/status` | `h_usb_status` | ключ |
| `POST` | `/api/verify/action` | `h_verify_action` | ключ |
| `POST` | `/api/verify/freeze` | `h_verify_freeze` | ключ |
| `POST` | `/api/verify/fuzz` | `h_verify_fuzz` | ключ |
| `POST` | `/api/verify/module` | `h_verify_module` | ключ |
| `POST` | `/api/verify/replay` | `h_verify_replay` | ключ |
| `POST` | `/api/verify/shadow` | `h_verify_shadow` | ключ |
| `POST` | `/api/verify/stage` | `h_verify_stage` | ключ |
| `GET` | `/api/verify/state` | `h_verify_state` | ключ |
| `POST` | `/api/wifi` | `h_wifi` | setup AP / ключ |
| `POST` | `/api/wifi/forget` | `h_wifi_forget` | ключ |
| `GET` | `/api/wifi/scan` | `h_wifi_scan_get` | setup AP / ключ |
| `POST` | `/api/wifi/scan` | `h_wifi_scan_post` | setup AP / ключ |
| `GET` | `/api/wifi/status` | `h_wifi_status` | setup AP / ключ |
| `POST` | `/api/work/finish` | `h_work_finish` | ключ |
| `GET` | `/api/ws-token` | `h_ws_token` | ключ |
| `GET` | `/ws` | `h_ws` | — |

## Сервис данных HMI (Wi-Fi HTTP)

| Метод | Путь | Обработчик | Авторизация |
|---|---|---|---|
| `OPTIONS` | `/api/hmi-storage/*` | `h_cors_preflight` | — |
| `POST` | `/api/hmi-storage/db/backup` | `h_db_backup_create` | ключ |
| `GET` | `/api/hmi-storage/db/backup/*` | `h_db_backup_get` | ключ |
| `GET` | `/api/hmi-storage/db/export` | `h_db_export` | ключ |
| `GET` | `/api/hmi-storage/file` | `h_file` | ключ |
| `POST` | `/api/hmi-storage/import` | `h_upload_import` | ключ |
| `POST` | `/api/hmi-storage/import/*` | `h_upload_import` | ключ |
| `GET` | `/api/hmi-storage/logs` | `h_logs` | ключ |
| `GET` | `/api/hmi-storage/manifest` | `h_manifest` | ключ |
| `GET` | `/api/hmi-storage/status` | `h_status` | ключ |
| `POST` | `/api/hmi-storage/upload` | `h_upload_create` | ключ |
| `DELETE` | `/api/hmi-storage/upload/*` | `h_upload_abort` | ключ |
| `POST` | `/api/hmi-storage/upload/*` | `h_upload_commit` | ключ |
| `PUT` | `/api/hmi-storage/upload/*` | `h_upload_chunk` | ключ |
| `GET` | `/api/hmi-storage/wifi` | `h_wifi` | ключ |
| `POST` | `/api/hmi-storage/wifi` | `h_wifi_config` | ключ |
