# «Autopilot» HMI — состав архива

> **Исторический снимок** (2026-11-25). Актуальные структура и интерфейс:
> [`firmware_hmi/README.md`](../../firmware_hmi/README.md),
> [`docs/design/HMI_INTERFACE_RULES.md`](../design/HMI_INTERFACE_RULES.md),
> [`docs/user/FIRST_BOOT_HMI.md`](../user/FIRST_BOOT_HMI.md).

Дата: 2026-11-25 (обновлено после подтверждения скорости)

## Назначение

Полный комплект материалов по вынесенному HMI на CAN (TWAI) для Waveshare
ESP32-S3-Touch-LCD-7 (800×480): дерево меню (127 экранов), генератор LVGL,
кириллические шрифты, ESP-IDF проект панели и чек-лист первого запуска.

Рабочие параметры связи: **CAN 2.0A/TWAI 500 kbps**, 11-bit std, DLC=8, LE,
`POLL` каждые **200 мс** (`HMI_POLL_MS`), протокол `CAN_HMI v2.3.6`.

## Что внутри

### Документы

- `TZ_CAN_HMI.md` — архитектура, CAN кадры, команды, безопасность, приёмка.
- `TZ_GITHUB_MONOREPO.md` — структура монорепозитория, VERSION.json, CI, релизы.
- `UI_ADAPTATION_800x480.md` — план адаптации, гибридные масштабы, палитра.
- `docs/user/FIRST_BOOT_HMI.md` — чек-лист первого запуска (RGB, GT911, CAN, TF, safety).
- `Autopilot_chat_2026-11-24.txt`, `conversation.md` — сохранённая переписка.

### Генератор UI (`firmware_hmi/`)

- `ui_tree/menu_tree.json` — источник дерева экранов: 127 (31 меню, 96 экранов).
- `main/ui/ui_metrics.h` — масштабы 1.5 / 1.35 / 1.2.
- `main/ui/ui_futuristic.h/.c`, `ui_generated.h/.c` — прототип: шапка, часы,
  панели; `ui_generated.c` больше не содержит полный набор экранов.
- `main/ui/ui_screen_rectification.*`, `ui_screen_menu.*`, `ui_screens_modes.*` —
  ручные экраны прототипа.
- `main/ui/ui_fonts.h`, `main/ui/fonts/cyr_12…32.c` — кириллические шрифты
  DejaVu Sans.
- `tools/make_menu_tree.py`, `tools/gen_ui.py`, `tools/gen_fonts.sh`,
  `tools/sync_project.sh` — генерация и синхронизация в
  `firmware_hmi_project/main/ui/` (там же `ui_gen_content.c`).
- `preview/*.html` — HTML-превью; `preview/ten/*.png` — 10 PNG 800×480;
  `tools/make_more_previews.py`, `tools/render_ten_node.js` — рендер.

### ESP-IDF проект (`firmware_hmi_project/`)

- `CMakeLists.txt`, `sdkconfig.defaults` — ESP32-S3-N16R8, RGB 800×480, PSRAM, LVGL 8.4.
- `components/waveshare_rgb_lcd_port.c/.h` — RGB + GT911 + CH422G из примера Waveshare.
- `main/main.c` — инициализация дисплея/тача/LVGL, UI и CAN master.
- `protocol/can_hmi`, `protocol/wifi_hmi` — общие бинарные протоколы CAN (TLM_A..I/ACK/CMD) и резервного Wi‑Fi (AWH2).
- `main/hmi_can.h/.c` — TWAI CAN 500 kbps, POLL 200 мс, очередь CMD, статистика.
- `main/hmi_telemetry.h/.c` — JSON → `hmi_telemetry_t` → LVGL-экраны.
- `main/ui/*` — синхронизированная копия UI и шрифтов.
- `tests/test_proto.c`, `tests/run_test_proto.sh` — host-тест кадра и CRC.

## Быстрый старт

```bash
cd firmware_hmi
python3 tools/make_menu_tree.py
python3 tools/gen_ui.py
bash tools/gen_fonts.sh
bash tools/sync_project.sh
bash ../firmware_hmi_project/tests/run_test_proto.sh

cd ../firmware_hmi_project
idf.py set-target esp32s3
idf.py build
```

В `app_main()` уже установлено:

```c
ui_gen_init_overlays();
ui_gen_screen_create(UI_GEN_MAIN, on_menu_select);
hmi_can_init();
lv_timer_create(hmi_ui_tick_cb, HMI_POLL_MS, NULL);  // часы + телеметрия
```

## Проверки

- `tests/run_test_proto.sh` → `PROTO TEST OK` (кадр POLL и CRC `0x6E63`).
- `gcc -fsyntax-only` со заглушками LVGL для всех UI-файлов → `UI OK`.
- `python3 firmware_hmi/tools/check_ui_coverage.py` → 127 экранов, таблицы прошивки совпадают.
- Исправлены вызовы `lv_obj_set_height()` без аргумента-объекта.
- Аппаратная проверка — после приезда платы (см. `docs/user/FIRST_BOOT_HMI.md`).
