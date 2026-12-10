# Пользовательские экраны HMI (конструктор)

Редактор на ПК: `tools/hmi_designer/` (локальное веб-приложение, без установки).
Схемы и картинки лежат в репозитории: `sdcard_src/layouts/<имя>/` и попадают
на TF-карту через `generate_sdcard.py` (или кнопкой «Экспорт на карту»).

## 1. Где хранится

```
sdcard_src/layouts/<имя>/
  layout.json        # экран
  assets/            # PNG-слои (SVG растеризуется при экспорте)
    cube.png
    column.png
    ...
```

На панели: `/sdcard/layouts/<имя>/layout.json` + `assets/`.
Если SD не смонтирована или файла нет — HMI показывает штатный дашборд.

Раскладки по режимам и `index.json`:

```
sdcard_src/layouts/
  index.json          # {"version":1,"modes":{"0":"my_distill","1":"my_rectify"}}
  my_distill/layout.json
  my_rectify/layout.json
```

Конструктор держит 8 вкладок (по режимам), каждая сохраняется в свой файл
`<проект>_<режим>/layout.json`; «Сохранить все» пишет их и `index.json`.
HMI при старте берёт схему режима из NVS `ui/screen_<mode>`; если там пусто —
из `layouts/index.json`. Без SD — штатный дашборд.

## 2. Файл `layout.json`

```json
{
  "version": 1,
  "name": "distill_my",
  "canvas": { "w": 800, "h": 480, "bg": "#0B1118" },
  "layers": [
    { "id": "bg1", "type": "image", "asset": "assets/cube.png",
      "x": 40, "y": 140, "w": 320, "h": 240, "rot": 0, "opacity": 100 },

    { "id": "s1", "type": "sensor", "sensor": "tc", "format": "%.1f °C",
      "label": "T куба", "x": 380, "y": 150, "w": 160, "h": 48, "rot": 0,
      "font": 24, "color": "#FFFFFF", "align": "center" },

    { "id": "st1", "type": "status", "source": "link",
      "on_text": "СВЯЗЬ ЕСТЬ", "off_text": "НЕТ СВЯЗИ",
      "on_color": "#22C55E", "off_color": "#F97316",
      "x": 600, "y": 12, "w": 180, "h": 36, "rot": 0, "font": 14 },

    { "id": "b1", "type": "button", "action": "power", "value": 60,
      "text": "МОЩНОСТЬ 60%", "x": 380, "y": 300, "w": 180, "h": 56, "rot": 0,
      "color": "#1E90FF", "text_color": "#FFFFFF", "font": 18, "radius": 12 },

    { "id": "a1", "type": "actuator", "channel": 3,
      "name": "Клапан голов", "confirm": true,
      "x": 380, "y": 370, "w": 180, "h": 56, "rot": 0,
      "color": "#26313F", "text_color": "#FFFFFF", "font": 16, "radius": 12 },

    { "id": "t1", "type": "text", "text": "Дистилляция", "font": 16,
      "color": "#8FA3BF", "x": 40, "y": 40, "w": 240, "h": 28, "rot": 0 }
  ]
}
```

Координаты и размеры — в пикселях холста 800×480. `rot` — градусы
(−180…180). `opacity` — 0…100. Слои рисуются в порядке массива (первый —
нижний).

### Типы слоёв

| type | Назначение | Обязательные поля |
|---|---|---|
| `image` | корпус/колонна/трубки/фон | `asset`, `x/y/w/h` |
| `sensor` | значение датчика | `sensor`, `format` |
| `status` | состояние (связь/работа/E-STOP/аварии) | `source`, `on_text/off_text` |
| `button` | команда/уставка | `action`, `text` |
| `actuator` | проверка исполнителя с подтверждением | `channel`, `name` |
| `text` | подпись | `text` |
| `rect` | панель/рамка | `color` |

Общие поля внешнего вида (необязательные):
`shape` (`rounded` | `rect` | `pill` | `circle`), `radius`, `bg_opacity` 0…100,
`text_opacity` 0…100. Для кнопок/исполнителей можно добавить индикацию прямо
на кнопке: `bind_kind` (`sensor` | `status`), `bind_id`, `bind_format`,
`bind_on`/`bind_off` (для статуса). Тогда сверху подпись `text`, снизу —
живое значение.

### Датчики (`sensor`)

`tc` T куба, `ts` уставка, `m` доп. температура, `p` мощность %, `lv` уровень %,
`stg` стадия (текстом), `heads/body/tails` мл, `flow` л/мин, `baro` мбар,
`pt506_bar` давление ПВК, `elapsed` наработка, `frac` фракция,
`link` связь, `run`, `pause`, `estop`, `alarm_count` счётчик аварий.

`format` — printf-строка; для `stg`/`frac` — `%s`. По умолчанию:
`%.1f °C`, `%.0f %%`, `%lu мл`.

### Статусы (`source`)

`link` (есть/нет), `run` (работа/останов), `pause`, `estop`, `alarm_count`
(`on_text` = «Аварий: {n}»).

### Действия кнопок (`action`)

| action | Параметры | CAN-команда |
|---|---|---|
| `start` | — | `{"cmd":"start","mode":"..."}` |
| `stop` | — | `{"cmd":"stop"}` |
| `power` | `value` 0…100 | `{"cmd":"power","value":N}` |
| `setpoint` | `mode`, `field`, `value` | `{"cmd":"mode_settings_set","mode":M,"field":F,"value":V}` |
| `mode` | `mode` | переключение режима на HMI |
| `screen` | `target` | открыть экран HMI или другую схему |

`screen.target`: `gen:<id>` (например `gen:dash_beer`) — встроенный экран,
`layout:<имя>` — другая схема. Без префикса трактуется как имя схемы.

Поля уставок (`setpoint.field`): 0 мощность, 1 отбор мл/мин, 2 T куба,
3 T колонны, 4 ΔT, 5 стабилизация, 8 тело, 9 конец, 10 автопереход.

### Исполнители (`actuator`)

`channel` 0…21 — тот же список, что «Оборудование» на HMI (ТЭНы, клапаны,
насосы, дозатор). `confirm: true` — перед тестом показывается подтверждение;
тест идёт 3 с через `CAN_HMI_CMD_ACTUATOR_TEST (0x28)`.

## 3. Редактор

`tools/hmi_designer/`:
- палитра блоков слева, холст 800×480 в центре, свойства справа;
- перетаскивание, изменение размера, поворот;
- свойства — выбором из списков (датчик/действие/исполнитель), без кода;
- импорт PNG/SVG (SVG растеризуется в PNG при экспорте);
- «Сохранить» — `layout.json` в `sdcard_src/layouts/<имя>/`;
- «Экспорт на карту» — копирование в смонтированную SD (если есть).

Запуск:
```
python tools/hmi_designer/serve.py
```
Открывается браузер на `http://127.0.0.1:8765/`.

## 4. Как это работает на HMI

- LVGL FS: буква `S` → `/sdcard`, PNG-декодер, кэш 6 картинок (PSRAM).
- `ui_custom_layout.c` рендерит `layout.json`:
  - `image` — PNG с карты, размер/поворот как в редакторе;
  - `sensor` — значение из телеметрии, обновление раз в секунду (подпись —
    отдельным блоком `text` или полем `label`);
  - `status` — включён/выключен по `link/run/pause/estop/alarm_count`;
  - `button` — CAN-команда (`start`, `stop`, `power`, `mode_settings_set`,
    выбор режима, открытие другой схемы);
  - `actuator` — подтверждение и `actuator_test` на 3 с;
  - поворот — стилем transform (слой целиком, вместе с содержимым).
- Выбор экрана: «Настройка режима → ЭКРАН», NVS `ui/screen_<mode>`.
  Открывается при старте и по кнопке «Дашборд»; если SD нет или схемы нет —
  штатный дашборд. В шторке — «Моя схема».
