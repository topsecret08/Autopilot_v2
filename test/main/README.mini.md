# Мини-readme: `test/main`

Краткий указатель по отслеживаемым файлам Git и подпапкам.
Подробности смотрите в `README.md` репозитория и в документации `docs/`.

## Файлы

| Файл | Назначение |
|---|---|
| `CMakeLists.txt` | Файл сборки CMake. |
| `main.c` | Точка входа. |
| `stubs.c` | Минимальные заглушки для unit-тестов. |
| `test_alcohol_balance.c` | Расчёт крепости/спирта. |
| `test_cache_manager.c` | Кэш экранов: таблица не переполняется при 17+ экранах. |
| `test_capability.c` | Тесты. |
| `test_control_filters.c` | Тесты. |
| `test_eq_lock.c` | Тесты. |
| `test_estop_logic.c` | Аварийная остановка (E-STOP). |
| `test_event_bus.c` | Шина событий. |
| `test_event_log.c` | Тесты. |
| `test_heater_logic.c` | Управление нагревом. |
| `test_hw_profile.c` | Профиль аппаратной конфигурации. |
| `test_interface_conflicts.c` | Тесты. |
| `test_level_logic.c` | Датчик уровня. |
| `test_loop_verify.c` | Проверка основного цикла управления. |
| `test_physics.c` | Тесты. |
| `test_predictor_counters.c` | Счётчики предсказателей не переполняются после 65 535 наблюдений. |
| `test_pid_metrics.c` | ПИД-регулирование. |
| `test_pump_doser.c` | Дозирование и насос. |
| `test_readback_relay.c` | Тесты. |
| `test_regulator.c` | Регулятор мощности/ПИД. |
| `test_selection_logic.c` | Тесты. |
| `test_sensor_pipeline.c` | Тесты. |
| `test_sim_chaos.c` | Тесты. |
| `test_stepper.c` | Шаговый двигатель. |
| `test_temp_filter.c` | Тесты. |
| `test_trust.c` | Оценка доверия к датчикам и данным. |
| `test_trust_dashboard.c` | Оценка доверия к датчикам и данным. |
| `test_verify_fuzz.c` | Тесты. |

> Описания составлены по именам файлов и первым комментариям.
> При добавлении новых файлов обновите этот указатель.
