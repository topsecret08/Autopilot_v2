# Пользовательские экраны HMI (конструктор)

Редактор на ПК: `tools/hmi_designer/` (локальное веб-приложение, без установки).
Схемы и картинки лежат в репозитории: `sdcard_src/layouts/<имя>/` и попадают
на TF-карту через `generate_sdcard.py` (или кнопкой «На карту» / «Проект →
Опубликовать все»).

## 1. Где хранится

```
sdcard_src/layouts/<имя>/
  layout.json        # экран
  assets/            # PNG-слои (SVG растеризуется при сохранении)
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
`<проект>_<режим>/layout.json`; «Все» пишет их и `index.json`.
HMI при старте берёт схему режима из NVS `ui/screen_<mode>`; если там пусто —
из `layouts/index.json`. Без SD — штатный дашборд.

Бэкапы: перед перезаписью/удалением старый `layout.json` копируется в
`sdcard_src/layout_backups/<имя>/<время>.json` (хранятся последние 10).
На карту при публикации старый каталог уходит в `<диск>:\.hmi_backup\`.

## 2. Файл `layout.json`

Текущая версия — **2**; схемы версии 1 читаются и обновляются автоматически
(`version:2`, `canvas.safe`, `text_opacity`).

```json
{
  "version": 2,
  "name": "distill_my",
  "canvas": { "w": 800, "h": 480, "bg": "#0B1118", "safe": false },
  "layers": [
    { "id": "bg1", "type": "image", "asset": "assets/cube.png",
      "x": 40, "y": 140, "w": 320, "h": 240, "rot": 0, "opacity": 100 },

    { "id": "s1", "type": "sensor", "sensor": "tc", "format": "%.1f °C",
      "label": "T куба", "x": 380, "y": 150, "w": 160, "h": 48, "rot": 0,
      "font": 24, "color": "#FFFFFF", "align": "center",
      "warn_above": 90, "warn_color": "#F59E0B",
      "alarm_above": 100, "alarm_color": "#EF4444" },

    { "id": "st1", "type": "status", "source": "link",
      "on_text": "СВЯЗЬ ЕСТЬ", "off_text": "НЕТ СВЯЗИ",
      "on_color": "#22C55E", "off_color": "#F97316",
      "x": 600, "y": 12, "w": 180, "h": 36, "rot": 0, "font": 14 },

    { "id": "b1", "type": "button", "action": "power", "value": 60,
      "text": "МОЩНОСТЬ 60%", "confirm": true,
      "x": 380, "y": 300, "w": 180, "h": 56, "rot": 0,
      "color": "#1E90FF", "text_color": "#FFFFFF", "font": 18, "radius": 12 },

    { "id": "bar1", "type": "bar", "sensor": "lv", "min": 0, "max": 100,
      "label": "Уровень", "show_value": true,
      "x": 380, "y": 380, "w": 200, "h": 34 },

    { "id": "t1", "type": "text", "text": "Дистилляция", "font": 16,
      "color": "#8FA3BF", "x": 40, "y": 40, "w": 240, "h": 28, "rot": 0 }
  ]
}
```

Координаты и размеры — в пикселях холста 800×480. `rot` — градусы
(−180…180). `opacity` — 0…100. Слои рисуются в порядке массива (первый —
нижний). `hidden` скрывает слой и в редакторе, и на панели.

Общие необязательные поля: `name` (имя в списке слоёв), `group` (группа),
`border_width`/`border_color` для панели.

### Типы слоёв

| type | Назначение | Обязательные поля |
|---|---|---|
| `image` | корпус/колонна/трубки/фон | `asset`, `x/y/w/h` |
| `sensor` | значение датчика | `sensor`, `format` |
| `status` | состояние (связь/работа/E-STOP/аварии) | `source`, `on_text/off_text` |
| `button` | команда/уставка | `action`, `text` |
| `actuator` | проверка исполнителя с подтверждением | `channel`, `name` |
| `bar` | шкала/прогресс датчика | `sensor`, `min`, `max` |
| `chart` | график истории датчика | `sensor`, `min`, `max`, `points` |
| `slider` | слайдер мощности/уставки | `action`, `min`, `max`, `value` |
| `input` | поле ввода с клавиатурой | `action`, `min`, `max`, `value` |
| `alarm` | баннер аварий | `text`, `normal_text` |
| `text` | подпись | `text` |
| `rect` | панель/рамка | `color` |

Общие поля внешнего вида: `shape` (`rounded` | `rect` | `pill` | `circle`),
`radius`, `bg_opacity` 0…100, `text_opacity` 0…100. Для кнопок/исполнителей
можно добавить индикацию прямо на кнопке: `bind_kind` (`sensor` | `status`),
`bind_id`, `bind_format`, `bind_on`/`bind_off` (для статуса). Тогда сверху
подпись `text`, снизу — живое значение.

Шрифты — только встроенные размеры `12, 14, 16, 18, 20, 24, 28, 32`.
Редактор предлагает именно их; промежуточное значение панель округлит.

### Пороги и условия

Любой `sensor`, `bar` и `chart` понимает:

- `warn_above` / `alarm_above` — верхние пороги;
- `warn_below` / `alarm_below` — нижние пороги;
- `warn_color` (по умолчанию `#F59E0B`), `alarm_color` (`#EF4444`).

Условие показа есть у любого слоя:

```json
"show_if": { "kind": "status", "id": "run", "on": true }
"show_if": { "kind": "sensor", "id": "tc", "op": ">", "value": 90 }
```

`op`: `>`, `<`, `>=`, `<=`. Условие проверяется раз в секунду.

### Датчики (`sensor`)

`tc` T куба, `ts` уставка, `m` доп. температура, `p` мощность %, `lv` уровень %,
`stg` стадия (текстом), `heads/body/tails` мл, `flow` л/мин, `baro` мбар,
`pt506_bar` давление ПВК, `elapsed` наработка, `frac` фракция,
`alarm_count` счётчик аварий.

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
| `actuator_test` | `channel`, `ms` | `{"cmd":"actuator_test","channel":N,"ms":3000}` |
| `safety_reset` | — | `{"cmd":"safety_reset"}` |
| `overflow_reset` | — | `{"cmd":"overflow_reset"}` |
| `boost_start/stop` | — | `{"cmd":"boost","action":"start|stop"}` |
| `pid_autotune_start/stop` | — | `{"cmd":"pid_autotune_start|stop"}` |
| `reset_mode` | `mode` | `{"cmd":"mode_settings_reset","mode":M}` |
| `back` | — | возврат на предыдущий экран |

`screen.target`: `gen:<id>` (например `gen:dash_beer`) — встроенный экран,
`layout:<имя>` — другая схема. Без префикса трактуется как имя схемы.

`confirm: true` у кнопки/слайдера/поля ввода показывает подтверждение перед
отправкой команды. `actuator` подтверждается отдельно.

Поля уставок (`setpoint.field`): 0 мощность, 1 отбор мл/мин, 2 T куба,
3 T колонны, 4 ΔT, 5 стабилизация, 8 тело, 9 конец, 10 автопереход.

### Исполнители (`actuator`)

`channel` 0…21 — тот же список, что «Оборудование» на HMI (ТЭНы, клапаны,
насосы, дозатор). `confirm: true` — перед тестом показывается подтверждение;
тест идёт 3 с через `CAN_HMI_CMD_ACTUATOR_TEST (0x28)`.

## 3. Редактор

`tools/hmi_designer/`:

- палитра блоков слева, холст 800×480 с линейками, свойства справа;
- перетаскивание, изменение размера, поворот, привязка к сетке и умные
  направляющие (края/центры других слоёв и холста);
- мультивыделение (Shift+клик, рамка), выравнивание по краям/центрам,
  равные промежутки, одинаковая ширина/высота;
- слои: переименование, группы, перетаскивание порядка, скрытие/закрепление;
- свойства — выбором из списков (датчик/действие/исполнитель), без кода;
- пороги и раскраска, условия показа, шкалы, графики, слайдеры, поля ввода,
  баннеры аварий;
- импорт PNG/SVG (SVG растеризуется в PNG при сохранении);
- режим «Просмотр» с имитацией телеметрии и откликом кнопок;
- «Проверка» — ошибки/предупреждения до сохранения (те же правила на сервере);
- шаблоны «Дистилляция» и «Пивоварня», копирование режима, ZIP-экспорт/импорт;
- автосохранение в браузере и восстановление после закрытия;
- «Сохранить» — `layout.json` в `sdcard_src/layouts/<имя>/`;
- «На карту» — текущая схема; «Проект → Опубликовать все» — все режимы +
  `index.json` на смонтированную SD; «Сделать экраном режима» привязывает
  открытую схему к текущему режиму в `index.json`.

Запуск:

```
python tools/hmi_designer/serve.py
```

Открывается браузер на `http://127.0.0.1:8765/`. Сервер слушает только
127.0.0.1, POST принимает только `application/json` и локальный `Origin`
(защита от CSRF), запись атомарная (`.tmp` → `replace`).

API: `GET /api/layouts`, `/api/index`, `/api/layout?name=`, `/api/screens`,
`/api/zip?names=`, `GET /api/info`; `POST /api/save`, `/api/validate`,
`/api/export`, `/api/export_all`, `/api/save_index`, `/api/delete`,
`/api/import_zip`.

## 4. Как это работает на HMI

- LVGL FS: буква `S` → `/sdcard`, PNG-декодер, кэш 6 картинок (PSRAM).
- `ui_custom_layout.c` рендерит `layout.json`:
  - `image` — PNG с карты, размер/поворот как в редакторе;
  - `sensor` — значение из телеметрии, обновление раз в секунду (подпись —
    отдельным блоком `text` или полем `label`), пороговая раскраска;
  - `status` — включён/выключен по `link/run/pause/estop/alarm_count`;
  - `button` — CAN-команда (`start`, `stop`, `power`, `mode_settings_set`,
    сбросы, разгон, PID-автотюн, выбор режима, открытие схемы);
  - `actuator` — подтверждение и `actuator_test` на 3 с;
  - `bar` — шкала со значением и порогами;
  - `chart` — график последних `points` значений (10…120);
  - `slider` — мощность/уставка, отправка при отпускании;
  - `input` — числовая клавиатура и отправка уставки;
  - `alarm` — фон/текст по числу аварий;
  - `show_if` — скрытие/показ слоя по статусу или датчику;
  - поворот — стилем transform (слой целиком, вместе с содержимым).
- Выбор экрана: «Настройка режима → ЭКРАН», NVS `ui/screen_<mode>`.
  Открывается при старте и по кнопке «Дашборд»; если SD нет или схемы нет —
  штатный дашборд. В шторке — «Моя схема».

## 5. Проверка

```
python -m unittest tools.tests.test_hmi_designer -v
python -m pytest tools/e2e/test_hmi_designer.py -q
```

Юнит-тесты проверяют схему, path-traversal, CSRF, бэкапы, ZIP и index;
E2E — загрузку редактора, новые виджеты, сохранение, мультивыделение,
предпросмотр, валидатор, шаблон и автосохранение.
