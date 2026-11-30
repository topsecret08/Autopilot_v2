# Мини-readme: `main/control`

Краткий указатель по отслеживаемым файлам Git и подпапкам.
Подробности смотрите в `README.md` репозитория и в документации `docs/`.

## Файлы

| Файл | Назначение |
|---|---|
| `adaptive_pid.c`, `adaptive_pid.h` | ПИД-регулирование. |
| `alcohol_balance.c`, `alcohol_balance.h` | Расчёт крепости/спирта. |
| `autopid_c.h` | ПИД-регулирование. |
| `autopid_glue.cpp` | ПИД-регулирование. |
| `control_logic.h` | Чистые правила валидации входов регулятора. Не меняют поведение прошивки: |
| `ctrl_alcohol_balance.c`, `ctrl_alcohol_balance.h` | Расчёт крепости/спирта. |
| `ctrl_autolearn.c`, `ctrl_autolearn.h` | Автообучение. |
| `ctrl_dose.c`, `ctrl_dose.h` | Дозирование и насос. |
| `ctrl_forecast.c`, `ctrl_forecast.h` | Прогноз. |
| `ctrl_heater.c`, `ctrl_heater.h` | Управление нагревом. |
| `ctrl_phlegm_pump.c`, `ctrl_phlegm_pump.h` | Насос и дозатор. |
| `ctrl_pid.c`, `ctrl_pid.h` | ПИД-регулирование. |
| `ctrl_safety.c`, `ctrl_safety.h` | Блокировки и безопасность. |
| `ctrl_scale.c`, `ctrl_scale.h` | Весы и расчёт объёма. |
| `ctrl_sensor_calib.c`, `ctrl_sensor_calib.h` | Датчики. |
| `ctrl_stepper.c`, `ctrl_stepper.h` | Шаговый двигатель. |
| `ctrl_time_predict.c`, `ctrl_time_predict.h` | Прогнозирование. |
| `ctrl_valve_control.c`, `ctrl_valve_control.h` | Клапаны. |
| `ctrl_valves.c`, `ctrl_valves.h` | Клапаны. |
| `energy_anomaly.c`, `energy_anomaly.h` | Энергопотребление. |
| `flood_detector.c`, `flood_detector.h` | Защита от перелива. |
| `fraction_logic.c`, `fraction_logic.h` | Фракции отбора. |
| `fraction_periodic.c`, `fraction_periodic.h` | Фракции отбора. |
| `heater_logic.h` | Управление нагревом. |
| `mass_balance.c`, `mass_balance.h` | Масса и вес. |
| `param_registry.c`, `param_registry.h` | Параметры. |
| `param_step.h` | Параметры. |
| `pid_autotune.c`, `pid_autotune.h` | ПИД-регулирование. |
| `predictive_heat.c`, `predictive_heat.h` | Прогнозирование. |
| `pump_doser.c`, `pump_doser.h` | Дозирование и насос. |
| `quality_metrics.c`, `quality_metrics.h` | Качество сигнала. |
| `reflux.c`, `reflux.h` | Исходный код C. |
| `regulator_driver.c`, `regulator_driver.h` | Регулятор мощности/ПИД. |
| `regulator_math.h` | Регулятор мощности/ПИД. |
| `regulator_settings_logic.h` | Регулятор мощности/ПИД. |
| `safety_gate.c`, `safety_gate.h` | Блокировки и безопасность. |
| `select_algorithm.c`, `select_algorithm.h` | Исходный код C. |
| `sensor_fusion.c`, `sensor_fusion.h` | Датчики. |
| `valve_calibration.c`, `valve_calibration.h` | Клапаны. |
| `volume_feedback.c`, `volume_feedback.h` | Обратная связь по объёму. |

> Описания составлены по именам файлов и первым комментариям.
> При добавлении новых файлов обновите этот указатель.
