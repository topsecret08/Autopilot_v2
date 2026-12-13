# Мини-readme: `main/hal`

Краткий указатель по отслеживаемым файлам Git и подпапкам.
Подробности смотрите в `README.md` репозитория и в документации `docs/`.

## Файлы

| Файл | Назначение |
|---|---|
| `baro.c`, `baro.h` | Исходный код C. |
| `hal_1wire.c`, `hal_1wire.h` | Последние значения, обновляемые фоновой задачей. |
| `hal_actuator_readback.c`, `hal_actuator_readback.h` | Исходный код C. |
| `hal_adc.c`, `hal_adc.h` | Исходный код C. |
| `ntc.c`, `ntc.h` | NTC-термисторы на ADS1115 #3/#4: делитель, Beta-уравнение, кэш и проверка обрыва. |
| `hal_dac.c`, `hal_dac.h` | Исходный код C. |
| `hal_display.h` | ESP_OK — экран готов. При ошибке дисплей не регистрируется в LVGL: |
| `hal_ext_watchdog.c`, `hal_ext_watchdog.h` | Сторожевой таймер. |
| `hal_headless.c` | Исходный код C. |
| `hal_hx711.c`, `hal_hx711.h` | КРИТИЧНО: mux должен быть статическим! |
| `hal_i2c.c`, `hal_i2c.h` | Исходный код C. |
| `hal_lsa_pwm.c`, `hal_lsa_pwm.h` | Исходный код C. |
| `hal_mcp23017.c`, `hal_mcp23017.h` | Исходный код C. |
| `hal_relay.c`, `hal_relay.h` | Исходный код C. |
| `hal_safety_relay.c`, `hal_safety_relay.h` | Блокировки и безопасность. |
| `hal_sd.c`, `hal_sd.h` | Исходный код C. |
| `hal_touch.h` | Заголовочный файл C/C++. |
| `hal_usb.c`, `hal_usb.h` | Ответ на «AUTOPILOT?»: одна строка JSON. Нужен конфигуратору на ПК, чтобы |
| `i2c_stepper.c`, `i2c_stepper.h` | Шаговый двигатель. |
| `pressure_pt506.c`, `pressure_pt506.h` | Исходный код C. |
| `pressure_sensor.c`, `pressure_sensor.h` | Датчики. |
| `pressure_xgzp6897d.c`, `pressure_xgzp6897d.h` | Исходный код C. |
| `sensor_pipeline.c`, `sensor_pipeline.h` | Датчики. |
| `sensor_trust.c`, `sensor_trust.h` | Оценка доверия к датчикам и данным. |
| `temp_filter.c`, `temp_filter.h` | Линейный тренд по последним до 3 валидным сэмплам. |
| `zmpt_rms.c`, `zmpt_rms.h` | Rough RMS estimate from ADS1115 samples: sample window, remove DC, compute RMS. |
| `zone_consensus.c`, `zone_consensus.h` | Исходный код C. |

> Описания составлены по именам файлов и первым комментариям.
> При добавлении новых файлов обновите этот указатель.
