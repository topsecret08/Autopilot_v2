# Полная схема подключения всех модулей

Сводная схема контроллера Autopilot и внешней HMI-панели. Источник истины по выводам — [`main/config.h`](../../main/config.h) и [`sdkconfig.defaults`](../../sdkconfig.defaults); по назначению модулей — [`pinout.md`](pinout.md), [`SENSORS_ACTUATORS.md`](SENSORS_ACTUATORS.md), [`SCHEMATIC_MODULES.md`](SCHEMATIC_MODULES.md).

> Контроллер работает **headless**: локальный LVGL-дисплей отключён (`CONFIG_HMI_EXTERNAL_UI=y`). Интерфейс — внешняя HMI-панель по CAN/TWAI. Часть данных отдаётся по Wi-Fi (PWA/Android/конфигуратор и HMI data service).

Легенда цветов и типов линий приведена внизу каждого изображения. PNG пересобираются скриптом [`diagrams/render.py`](diagrams/render.py); инструкция — [`diagrams/README.md`](diagrams/README.md).

## 1. Сигналы и модули

![Схема подключения всех модулей](diagrams/connections_all.png)

Нажмите на изображение, чтобы открыть его в полном размере.

## 2. Питание и безопасность

![Питание и безопасность](diagrams/power_safety.png)

Нажмите на изображение, чтобы открыть его в полном размере.

> Механический E-STOP обязателен. GPIO7 — только для логики/журнала/UI, а не аппаратная защита. Внешний watchdog — эталонная схема из [`INDEPENDENT_WATCHDOG.md`](INDEPENDENT_WATCHDOG.md), перед включением нужна стендовая проверка.

## 3. Точная распиновка контроллера

| GPIO | Подключение | Тип | Примечание |
|---:|---|---|---|
| 1 | `PIN_SPILL_SENSOR` | input | зарезервирован; пролив фактически через ADS1115 #1 A2 |
| 4 | DS18B20 ×2 | bidir | 1-Wire, подтяжка 4.7 кОм к 3.3 В |
| 5 / 6 | HX711 DOUT / SCK | in / out | тензодатчик |
| 7 | E-STOP | input | NC→GND, pull-up, активный высокий |
| 8 / 9 | I2C SDA / SCL | bidir / out | 400 кГц |
| 14 | `REG_SSR_GPIO` | PWM 1 кГц | нагрев через драйвер/оптрон; альтернатива MCP4725 |
| 15 / 16 / 39 | STEP / EN / DIR | out | A4988, EN активный низкий; DIR — TAKEOFF/NBK_FEED |
| 17 / 18 | CAN TX / CAN RX | TWAI | 500 кбит/с, к HMI через transceiver |
| 38 | `LSA_PWM_GPIO` | PWM 2 кГц | PWM→0–5/0–10 В → LSA-TH3P40Y |
| 40 | Level float | input | pull-up, `LEVEL_MIN_PERCENT=15`, `MAX=95`, гистерезис 2 % |
| 41 | `SOLENOID_PWM_GPIO` | PWM 25 Гц | соленоид |
| 42 | Buzzer | out | 5 В через транзистор |
| 47 | `SAFETY_RELAY_GPIO` | out | fail-safe реле, heartbeat |
| 48 | `EXT_WDT_DONE_GPIO` | out | DONE внешнего watchdog |

**Свободны/запрещены:** GPIO 10–13 — SPI-SD контроллера, по умолчанию отключён (`CONFIG_CONTROLLER_SD_ENABLE`), иначе данные на HMI TF; GPIO 21 — бывший DE/RE, сейчас не используется; GPIO 19/20 — USB контроллера; GPIO 22–25 отсутствуют у ESP32-S3; GPIO 26–37 заняты flash/PSRAM; GPIO 43/44 — UART0 логи; GPIO 0/3/45/46 — strapping.

## 4. I2C-устройства

| Адрес | Модуль | Линии/каналы |
|---:|---|---|
| `0x11` | Grove 4-ch SSR | реле 0 охлаждение, 1 вода, 2 мешалка, 3 резерв |
| `0x20` | I2C-stepper (опция) | SDA/SCL; оси 0 дозатор, 1 мешалка; VM отдельно |
| `0x21` | MCP23017 | GPA0–7 SSR; GPB0 XKC диоптр, GPB1 XKC overflow/NBK empty, GPB2 reed флегмы. Ошибка I²C/чтения → `mcp_fault`, выходы блокируются, авария `MCP23017_IO`; сброс после восстановления шины |
| `0x40` | PCA9685 | 0 HEADS, 1 BODY, 2 TAILS, 3 REFLUX |
| `0x48` | ADS1115 #1 | A0 давление, A1 вакуум, A2 пролив, A3 пары/MQ-3 |
| `0x49` | ADS1115 #2 | A0 PT-506 165 Ом 0.1 %, A1–A3 ZMPT101B |
| `0x60` | MCP4725 | аналоговый выход 0–3.3 В на вход нагрева |
| `0x68` | DS3231 | RTC + CR2032 |
| `0x6D` | XGZP6897D | давление куба/захлёб |
| `0x77` | BMP280 | поправка точки кипения (может быть 0x76 при низком SDO) |

## 5. CAN-связь с HMI

| Сторона | Контроллер | HMI-панель |
|---|---|---|
| MCU | ESP32-S3 | ESP32-S3 на Waveshare 7" |
| TXD | GPIO17 | GPIO19 |
| RXD | GPIO18 | GPIO20 |
| Трансивер | внешний TJA1051/CJMCU-1051 | onboard TJA1051 |
| Шина | CANH / CANL | CANH / CANL |
| Терминация | 120 Ом на каждом конце | 120 Ом на каждом конце |
| Скорость | 500 кбит/с (`CONFIG_HMI_CAN_BITRATE_KBPS`) | 500 кбит/с (`HMI_CAN_BITRATE_KBPS`) |

HMI TF-карта: `MOSI=GPIO11`, `SCK=GPIO12`, `MISO=GPIO13`, `CS=CH422G EXIO4` (active low). Это файлы help/lessons/tests/recipes/logs на стороне панели; **на контроллере GPIO11–13 свободны**.

HMI поднимает STA по креденшелам из NVS; если их нет — fallback AP `Autopilot-HMI-Setup` (WPA2, случайный пароль на экране «Система → Клиенты», AP работает 10 минут). Настройка Wi-Fi: `GET/POST /api/hmi-storage/wifi` (без API-ключа; `write_enabled` меняется только с клиента setup AP). Полноценного captive-UI пока нет.

## 6. Смежные документы

- [`MODULES_WIRING.md`](MODULES_WIRING.md) — сборка из готовых модулей (Arduino-стиль): две схемы PNG + таблицы подключений;
- [`bom.csv`](bom.csv) — спецификация; A4988 указан как `GPIO15/16/39` (STEP/EN/DIR).
- [`WIRING_DIAGRAM.md`](WIRING_DIAGRAM.md) — старая текстовая схема; DE/RE не используется.
- [`INDEPENDENT_WATCHDOG.md`](INDEPENDENT_WATCHDOG.md) — эталонная схема внешнего WDT; в `main/config.h` `EXT_WDT_DONE_GPIO=48`, но документ описывает эталон, а не проверенное изделие.

Эту схему нужно считать сводной; при расхождении с отдельными файлами проверять `main/config.h` и `sdkconfig`.
