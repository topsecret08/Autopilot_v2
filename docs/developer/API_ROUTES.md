# HTTP API

Сгенерировано `tools/gen_api_docs.py` из таблиц маршрутов `main/web/web_api.c`, `main/web/web_push.c` и `firmware_hmi_project/main/hmi_data_service.c`.

Всего маршрутов: 143.

## HTTP API контроллера

| Метод | Путь | Обработчик | Авторизация |
|---|---|---|---|
| `GET` | `/api/ai/status` | `h_ai_status` | — |
| `GET` | `/api/alcohol` | `h_alcohol` | — |
| `POST` | `/api/alcohol` | `h_alcohol` | — |
| `GET` | `/api/alerts` | `h_alerts` | — |
| `POST` | `/api/alerts/ack` | `h_alerts_ack` | — |
| `GET` | `/api/autotune` | `h_autotune` | — |
| `POST` | `/api/autotune` | `h_autotune` | — |
| `POST` | `/api/backup/telegram` | `h_backup_telegram` | — |
| `GET` | `/api/beer` | `h_beer` | — |
| `POST` | `/api/beer` | `h_beer` | — |
| `GET` | `/api/boost` | `h_boost` | — |
| `POST` | `/api/boost` | `h_boost` | — |
| `POST` | `/api/brewfather` | `h_brewfather` | — |
| `POST` | `/api/calendar` | `h_calendar` | — |
| `GET` | `/api/calib/pump` | `h_calib_pump_get` | — |
| `POST` | `/api/calib/pump` | `h_calib_pump_set` | — |
| `GET` | `/api/calib/scale/points` | `h_calib_scale_points_get` | — |
| `POST` | `/api/calib/scale/points/add` | `h_calib_scale_points_add` | — |
| `POST` | `/api/calib/scale/points/apply` | `h_calib_scale_points_apply` | — |
| `POST` | `/api/calib/scale/points/clear` | `h_calib_scale_points_clear` | — |
| `POST` | `/api/calib/scale/start` | `h_calib_scale_start` | — |
| `POST` | `/api/calib/scale/tare` | `h_calib_scale_tare` | — |
| `GET` | `/api/calib/sensors` | `h_calib_sensors` | — |
| `POST` | `/api/calib/sensors` | `h_calib_sensors` | — |
| `POST` | `/api/calib/sensors/abort` | `h_calib_sensors_abort` | — |
| `GET` | `/api/calib/state` | `h_calib_state` | — |
| `GET` | `/api/config` | `h_config` | — |
| `POST` | `/api/config` | `h_config` | — |
| `POST` | `/api/config/export` | `h_config_export` | — |
| `POST` | `/api/config/import` | `h_config_import` | — |
| `GET` | `/api/control` | `h_control` | — |
| `POST` | `/api/control` | `h_control` | — |
| `GET` | `/api/diag/i2c` | `h_diag_i2c` | — |
| `GET` | `/api/diag/sensors` | `h_diag_sensors` | — |
| `GET` | `/api/diag/watchdog` | `h_diag_watchdog` | — |
| `POST` | `/api/dose` | `h_dose` | — |
| `GET` | `/api/env` | `h_env` | — |
| `POST` | `/api/estop` | `h_estop` | — |
| `GET` | `/api/events` | `h_events` | — |
| `GET` | `/api/hardware` | `h_hardware` | — |
| `POST` | `/api/hardware` | `h_hardware` | — |
| `GET` | `/api/health` | `h_health` | — |
| `GET` | `/api/help` | `h_help_get` | — |
| `GET` | `/api/history/processes` | `h_history_processes` | — |
| `GET` | `/api/hmi/access` | `h_hmi_access` | — |
| `GET` | `/api/i18n` | `h_i18n` | — |
| `POST` | `/api/i18n` | `h_i18n` | — |
| `GET` | `/api/logs/finish` | `h_log_finish` | — |
| `POST` | `/api/maint/db` | `h_maint_db` | — |
| `POST` | `/api/maint/reset` | `h_maint_reset` | — |
| `POST` | `/api/menu/toggle` | `h_menu_toggle` | — |
| `GET` | `/api/menu/toggles` | `h_menu_toggles` | — |
| `POST` | `/api/mqtt` | `h_mqtt` | — |
| `GET` | `/api/ntc` | `h_ntc` | — |
| `GET` | `/api/ntc/calib` | `h_ntc_calib` | — |
| `POST` | `/api/ntc/calib` | `h_ntc_calib` | — |
| `GET` | `/api/ota` | `h_ota_get` | — |
| `POST` | `/api/ota` | `h_ota_post` | — |
| `POST` | `/api/ota/confirm` | `h_ota_confirm` | — |
| `POST` | `/api/ota/secure` | `h_ota_secure` | — |
| `POST` | `/api/ota/url` | `h_ota_url` | — |
| `GET` | `/api/overflow/reset` | `h_overflow_reset` | — |
| `POST` | `/api/overflow/reset` | `h_overflow_reset` | — |
| `GET` | `/api/param` | `h_param_get` | — |
| `POST` | `/api/param` | `h_param_post` | — |
| `POST` | `/api/pause` | `h_pause` | — |
| `POST` | `/api/planner/calc` | `h_planner_calc` | — |
| `POST` | `/api/power` | `h_power` | — |
| `GET` | `/api/preflight` | `h_preflight` | — |
| `DELETE` | `/api/profiles` | `h_profiles` | — |
| `GET` | `/api/profiles` | `h_profiles` | — |
| `POST` | `/api/profiles` | `h_profiles` | — |
| `POST` | `/api/push/subscribe` | `h_subscribe` | — |
| `POST` | `/api/push/test` | `h_test` | — |
| `POST` | `/api/push/unsubscribe` | `h_unsubscribe` | — |
| `GET` | `/api/push/vapid` | `h_vapid` | — |
| `GET` | `/api/recipe` | `h_recipe_get` | — |
| `GET` | `/api/recipes` | `h_recipes_list` | — |
| `GET` | `/api/remote` | `h_remote` | — |
| `POST` | `/api/remote` | `h_remote` | — |
| `POST` | `/api/resume` | `h_resume` | — |
| `GET` | `/api/run/report` | `h_run_report` | — |
| `GET` | `/api/safety` | `h_safety` | — |
| `POST` | `/api/safety` | `h_safety` | — |
| `POST` | `/api/script/enable` | `h_script_enable` | — |
| `POST` | `/api/script/run` | `h_script_run` | — |
| `GET` | `/api/script/state` | `h_script_state` | — |
| `POST` | `/api/selection/algo` | `h_fsel_algo` | — |
| `GET` | `/api/selection/config` | `h_fsel_config` | — |
| `POST` | `/api/selection/config` | `h_fsel_config` | — |
| `POST` | `/api/selection/next` | `h_fsel_next` | — |
| `POST` | `/api/selection/next_stage` | `h_fsel_next` | — |
| `POST` | `/api/selection/options` | `h_fsel_options` | — |
| `POST` | `/api/selection/param` | `h_fsel_param` | — |
| `GET` | `/api/selection/state` | `h_fsel_state` | — |
| `GET` | `/api/session` | `h_session` | — |
| `POST` | `/api/session` | `h_session` | — |
| `POST` | `/api/session/minimize` | `h_session_minimize` | — |
| `POST` | `/api/session/restore` | `h_session_restore` | — |
| `GET` | `/api/session/state` | `h_session_state` | — |
| `POST` | `/api/session/stop` | `h_session_stop` | — |
| `POST` | `/api/settings` | `h_settings` | — |
| `POST` | `/api/start` | `h_start` | — |
| `GET` | `/api/state` | `h_state` | — |
| `GET` | `/api/stepper` | `h_stepper` | — |
| `POST` | `/api/stepper` | `h_stepper` | — |
| `POST` | `/api/stop` | `h_stop` | — |
| `GET` | `/api/storage/status` | `h_storage_status` | — |
| `POST` | `/api/telegram` | `h_telegram` | — |
| `POST` | `/api/telegram/test` | `h_telegram_test` | — |
| `GET` | `/api/trust` | `h_trust` | — |
| `GET` | `/api/usb/status` | `h_usb_status` | — |
| `POST` | `/api/verify/action` | `h_verify_action` | — |
| `POST` | `/api/verify/freeze` | `h_verify_freeze` | — |
| `POST` | `/api/verify/fuzz` | `h_verify_fuzz` | — |
| `POST` | `/api/verify/module` | `h_verify_module` | — |
| `POST` | `/api/verify/replay` | `h_verify_replay` | — |
| `POST` | `/api/verify/shadow` | `h_verify_shadow` | — |
| `POST` | `/api/verify/stage` | `h_verify_stage` | — |
| `GET` | `/api/verify/state` | `h_verify_state` | — |
| `POST` | `/api/wifi` | `h_wifi` | — |
| `POST` | `/api/wifi/forget` | `h_wifi_forget` | — |
| `GET` | `/api/wifi/scan` | `h_wifi_scan_get` | — |
| `POST` | `/api/wifi/scan` | `h_wifi_scan_post` | — |
| `GET` | `/api/wifi/status` | `h_wifi_status` | — |
| `POST` | `/api/work/finish` | `h_work_finish` | — |
| `GET` | `/ws` | `h_ws` | — |

## Сервис данных HMI (Wi-Fi HTTP)

| Метод | Путь | Обработчик | Авторизация |
|---|---|---|---|
| `OPTIONS` | `/api/hmi-storage/*` | `h_cors_preflight` | — |
| `POST` | `/api/hmi-storage/db/backup` | `h_db_backup_create` | ключ HMI |
| `GET` | `/api/hmi-storage/db/backup/*` | `h_db_backup_get` | ключ HMI |
| `GET` | `/api/hmi-storage/db/export` | `h_db_export` | ключ HMI |
| `GET` | `/api/hmi-storage/file` | `h_file` | ключ HMI |
| `POST` | `/api/hmi-storage/import` | `h_upload_import` | ключ HMI |
| `POST` | `/api/hmi-storage/import/*` | `h_upload_import` | ключ HMI |
| `GET` | `/api/hmi-storage/logs` | `h_logs` | ключ HMI |
| `GET` | `/api/hmi-storage/manifest` | `h_manifest` | ключ HMI |
| `GET` | `/api/hmi-storage/status` | `h_status` | ключ HMI |
| `POST` | `/api/hmi-storage/upload` | `h_upload_create` | ключ HMI |
| `DELETE` | `/api/hmi-storage/upload/*` | `h_upload_abort` | ключ HMI |
| `POST` | `/api/hmi-storage/upload/*` | `h_upload_commit` | ключ HMI |
| `PUT` | `/api/hmi-storage/upload/*` | `h_upload_chunk` | ключ HMI |
| `GET` | `/api/hmi-storage/wifi` | `h_wifi` | ключ HMI |
| `POST` | `/api/hmi-storage/wifi` | `h_wifi_config` | ключ HMI |
