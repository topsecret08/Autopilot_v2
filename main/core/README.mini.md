# Мини-readme: `main/core`

Краткий указатель по отслеживаемым файлам Git и подпапкам.
Подробности смотрите в `README.md` репозитория и в документации `docs/`.

## Файлы

| Файл | Назначение |
|---|---|
| `alerts.c`, `alerts.h` | Оповещения и журнал тревог. |
| `antoine.c`, `antoine.h` | Уравнение Антуана (давление пара). |
| `boil_table.c`, `boil_table.h` | Кипение. |
| `boil_table_lookup.c` | Кипение. |
| `chaos_probe.c`, `chaos_probe.h` | Тест хаотических воздействий. |
| `config_backup.c`, `config_backup.h` | Конфигурация. |
| `control_config.c`, `control_config.h` | Конфигурация управления в NVS. |
| `core_pinning.h` | Заголовочный файл C/C++. |
| `eq_lock.c`, `eq_lock.h` | Блокировка равновесия. |
| `estop.c`, `estop.h` | Аварийная остановка (E-STOP). |
| `estop_logic.h` | Аварийная остановка (E-STOP). |
| `event_bus.c`, `event_bus.h` | Шина событий. |
| `event_log.c`, `event_log.h` | Журнал событий. |
| `events.c`, `events.h` | События. |
| `flags.c`, `flags.h` | Флаги состояния. |
| `flash_fs.c`, `flash_fs.h` | Работа с flash-памятью. |
| `hampel.c`, `hampel.h` | Фильтр Хампела. |
| `health.c`, `health.h` | Диагностика состояния системы. |
| `help_db.c`, `help_db.h` | База справки. |
| `hw_profile.c`, `hw_profile.h` | Профиль аппаратной конфигурации. |
| `hw_profile_rules.c`, `hw_profile_rules.h` | Профиль аппаратной конфигурации. |
| `i18n.c`, `i18n.h` | Локализация. |
| `learning.c`, `learning.h` | Обучение/автоподбор параметров. |
| `loop_verify.c`, `loop_verify.h` | Проверка основного цикла управления. |
| `loop_verify_glue.c` | Проверка основного цикла управления. |
| `mem_attr.h` | Работа с памятью. |
| `menu_callbacks.c`, `menu_callbacks.h` | Меню интерфейса. |
| `menu_engine.c`, `menu_engine.h` | Меню интерфейса. |
| `menu_tree.c`, `menu_tree.h` | Меню интерфейса. |
| `menu_validator.c`, `menu_validator.h` | Меню интерфейса. |
| `nvs_migration.c`, `nvs_migration.h` | Постоянное хранилище NVS. |
| `process_control.c`, `process_control.h` | Управление технологическим процессом. |
| `profiles.c`, `profiles.h` | Профили. |
| `pump_cal.c`, `pump_cal.h` | Насос и дозатор. |
| `recipes_db.c`, `recipes_db.h` | Рецепты. |
| `roles.c`, `roles.h` | Роли доступа. |
| `run_report.c`, `run_report.h` | Отчёты о прогоне. |
| `safety_logic.h` | Блокировки и безопасность. |
| `sd_content.c`, `sd_content.h` | Работа с SD-картой. |
| `sd_resilience.c`, `sd_resilience.h` | Работа с SD-картой. |
| `session_logic.h` | Сессии и восстановление состояния. |
| `session_manager.c`, `session_manager.h` | Сессии и восстановление состояния. |
| `session_recovery.c`, `session_recovery.h` | Сессии и восстановление состояния. |
| `skill_auth.c`, `skill_auth.h` | Навыки и права доступа. |
| `stab_detect.c`, `stab_detect.h` | Исходный код C. |
| `state.c`, `state.h` | Состояние устройства. |
| `stepper_proto.c`, `stepper_proto.h` | Шаговый двигатель. |
| `storage.c`, `storage.h` | Хранилище. |
| `storage_paths.h` | Хранилище. |
| `thermal_sim.c`, `thermal_sim.h` | Исходный код C. |
| `trust_dashboard.c`, `trust_dashboard.h` | Оценка доверия к датчикам и данным. |
| `valve_config.c`, `valve_config.h` | Клапаны. |
| `vle_ew.c`, `vle_ew.h` | Исходный код C. |
| `watchdog.c`, `watchdog.h` | Сторожевой таймер. |

> Описания составлены по именам файлов и первым комментариям.
> При добавлении новых файлов обновите этот указатель.
