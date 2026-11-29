# Полная схема подключения всех модулей

Сводная схема контроллера Automatika и внешней HMI-панели. Источник истины по выводам — [`main/config.h`](../../main/config.h) и [`sdkconfig`](../../sdkconfig); по назначению модулей — [`pinout.md`](pinout.md), [`SENSORS_ACTUATORS.md`](SENSORS_ACTUATORS.md), [`SCHEMATIC_MODULES.md`](SCHEMATIC_MODULES.md).

> Контроллер работает **headless**: локальный LVGL-дисплей отключён (`CONFIG_HMI_EXTERNAL_UI=y`). Интерфейс — внешняя HMI-панель по CAN/TWAI. Часть данных отдаётся по Wi-Fi (PWA/Android/конфигуратор и HMI data service).

## 1. Сигналы и модули

```mermaid
flowchart LR
  subgraph CTRL["Контроллер ESP32-S3 N16R8 (U1, headless)"]
    ESP["ESP32-S3 N16R8<br/>GPIO8=SDA, GPIO9=SCL"]
    BUS["I2C-шина<br/>GPIO8 SDA / GPIO9 SCL<br/>400 кГц, pull-up 4.7 кОм"]
    IO["Прямые GPIO"]
    CANCTL["CAN/TWAI<br/>TX GPIO17 / RX GPIO18<br/>500 кбит/с"]
    WIFICTL["Wi-Fi API<br/>HTTP / MQTT / PWA"]
    ESP --- BUS
    ESP --- IO
    ESP --- CANCTL
    ESP --- WIFICTL
  end

  subgraph SENS["Датчики"]
    DS18["DS18B20 ×2<br/>GPIO4, 4.7 кОм → 3.3 В<br/>куб + колонна"]
    HX711["HX711<br/>DOUT GPIO5 / SCK GPIO6<br/>тензодатчик"]
    ESTOP["E-STOP NC → GND<br/>GPIO7, pull-up, active high"]
    FLOAT["Поплавок уровня<br/>GPIO40, active low"]
    ADC1["ADS1115 #1 0x48<br/>A0 давление 4–20 мА<br/>A1 вакуум 0.5–4.5 В<br/>A2 пролив<br/>A3 пары MQ-3"]
    ADC2["ADS1115 #2 0x49<br/>A0 PT-506 через 165 Ом<br/>A1–A3 ZMPT101B фазы"]
    BMP["BMP280 0x77<br/>давление/температура"]
    XGZP["XGZP6897D 0x6D<br/>давление куба / захлёб"]
    XKC["XKC-Y25-V ×2<br/>5 В → 10к/22к + RC → GPB0/GPB1"]
    REED["Геркон флегмы<br/>сухой контакт → GPB2"]
  end

  subgraph EXP["I2C-модули расширения"]
    MCP["MCP23017 0x21<br/>GPA0–GPA7 SSR<br/>GPB0–GPB2 входы уровня"]
    PCA["PCA9685 0x40<br/>клапаны 0–2<br/>рефлюкс 3"]
    GSSR["Grove 4-ch SSR 0x11<br/>реле 0–3"]
    DAC["MCP4725 0x60<br/>0–3.3 В → вход нагрева"]
    STEPI2C["I2C-stepper 0x20<br/>опция: дозатор/мешалка"]
  end

  subgraph ACT["Исполнительные устройства"]
    SSR8["8-канальный SSR<br/>головы/тело/хвосты/мешалка/<br/>охлаждение/флегма/3ф ТЭН/резерв"]
    VALVES["Клапаны HEADS/BODY/TAILS<br/>серво дефлегматора"]
    GLOAD["Насос охлаждения,<br/>клапан воды, мешалка, резерв"]
    HEAT["Нагрев 220 В<br/>SSR-40DA или Finglai SSVR"]
    REGPWM["GPIO14 PWM 1 кГц<br/>альтернатива DAC"]
    LSA["GPIO38 PWM 2 кГц<br/>→ PWM/0–5(10)В → LSA-TH3P40Y"]
    STEP["A4988 + NEMA17<br/>STEP GPIO15 / EN GPIO16 / DIR GPIO39"]
    SOL["Соленоид<br/>GPIO41, 25 Гц"]
    BUZZ["Зуммер<br/>GPIO42 через транзистор"]
    RELAY["Safety relay<br/>GPIO47"]
    WDT["Внешний watchdog DONE<br/>GPIO48"]
  end

  subgraph HMI["Внешняя HMI-панель"]
    HMIESP["Waveshare ESP32-S3-Touch-LCD-7<br/>LVGL 800×480"]
    CANHMI["На борту панели TJA1051<br/>GPIO19 TXD / GPIO20 RXD<br/>CANH/CANL"]
    TF["TF-карта HMI<br/>MOSI 11 / SCK 12 / MISO 13<br/>CS = CH422G EXIO4"]
    HMISVC["HMI data service<br/>Wi-Fi HTTP /sdcard"]
  end

  CLIENT["Телефон / ПК<br/>PWA, Android, конфигуратор"]

  BUS --> ADC1
  BUS --> ADC2
  BUS --> MCP
  BUS --> PCA
  BUS --> GSSR
  BUS --> DAC
  BUS --> BMP
  BUS --> XGZP
  BUS --> STEPI2C

  IO --> DS18
  IO --> HX711
  IO --> ESTOP
  IO --> FLOAT
  IO --> REGPWM
  IO --> LSA
  IO --> STEP
  IO --> SOL
  IO --> BUZZ
  IO --> RELAY
  IO --> WDT

  XKC --> MCP
  REED --> MCP
  MCP --> SSR8
  PCA --> VALVES
  GSSR --> GLOAD
  DAC --> HEAT
  REGPWM -.->|"альтернатива"| HEAT
  STEPI2C -.->|"вместо GPIO-шаговика"| STEP

  CANCTL -->|"CANH / CANL, 120 Ом на концах"| CANHMI
  CANHMI --> HMIESP
  HMIESP --> TF
  HMIESP --> HMISVC

  WIFICTL <-->|"HTTP API"| CLIENT
  HMISVC <-->|"статус/манифест/файлы"| CLIENT
```

## 2. Питание и безопасность

```mermaid
flowchart LR
  MAINS["220 В AC"] --> FUSE["Предохранитель 5 A"] --> RV["Варистор 275 В"] --> EMI["EMI-фильтр"] --> ESTOPHW["Механический E-STOP<br/>разрыв фазы"]
  ESTOPHW --> HEATERPOWER["Нагреватель / SSR"]
  ESTOPHW --> PSU5["Импульсный БП 5 В"]
  PSU5 --> LDO["3.3 В<br/>AMS1117 / DC-DC"]
  LDO --> LOGIC["ESP32, датчики,<br/>I2C-модули"]
  PSU5 --> ACT5["Отдельные 5/12 В<br/>клапаны, реле, насосы, вентиляторы"]

  GPIO7["GPIO7: только сигнал<br/>E-STOP в прошивку"]
  RL["GPIO47: разрешение реле"]
  WDT["GPIO48: DONE<br/>каждые 100 мс"]
  EXTWDT["Внешний TPL5010/аналог<br/>RSTn"]
  COIL["Катушка safety-реле"]
  HEATERPOWER --- COIL

  RL --> AND["Разрешение нагрева"]
  EXTWDT --> AND
  AND --> COIL
  EXTWDT -->|"RSTn = 0 при таймауте"| RESET["Снять питание катушки"]
  RESET --> COIL
```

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

**Свободны/запрещены:** GPIO 10–13 — бывшая SD контроллера, сейчас хранилище перенесено на HMI TF; GPIO 21 — бывший DE/RE, сейчас не используется; GPIO 19/20 — USB контроллера; GPIO 22–25 отсутствуют у ESP32-S3; GPIO 26–37 заняты flash/PSRAM; GPIO 43/44 — UART0 логи; GPIO 0/3/45/46 — strapping.

## 4. I2C-устройства

| Адрес | Модуль | Линии/каналы |
|---:|---|---|
| `0x11` | Grove 4-ch SSR | реле 0 охлаждение, 1 вода, 2 мешалка, 3 резерв |
| `0x20` | I2C-stepper (опция) | SDA/SCL; оси 0 дозатор, 1 мешалка; VM отдельно |
| `0x21` | MCP23017 | GPA0–7 SSR; GPB0 XKC диоптр, GPB1 XKC overflow/NBK empty, GPB2 reed флегмы |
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

HMI TF-карта: `MOSI=GPIO11`, `SCK=GPIO12`, `MISO=GPIO13`, `CS=CH422G EXIO4` (active low). Это файлы help/lessons/tests/recipes/logs на стороне панели.

## 6. Известные расхождения в старых документах

- `docs/hardware/bom.csv`: A4988 указан как `STEP 25 / ENABLE 26`, но актуальный `main/config.h` использует **15/16/39**. BOM требует правки.
- `docs/hardware/WIRING_DIAGRAM.md`: указан `DE GPIO21`; в актуальной распиновке GPIO21 свободен, DE/RE не используется.
- `docs/hardware/INDEPENDENT_WATCHDOG.md`: написано, что `EXT_WDT_DONE_GPIO` по умолчанию `-1`; в `main/config.h` сейчас **48**. Документ описывает эталонную схему, не проверенное изделие.

Эту схему нужно считать сводной; при расхождении с отдельными файлами проверять `main/config.h` и `sdkconfig`.
