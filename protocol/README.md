# Общий протокол CAN HMI (`protocol/`)

Единственный источник истины для бинарного CAN-протокола между контроллером и HMI-панелью.
Используется обеими прошивками через ESP-IDF-компонент `can_hmi`:

```cmake
# в корневом CMakeLists.txt каждого проекта, ДО project()
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../protocol/can_hmi")
```

Для контроллера это `"../protocol/can_hmi"`, для `firmware_hmi_project` —
`"../../protocol/can_hmi"`. В обоих проектах используется один приём:
добавить `EXTRA_COMPONENT_DIRS` с путём к `protocol/can_hmi` и указать
`can_hmi` в `REQUIRES` компонента `main`.

## Транспорт

- ESP32 TWAI (classic CAN 2.0A), стандартные 11-битные ID, DLC=8
- Скорость по умолчанию: 500 kbit/s (настраивается 250/500/1000)
- HMI — master приложения (POLL/CMD), контроллер отвечает

## CAN IDs

| ID | Направление | Назначение |
|---:|---|---|
| 0x100 | HMI->CTRL | CMD |
| 0x101 | HMI->CTRL | POLL |
| 0x180..0x186 | CTRL->HMI | TLM_A..TLM_G |
| 0x18F | CTRL->HMI | ACK/PONG/SNAPSHOT_END/CONFIG |

## Формат кадра

```
Стандартный CAN-кадр: 11-битный ID + 8 байтов данных. Многобайтовые значения — little-endian.
```

- `LEN` — длина `PAYLOAD` (0..512).
- `SEQ` — счётчик запроса, увеличивается master (HMI).
- `NODE`: `0x10` контроллер, `0x20` HMI.
- `TYPE`:
  - `0x01 POLL`, `0x81 TELEMETRY`;
  - `0x02 CMD`, `0x82 ACK`;
  - `0x03 GET_CONFIG`, `0x83 CONFIG`;
  - `0x04 PING`, `0x84 PONG`.
- CRC-16/CCITT-FALSE, poly `0x1021`, init `0xFFFF`, без отражения и XOR-выхода.
  CRC считается от `LEN_LO` до конца `PAYLOAD`.

## Правила шины

- Master — только HMI. Контроллер отвечает **только** на запросы.
- Скорость шины: `500 kbit/s` (CAN/TWAI); UART-скорости `115200 8N1` и
  fallback `57600` к этому протоколу не относятся.
- `POLL` каждые `200 мс` (`HMI_POLL_MS`), timeout ответа `100 мс`, 2 повтора,
  `TX_GAP 2000 мкс`.
- Потеря связи: 3 пропущенных ответа = 0.6 с → HMI показывает «НЕТ СВЯЗИ».
- HMI не выполняет safety-логику и не обходит `safety_gate`; E-STOP остаётся
  на контроллере (GPIO7).

## Версия

`VERSION.json` в корне репозитория — источник версий. После его изменения:

```bash
python3 protocol/tools/gen_protocol_version.py
python3 firmware_hmi/tools/gen_ui.py
```

Сгенерированный `protocol/generated/protocol_version.h` коммитится в репозиторий.
