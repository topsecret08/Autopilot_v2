# Протокол HMI CAN (TWAI) — Autopilot

Статус: актуально для `main` после `v2.3.5`; базовый протокол `CAN_HMI 2.3.5`.
Полный справочник команд и форматов — в [`protocol/README.md`](../../protocol/README.md)
и заголовке `protocol/can_hmi/can_hmi_proto.h`.

## 1. Назначение

Выносной HMI (Waveshare ESP32-S3-Touch-LCD-7, 800×480, LVGL 8.4) подключается к
контроллеру Autopilot по **CAN 2.0A (TWAI)** через трансиверы TJA1051. При
недоступности CAN панель использует **резервный Wi‑Fi TCP-канал** (порт 3333,
`protocol/wifi_hmi`, формат AWH2). Safety, PID, нагрев, клапаны, E-STOP и
процессная логика остаются на контроллере.

## 2. Физический уровень CAN

| Параметр | Значение |
|---|---|
| Шина | CAN 2.0A, standard 11-bit IDs, DLC=8 |
| Скорость | 500 kbps по умолчанию (конфиг 250/500/1000) |
| Контроллер TX/RX | GPIO17 / GPIO18 (TWAI, GPIO matrix) |
| Контроллер трансивер | TJA1051 / CJMCU-1051, 3.3V логика |
| HMI TX/RX | GPIO19 / GPIO20 (Waveshare onboard TJA1051) |
| Терминаторы | 120 Ом на обоих концах шины |
| Общий GND | обязателен |

GPIO19/20 на контроллере ESP32-S3 не используются (native USB). GPIO15/16 на HMI не используются (панель/отладка).

## 3. Модель обмена

HMI — application master: периодически отправляет `POLL`, при необходимости
отправляет `CMD`. Контроллер отвечает кадрами телеметрии и `ACK`. Контроллер не
инициирует трафик сам, кроме резервного Wi‑Fi-сервера (ожидает клиента панели).

- Poll period: 200 ms (`HMI_POLL_MS`).
- Reply timeout CAN: 150 ms (`HMI_REPLY_TIMEOUT_MS`), резерв Wi‑Fi: 400 ms.
- Link lost: 3 пропущенных снимка подряд (0.6 с) для каждого транспорта отдельно.
- При недоступном CAN панель продолжает опрос по Wi‑Fi и независимо пытается
  восстановить TWAI; если `twai_driver_install` не удался на старте, панель не
  завершает инициализацию, а работает через резерв и повторяет установку CAN.

## 4. CAN IDs

| ID | Направление | Назначение |
|---:|---|---|
| `0x100` | HMI -> CTRL | CMD |
| `0x101` | HMI -> CTRL | POLL (data[0]=seq) |
| `0x102` | HMI -> CTRL | LOG_POLL (seq, acked) |
| `0x103` | HMI -> CTRL | RECIPE chunk (seq, idx, flags, 5 байт payload) |
| `0x180..0x186` | CTRL -> HMI | TLM_A..TLM_G |
| `0x187` | CTRL -> HMI | LOG |
| `0x188..0x189` | CTRL -> HMI | TLM_H/TLM_I (весы, фракция, ZMPT) |
| `0x18F` | CTRL -> HMI | ACK/PONG/SNAPSHOT_END/CONFIG и специализированные ACK |

## 5. Формат данных CAN

Все multi-byte поля little-endian, ровно 8 байт данных. `data[0]` — `seq` в
телеметрии/командах/ACK; ответ несёт тот же `seq`. CRC внутри CAN-кадра не
передаётся.

### TLM_A (state/flags)
`seq, stage, mode_type, flags1, flags2, eq_phase, estop_mode|flags3_hi, reason_code`

### TLM_B (temps, x100 C, int16)
`seq, cube_x100, column_x100, deph_x100, reserved`

### TLM_C (temps/level)
`seq, jacket_x100, tank_x100, ambient_x100, level_pct`

### TLM_D (process)
`seq, pressure_x1000(bar), vacuum_x10(mbar), flow_x100(LPM), power_x2`

### TLM_E (volumes)
`seq, heads_ml_u16, body_ml_u16, tails_ml_u16, lsa_duty_x2`

### TLM_F (sensors)
`seq, pt506_x1000(bar), xgzp_x10(kPa), zmpt_v1, zmpt_v2, zmpt_v3, fault_phase`

### TLM_G (target/elapsed)
`seq, target_x100, deph_x100, elapsed_lo_u16, elapsed_hi_u8, reserved`

### TLM_H / TLM_I
Дополнительные кадры: весы (`weight_g`, расход, `scale_ready/active/fraction`)
и ZMPT (`zmpt_ctrl`). Опциональны; панель принимает снимок без них.

### CMD (HMI -> CTRL)
`seq, cmd_id, p0..p5`. Полный список — в `can_hmi_proto.h`; основные команды:

`0x01 START`, `0x02 STOP`, `0x03 PAUSE`, `0x04 POWER`, `0x05 SAFETY_RESET`,
`0x06 PING`, `0x07 GET_CONFIG`, `0x08 SET_PARAM`, `0x09 GET_STORAGE`,
`0x0A RESUME`, `0x0B OVERFLOW_RESET`, `0x0C GET_PARAM`, `0x0F PROFILE_LIST`,
`0x10 PROFILE_SAVE`, `0x11 PROFILE_LOAD`, `0x12 PROFILE_DELETE`,
`0x13 PID_SET`, `0x14 PID_GET`, `0x15/0x16 PID_AUTOTUNE_START/STOP`,
`0x17 OTA_BEGIN`, `0x18 OTA_CHUNK`, `0x2A OTA_CHUNK6`, `0x19 OTA_END`,
`0x1A OTA_STATUS`, `0x1B OTA_ROLLBACK`, `0x1C MODE_SETTINGS_GET`,
`0x1D MODE_SETTINGS_SET`, `0x1E MODE_SETTINGS_RESET`, `0x1F WIFI_CONFIG_SET`,
`0x20 GET_MODE_SETTINGS`, `0x21..0x23 PROFILE_NAME_*`, `0x24 OTA_URL`,
`0x25 PROFILE_INFO`, `0x26 MODE_SETTINGS_COPY`, `0x27 VERSION`,
`0x28 ACTUATOR_TEST`, `0x29 BOOST`.

Правила команд:

- `START`: `p0` — `process_type_t` 1…9. Неизвестный/нулевой режим отклоняется
  (`CAN_HMI_ERR_MODE`), подстановки прежнего режима или дистилляции нет. Запуск
  и остановка идут через `process_control_start()` / `process_control_stop()`.
- `POWER`: `p0.bit0=auto`, `p1..p2=power_x10 u16`.
- `ACTUATOR_TEST`: каналы 2…6 (SSR-клапаны голов/тела/хвостов, мешалка, насос
  охлаждения), `p1..p2` = 100…3000 мс (`0` — выключить), для импульса
  `p3 = CAN_HMI_TEST_MARKER (0xA7)`. Только сервисный режим контроллера без
  активного процесса, нагрева, E-STOP и блокировок. Контроллер проверяет
  уровень GPIO MCP23017 до и после импульса, аварийно останавливает выход по
  тайм-ауту/отказу и поднимает `HMI_TEST_OFF_FAILED`, если отключение не
  подтверждено. Это подтверждение электрического сигнала, не движения механизма.
- `OTA_CHUNK6`: 6 байт payload без индекса (v2.3.1+), `OTA_CHUNK` — 5 байт.

### ACK (CTRL -> HMI)
`seq, kind, ok, err_code, data[4]`.

`kind`: `0x01 ACK`, `0x02 PONG`, `0x03 SNAPSHOT_END`, `0x04 CONFIG`,
`0x05 LOG_END`, `0x06 RECIPE`, `0x07 STORAGE`, `0x08 PARAM`, `0x09 PROFILE`,
`0x0A PID`, `0x0B AUTOTUNE`, `0x0C OTA`, `0x0D MODE_SETTINGS`, `0x0E VERSION`.
SNAPSHOT_END data: `heap_kb_u16, elapsed_lo_u16`. CONFIG data:
`proto_major, proto_minor, proto_patch, tlm_frames`.
Панель проверяет совпадение `seq`, ожидаемый `kind` и длину ACK (8 байт для
ответов с data[4]); чужой ACK не принимается за ответ команды.

### Повторы и сериализация

Команды из CAN и резервного Wi‑Fi обрабатываются одним сериализованным
обработчиком. Повтор — полное совпадение `can_hmi_cmd_t` в окне 5 с; повторный
запрос получает сохранённый ACK без повторного выполнения. ACK логов и рецептов
не перезаписывают ACK последней команды. Актуальный список команд и кодов
ошибок — `can_hmi_proto.h` (`CAN_HMI_ERR_*`).

## 6. Резервный Wi‑Fi канал

- TCP-сервер контроллера на порту `3333`, HMI — клиент. Адрес задаётся в меню
  панели **Wi‑Fi / Ethernet → «АДРЕС КОНТРОЛЛЕРА»**, сохраняется в NVS
  `hmi_link`; по умолчанию пуст (резерв выключен).
- Кадры `AWH2`: `magic "AWH2" | payload_len u16 LE | payload | CRC16 u16 LE`
  (CRC-16/CCITT-FALSE по payload), максимум 2047 байт. Приём старых `AWH1`
  сохранён для смешанного обновления; новые кадры кодируются только как AWH2.
- Payload: зеркало CAN-кадра `{0xA5, id_lo, id_hi, data[8]}`, `POLL {0x51, seq}`,
  `LOG_POLL {0x52, seq, acked}`, результат операции
  `{0x53, op, status, detail, value[4]}` (`op=1` рецепт, `op=2` OTA) и
  `PING/PONG` с 32-битным nonce.
- Рецепт (`RCP1`) и OTA по Wi‑Fi подтверждаются ответом `RESULT`: панель ждёт
  статус/фактически записанное смещение. Молчание/несовпадение смещения —
  ошибка, а не успешное завершение.
- Сервер закрывает неактивный сокет через 10 с; передача сериализована,
  приёмный парсер и буферы вынесены вне стека задачи (PSRAM), CAN и Wi‑Fi имеют
  независимые состояния связи и накопители телеметрии на панели.

## 7. Безопасность

- Любая команда HMI проходит через проверки контроллера: `safety_gate`,
  `ctrl_safety`, E-STOP, bench mode, оборудование; HMI не обходит safety-логику.
- HMI не снимает E-STOP/bench; `SAFETY_RESET` не проходит при нажатом E-STOP.
- При потере CAN контроллер продолжает автономную безопасную работу; панель
  показывает раздельные состояния CAN/Wi‑Fi, источник, задержку и возраст
  данных. При недостоверном уровне/ошибке I²C MCP23017 выходы блокируются.
- CAN имеет аппаратный CRC кадра; приложение дополнительно использует `seq`,
  проверку полного запроса и ACK. Резервный Wi‑Fi передаёт payload с CRC16, но
  не является аутентифицированным каналом: используйте доверенную локальную
  сеть, не публикуйте порт 3333 в интернет.

## 8. Исходники

- Протокол CAN: `protocol/can_hmi/can_hmi_proto.h`
- Протокол Wi‑Fi: `protocol/wifi_hmi/wifi_hmi_proto.h`
- Контроллер: `main/can_hmi.c`, `main/net/wifi_reserve.c`, `main/net/wifi_prov.c`
- HMI: `firmware_hmi_project/main/hmi_can.c`, `hmi_wifi_reserve.c`, `hmi_wifi.c`
- Конфиг контроллера: `main/Kconfig.projbuild` (`HMI_CAN_*`)
- Конфиг HMI: `firmware_hmi_project/main/hmi_proto.h`
