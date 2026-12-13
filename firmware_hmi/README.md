# HMI панель Autopilot (800×480)

Вынесенная HMI на **Waveshare ESP32-S3-Touch-LCD-7**. Контроллер остаётся источником управления, PID, safety и E-STOP; HMI — master CAN-шины, отображает телеметрию и отправляет команды по whitelist.

## Связь CAN (актуально)

| Параметр | Значение |
|---|---|
| Интерфейс | CAN 2.0A / TWAI, onboard TJA1051 |
| Скорость | 500 kbps, 11-bit standard ID, DLC=8, LE |
| Протокол | `CAN_HMI` v2.3.4 (`protocol/can_hmi/can_hmi_proto.h`) |
| Роль | HMI = master, контроллер = slave/IO-CAN node |
| Poll | `HMI_POLL_MS=200` (5 Гц) |
| Потеря связи | по таймауту/статистике link в `hmi_can` → `link=false` на UI |

### CAN ID

| ID | Направление | Назначение |
|---:|---|---|
| `0x100` | HMI → CTRL | CMD |
| `0x101` | HMI → CTRL | POLL |
| `0x102` | HMI → CTRL | LOG_POLL |
| `0x103` | HMI → CTRL | RECIPE chunk |
| `0x180..0x186` | CTRL → HMI | TLM_A..G |
| `0x187` | CTRL → HMI | LOG |
| `0x18F` | CTRL → HMI | ACK |

Команды CMD: `START/STOP/PAUSE/POWER/SAFETY_RESET/PING/GET_CONFIG/SET_PARAM`.  
`SET_PARAM` payload: `p0=param_id`, `p1..p2=int16 value_x100 LE`. Текущие param ID: `T_FIX`, `OPEN_S`, `CLOSE_S`.

## Структура

```text
firmware_hmi/                 # UI-исходники, генератор, дерево меню, превью
├── main/ui/
│   ├── ui_metrics.h
│   ├── ui_futuristic.h/.c    # шапка, часы, ?/fx, popup ручного ввода
│   ├── ui_screen_home.c
│   ├── ui_screen_menu.c
│   ├── ui_screen_rectification.c
│   ├── ui_screens_modes.c
│   ├── ui_generated.c/.h     # генерируется, не редактировать вручную
│   ├── ui_fonts.h
│   └── fonts/cyr_*.c
├── tools/
│   ├── make_menu_tree.py
│   ├── gen_ui.py
│   ├── gen_fonts.sh
│   └── sync_project.sh
├── ui_tree/menu_tree.json
└── preview/

firmware_hmi_project/         # ESP-IDF проект Waveshare ESP32-S3-Touch-LCD-7
├── CMakeLists.txt
├── sdkconfig.defaults
├── components/waveshare_rgb_lcd_port.c/.h
└── main/
    ├── main.c
    ├── hmi_can.h/.c          # TWAI master, poll/cmd/log/recipe
    ├── hmi_proto.h/.c        # устаревшие/вспомогательные определения, см. protocol/can_hmi
    ├── hmi_telemetry.h/.c
    ├── hmi_storage.c/.h      # TF-карта HMI, логи/контент
    └── ui/                   # синхронизированная копия UI
```

## Ручной ввод параметров (HMI UI)

Изменяемые параметры в режимах вводятся тапом по значению: открывается popup с `+/-` по **последнему разряду** (шаг `10^-decimals`), `OK/Отмена`.  
На экране ректификации подключены: `T ФИКСАЦИИ`, `ВРЕМЯ ОТКРЫТ`, `ВРЕМЯ ЗАКРЫТ` → CAN `SET_PARAM`.

## Сборка

Требуется ESP-IDF 5.3.x (локально проверено на v5.3.2).

```powershell
$env:PYTHONUTF8 = "1"
$env:IDF_TOOLS_PATH = "C:\Espressif"
Set-ExecutionPolicy -Scope Process Bypass
. C:\Espressif\v5.3.2\esp-idf\export.ps1

cd firmware_hmi_project
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

## Кириллические шрифты

Встроенные `lv_font_montserrat_*` используются для `LV_SYMBOL_*`; русскоязычный текст — `cyr_12..cyr_32`.

```bash
bash firmware_hmi/tools/gen_fonts.sh
```

## Генерация UI

```bash
python3 firmware_hmi/tools/make_menu_tree.py
python3 firmware_hmi/tools/gen_ui.py            # пишет в firmware_hmi_project/main/ui
python3 firmware_hmi/tools/check_ui_coverage.py # каждый экран дерева имеет рендер
```

`ui_generated.c/h` генерируются полностью и не редактируются вручную.
По умолчанию генератор пишет в рабочее дерево `firmware_hmi_project/main/ui`
(аргумент `--out DIR` переопределяет каталог). Все экраны, кроме справки и
калькуляторов, рисует `ui_gen_content.c` по id и реальным данным
(телеметрия/CAN/SD/NVS); заглушек в дереве нет. `sync_project.sh` — легаси,
не запускать: он копирует устаревшие файлы и затрёт `ui_futuristic.*`.

## Железо / ограничения

- RGB 800×480, GT911, CH422G; не портировать PWM `GPIO41/47/48` (RGB-линии Waveshare).
- CAN: TX=GPIO19, RX=GPIO20, TWAI, onboard TJA1051, 500 kbps.
- TF-карта HMI: SDSPI через Waveshare слот; CS = CH422G `EXIO4` (active low). Текущий workaround в `hmi_storage.c`: EXIO4 удерживается низким, SDSPI `gpio_cs=GPIO_NUM_NC`. Требует проверки на железе.
- Контроллер SD отключён; контент/help/lessons/tests/recipes/logs/DB должны жить на HMI TF (миграция продолжается).

## Проверка перед железом

- [ ] CAN 500kbps, 11-bit std, DLC=8, ID 0x100..0x103/0x180..0x18F.
- [ ] `HMI_POLL_MS=200`, потеря связи отображается как `НЕТ СВЯЗИ`.
- [ ] RGB 800×480, GT911 без инверсии осей, кириллица на экранах.
- [ ] Popup ручного ввода: тап → `+/-` по последнему разряду → `OK` отправляет `SET_PARAM`.
- [ ] E-STOP/safety видны при потере связи; HMI не снимает safety.
- [ ] TF-карта HMI: mount/read/write/log rotate на реальной плате.
