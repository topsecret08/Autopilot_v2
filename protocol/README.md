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
| 0x188..0x189 | CTRL->HMI | TLM_H/TLM_I: весы, фракция, ZMPT (опционально) |
| 0x18F | CTRL->HMI | ACK/PONG/SNAPSHOT_END/CONFIG |

## Формат кадра

Каждый кадр — standard 11-bit CAN, ровно 8 байт данных, многобайтовые
значения little-endian:

- `byte0` — `seq` (у POLL/CMD/ACK; ответ несёт тот же seq);
- `byte1` — код команды (CMD) или тип ACK;
- `byte2..7` — параметры команды либо поля телеметрии/ACK.

CRC внутри 8-байтовых CAN-кадров нет: целостность обеспечивает CAN.
CRC-16/CCITT-FALSE используется только в заголовке рецепта `RCP1` и в
кадрах резервного Wi-Fi-канала (`AWH1`).

## Правила шины

- Master — только HMI. Контроллер отвечает **только** на запросы.
- Скорость шины: `500 kbit/s` (CAN/TWAI); UART-скорости `115200 8N1` и
  fallback `57600` к этому протоколу не относятся.
- `POLL` каждые `200 мс` (`HMI_POLL_MS`), timeout ответа `150 мс`
  (`HMI_REPLY_TIMEOUT_MS`). Команды: ACK по CAN, при молчании — fallback
  на резервный Wi-Fi-канал.
- Потеря связи: 3 пропущенных снапшота = 0.6 с → HMI показывает «НЕТ СВЯЗИ».
- HMI не выполняет safety-логику и не обходит `safety_gate`; E-STOP остаётся
  на контроллере (GPIO7).

## Версия

`VERSION.json` в корне репозитория — источник версий. После его изменения:

```bash
python3 protocol/tools/gen_protocol_version.py
python3 firmware_hmi/tools/gen_ui.py
```

Сгенерированный `protocol/generated/protocol_version.h` коммитится в репозиторий.
