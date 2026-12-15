# Общий протокол HMI (`protocol/`)

Единственный источник истины для бинарного протокола между контроллером и HMI-панелью.
Используется обеими прошивками через ESP-IDF-компоненты `can_hmi` и `wifi_hmi`:

```cmake
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../protocol/can_hmi"
    "${CMAKE_CURRENT_LIST_DIR}/../protocol/wifi_hmi")
```

Для контроллера пути идут от корня репозитория, для `firmware_hmi_project` — от
`firmware_hmi_project/` (см. `CMakeLists.txt` обоих проектов).

## Транспорт CAN

- ESP32 TWAI (classic CAN 2.0A), стандартные 11-битные ID, DLC=8.
- Скорость по умолчанию 500 kbit/s (настраивается 250/500/1000).
- HMI — master приложения (`POLL`/`CMD`), контроллер отвечает.
- `HMI_POLL_MS = 200`, `HMI_REPLY_TIMEOUT_MS = 150`, потеря 3 снимков = 0.6 с.

### CAN IDs

| ID | Направление | Назначение |
|---:|---|---|
| `0x100` | HMI→CTRL | CMD |
| `0x101` | HMI→CTRL | POLL (data[0]=seq) |
| `0x102` | HMI→CTRL | LOG_POLL (seq, acked) |
| `0x103` | HMI→CTRL | RECIPE chunk (seq, idx, flags, data[0..4]) |
| `0x180..0x186` | CTRL→HMI | TLM_A..TLM_G |
| `0x187` | CTRL→HMI | LOG |
| `0x188..0x189` | CTRL→HMI | TLM_H/TLM_I (весы, фракция, ZMPT) |
| `0x18F` | CTRL→HMI | ACK/PONG/SNAPSHOT_END/CONFIG и виды ACK ниже |

### Формат кадра

Каждый кадр — standard 11-bit CAN, ровно 8 байт, многобайтовые значения
little-endian. `data[0]` — `seq` в POLL/CMD/ACK/телеметрии; ответ несёт тот же
`seq`. Внутри 8-байтового CAN-кадра CRC нет (её даёт CAN); CRC-16/CCITT-FALSE
используется в заголовке рецепта `RCP1` и в кадрах резервного Wi‑Fi.

### Команды (`can_hmi_proto.h`)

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

- `START`: `p0` — числовой `process_type_t` (1…9). Неизвестный или нулевой код
  отклоняется с `CAN_HMI_ERR_MODE`; режим по умолчанию не подставляется. Запуск
  выполняет контроллер через `process_control_start()` и проверяет safety,
  E-STOP, занятость и оборудование.
- `ACTUATOR_TEST`: `p0` — канал 2…6 (SSR-клапаны голов/тела/хвостов, мешалка,
  насос охлаждения), `p1..p2` — длительность 100…3000 мс LE (`0` — выключить),
  `p3 = CAN_HMI_TEST_MARKER (0xA7)`. Запрос без маркера отклоняется. Работает
  только в сервисном режиме без активного процесса/нагрева/блокировок.
  Контроллер подтверждает уровень MCP23017 (не механическое движение) и
  автоматически снимает выход по тайм-ауту; при неподтверждённом отключении
  поднимает аварию `HMI_TEST_OFF_FAILED`.
- `POWER`: `p0.bit0=auto`, `p1..p2=power_x10 u16`.

### ACK

`seq, kind, ok, err_code, data[4]`:

`0x01 ACK`, `0x02 PONG`, `0x03 SNAPSHOT_END`, `0x04 CONFIG`, `0x05 LOG_END`,
`0x06 RECIPE`, `0x07 STORAGE`, `0x08 PARAM`, `0x09 PROFILE`, `0x0A PID`,
`0x0B AUTOTUNE`, `0x0C OTA`, `0x0D MODE_SETTINGS`, `0x0E VERSION`.
SNAPSHOT_END data: `heap_kb_u16, elapsed_lo_u16`. CONFIG data:
`proto_major, proto_minor, proto_patch, tlm_frames`.

Повтор команды определяется по полному совпадению `can_hmi_cmd_t` (seq, cmd,
p0..p5) в окне 5 секунд; повторный запрос получает сохранённый ACK без
повторного выполнения. HMI проверяет `seq`, ожидаемый `kind` и длину ACK.

## Резервный Wi‑Fi канал (`protocol/wifi_hmi`)

HMI подключается TCP-клиентом к контроллеру (порт `3333`, контроллер — сервер).
Адрес контроллера задаётся в меню панели **Wi‑Fi / Ethernet → «АДРЕС
КОНТРОЛЛЕРА»** (IP или имя, порт 1…65535) и хранится в NVS `hmi_link`; по
умолчанию адрес пустой и резерв отключён. `192.168.4.1` — собственный SoftAP
панели, а не адрес контроллера.

### Формат кадров

- **AWH2 (текущий):** `"AWH2" | payload_len (u16 LE) | payload | CRC16 (u16 LE)`,
  `payload_len <= 2047`, CRC-16/CCITT-FALSE по payload. Лишние байты после
  кадра отклоняются; длина проверяется до записи в буфер.
- **AWH1 (только чтение):** `"AWH1" | payload | CRC16` — поддержан для
  смешанного обновления; новые кадры всегда кодируются как AWH2.

### Мультиплексирование payload

| Payload | Назначение |
|---|---|
| `{0xA5, id_lo, id_hi, data[8]}` | зеркало CAN-кадра (телеметрия, ACK, лог) |
| `{0x51, seq}` | POLL по резерву |
| `{0x52, seq, acked}` | LOG_POLL по резерву |
| `{0x53, op, status, detail, value[4]}` | результат операции: `op=1` рецепт (detail=ошибка, value=apply), `op=2` OTA-чанк (value=записанное смещение) |
| `"PING"+nonce[4]` / `"PONG"+nonce[4]` | проверка канала с 32-битным номером запроса |

Рецепт и OTA по резерву подтверждаются контроллером: панель ждёт `RESULT` и
проверяет статус/смещение, а не считает успешной запись в сокет. Сокет с
idle-таймаутом 10 с на контроллере закрывается; CAN и Wi‑Fi имеют независимые
состояния связи и снимки телеметрии на панели.

## Версия

`VERSION.json` в корне репозитория — источник версий. После его изменения:

```bash
python3 protocol/tools/gen_protocol_version.py
python3 firmware_hmi/tools/gen_ui.py
```

Сгенерированный `protocol/generated/protocol_version.h` коммитится в репозиторий.
