# Дерево экранов HMI

> Сгенерировано `python tools/gen_screen_tree.py` из
> `firmware_hmi/ui_tree/menu_tree.json` — источника истины для навигации HMI.
> Код экранов генерируется `tools/gen_ui.py` в `main/ui/ui_generated.c`.

- Разрешение: **800x480**, LVGL: **8.3.x**
- Всего экранов: **216** (меню: 56, листьев: 160)
- Максимальная глубина: **5** уровней от `main`
- Ручных экранов: **5**, остальные — сгенерированные меню и заглушки
- Реально достижимо из прошивки: **58** экранов из `menu_tree.json` (+ 6 ручных вне JSON), не подключено: **158**

## Навигация

- Вход: short press · Назад: hold 2s · Энкодер: да
- Кнопка «назад» ведёт к `parent` экрана; у `main` возврата нет.
- `help` и `calculators` — глобальные оверлеи из шапки, поэтому в списке
  детей `main` их нет.

## Фактическая навигация (что прошито сейчас)

Корень — `ui_screen_menu_create()`: сетка 4×2 из восьми плиток. Состав плиток
задан в `ui_screen_menu.c`, обработчик `on_menu_select()` в `main/main.c`
превращает плитку в экран.

```text
ГЛАВНОЕ МЕНЮ  (main, ручной · ui_screen_menu.c)
├── Управление → `work_rectification` (ui_screen_rectification.c)
├── Параметры (ui_screen_params.c)
├── Рецепты (ui_screen_recipes.c)
├── Профили (ui_screen_profiles.c)
├── PID (ui_screen_pid.c)
├── OTA (ui_screen_ota.c)
├── Сеть (ui_screen_net.c)
└── Режимы (ui_screen_modes.c)

Внутри «Режимы» (ui_screen_modes.c):
├── короткий тап по режиму → рабочий экран
│   ├── Дистилляция  → work_distillation   (генерируемый, 5 вкладок)
│   ├── Ректификация → work_rectification  (ручной, ui_screen_rectification.c)
│   ├── Пивоварня    → work_beer           (генерируемый)
│   ├── ПВК          → work_pvk            (генерируемый)
│   ├── НБК          → work_nbk            (генерируемый)
│   ├── Вакуум       → work_vacuum         (генерируемый)
│   ├── Двойная      → work_double         (генерируемый)
│   ├── Габриэль     → work_double         (алиас двойной перегонки)
│   └── Брожение     → work_fermentation   (генерируемый)
│       └── вкладки: dash_* · charts_* · journal_* · alarms_* · report_*
├── долгое нажатие по режиму → CAN {"cmd":"start","mode":"<id>"}
├── ПОДГОТОВКА  → preparation (ручной)
├── ДИАГНОСТИКА → diagnostics (ручной)
├── СИСТЕМА     → system      (ручной)
└── ← НАЗАД В ГЛАВНОЕ МЕНЮ → main

Шапка любого экрана (ui_fut_header):
├── «?»  → help         (меню, 4 статьи)
└── «fx» → calculators  (меню, 4 калькулятора)
```

## Расхождения кода и `menu_tree.json`

- **Корень другой.** В JSON у `main` четыре ветки (`modes`, `preparation`, `diagnostics`, `system`), в прошивке — восемь плиток. Ветки JSON открываются не с корня, а из «Режимов» (нижний ряд) и через плитку «Управление».
- **Узел `mode_*` пропускается.** Тап по режиму сразу открывает `work_*`, минуя `mode_*` с его `settings_*`/`params_*`/`equipment_*`/`limits_*`/`recipes_*`. Поэтому вся ветка настроек режима сейчас недостижима.
- **Дети ручных экранов не подключены.** У `preparation`, `diagnostics`, `system`, `work_rectification` есть дети в JSON (`prep_*`, `diag_*`, `sys_*`, `dash_rectification`…), но сами экраны — самостоятельные дашборды без навигации внутрь.
- **«Габриэль» есть только в коде.** Девятая плитка режима ведёт на `work_double`; отдельного узла в JSON нет.
- **У сгенерированных экранов нет обработчика «назад».** В футере написан «УДЕРЖАНИЕ 2 С — НАЗАД», но событие не заведено: вернуться можно только перезагрузкой. У ручных экранов кнопка «назад» работает.
- **Help/калькуляторы заменяют экран**, а не рисуются поверх: `gen_overlay_cb()` создаёт новый screen и удаляет старый.

Что не достижимо сейчас (158 экранов): `settings_*`, `params_*`, `equipment_*`, `limits_*`, `recipes_*`, `recipe_load_*`, `recipe_save_*`, `recipe_io_*` всех режимов; `mode_*`; дети `preparation`/`diagnostics`/`system`; `dash_rectification`…`report_rectification`.

## Проектное дерево (`menu_tree.json`)

### Обзор

```mermaid
flowchart TD
    MAIN["ГЛАВНОЕ МЕНЮ<br/><code>main</code>"]
    MAIN --> MODES["РЕЖИМЫ<br/><code>modes</code>"]
    MAIN --> PREPARATION["ПОДГОТОВКА<br/><code>preparation</code>"]
    MAIN --> DIAGNOSTICS["ДИАГНОСТИКА<br/><code>diagnostics</code>"]
    MAIN --> SYSTEM["СИСТЕМА<br/><code>system</code>"]
    MAIN -.оверлей.-> HELP["СПРАВКА<br/><code>help</code>"]
    MAIN -.оверлей.-> CALCULATORS["КАЛЬКУЛЯТОРЫ<br/><code>calculators</code>"]
```

| Ветка | Экранов | Меню | Листьев | Глубина |
|---|---:|---:|---:|---:|
| СПРАВКА (`help`) | 5 | 1 | 4 | 2 |
| КАЛЬКУЛЯТОРЫ (`calculators`) | 5 | 1 | 4 | 2 |
| РЕЖИМЫ (`modes`) | 121 | 33 | 88 | 5 |
| ПОДГОТОВКА (`preparation`) | 24 | 6 | 18 | 3 |
| ДИАГНОСТИКА (`diagnostics`) | 25 | 6 | 19 | 3 |
| СИСТЕМА (`system`) | 35 | 8 | 27 | 3 |

### Полное дерево

Обозначения: `← ручной экран` — отдельный C-файл, `· заглушка` —
сгенерированная карточка «ЗНАЧЕНИЕ / Данные появятся после подключения
телеметрии».

```text
ГЛАВНОЕ МЕНЮ `main`
├── РЕЖИМЫ `modes`
│   ├── ДИСТИЛЯЦИЯ `mode_distillation`
│   │   ├── Настройка режима `settings_distillation`
│   │   │   ├── Параметры процесса `params_distillation`  · заглушка
│   │   │   ├── Рецепты и профили `recipes_distillation`
│   │   │   │   ├── Загрузить рецепт `recipe_load_distillation`  · заглушка
│   │   │   │   ├── Сохранить рецепт `recipe_save_distillation`  · заглушка
│   │   │   │   └── Импорт / Экспорт `recipe_io_distillation`  · заглушка
│   │   │   ├── Оборудование и каналы `equipment_distillation`  · заглушка
│   │   │   └── Пределы и безопасность `limits_distillation`  · заглушка
│   │   └── Рабочий экран `work_distillation`
│   │       ├── Дашборд `dash_distillation`  · заглушка
│   │       ├── Графики `charts_distillation`  · заглушка
│   │       ├── Журнал режима `journal_distillation`  · заглушка
│   │       ├── Аварии / E-STOP `alarms_distillation`  · заглушка
│   │       └── Отчёт / Экспорт `report_distillation`  · заглушка
│   ├── РЕКТИФИКАЦИЯ `mode_rectification`
│   │   ├── Настройка режима `settings_rectification`
│   │   │   ├── Параметры процесса `params_rectification`  · заглушка
│   │   │   ├── Рецепты и профили `recipes_rectification`
│   │   │   │   ├── Загрузить рецепт `recipe_load_rectification`  · заглушка
│   │   │   │   ├── Сохранить рецепт `recipe_save_rectification`  · заглушка
│   │   │   │   └── Импорт / Экспорт `recipe_io_rectification`  · заглушка
│   │   │   ├── Оборудование и каналы `equipment_rectification`  · заглушка
│   │   │   └── Пределы и безопасность `limits_rectification`  · заглушка
│   │   └── Рабочий экран `work_rectification`  ← ручной экран
│   │       ├── Дашборд `dash_rectification`  · заглушка
│   │       ├── Графики `charts_rectification`  · заглушка
│   │       ├── Журнал режима `journal_rectification`  · заглушка
│   │       ├── Аварии / E-STOP `alarms_rectification`  · заглушка
│   │       └── Отчёт / Экспорт `report_rectification`  · заглушка
│   ├── ПИВОВАРНЯ `mode_beer`
│   │   ├── Настройка режима `settings_beer`
│   │   │   ├── Параметры процесса `params_beer`  · заглушка
│   │   │   ├── Рецепты и профили `recipes_beer`
│   │   │   │   ├── Загрузить рецепт `recipe_load_beer`  · заглушка
│   │   │   │   ├── Сохранить рецепт `recipe_save_beer`  · заглушка
│   │   │   │   └── Импорт / Экспорт `recipe_io_beer`  · заглушка
│   │   │   ├── Оборудование и каналы `equipment_beer`  · заглушка
│   │   │   └── Пределы и безопасность `limits_beer`  · заглушка
│   │   └── Рабочий экран `work_beer`
│   │       ├── Дашборд `dash_beer`  · заглушка
│   │       ├── Графики `charts_beer`  · заглушка
│   │       ├── Журнал режима `journal_beer`  · заглушка
│   │       ├── Аварии / E-STOP `alarms_beer`  · заглушка
│   │       └── Отчёт / Экспорт `report_beer`  · заглушка
│   ├── ПВК `mode_pvk`
│   │   ├── Настройка режима `settings_pvk`
│   │   │   ├── Параметры процесса `params_pvk`  · заглушка
│   │   │   ├── Рецепты и профили `recipes_pvk`
│   │   │   │   ├── Загрузить рецепт `recipe_load_pvk`  · заглушка
│   │   │   │   ├── Сохранить рецепт `recipe_save_pvk`  · заглушка
│   │   │   │   └── Импорт / Экспорт `recipe_io_pvk`  · заглушка
│   │   │   ├── Оборудование и каналы `equipment_pvk`  · заглушка
│   │   │   └── Пределы и безопасность `limits_pvk`  · заглушка
│   │   └── Рабочий экран `work_pvk`
│   │       ├── Дашборд `dash_pvk`  · заглушка
│   │       ├── Графики `charts_pvk`  · заглушка
│   │       ├── Журнал режима `journal_pvk`  · заглушка
│   │       ├── Аварии / E-STOP `alarms_pvk`  · заглушка
│   │       └── Отчёт / Экспорт `report_pvk`  · заглушка
│   ├── НБК `mode_nbk`
│   │   ├── Настройка режима `settings_nbk`
│   │   │   ├── Параметры процесса `params_nbk`  · заглушка
│   │   │   ├── Рецепты и профили `recipes_nbk`
│   │   │   │   ├── Загрузить рецепт `recipe_load_nbk`  · заглушка
│   │   │   │   ├── Сохранить рецепт `recipe_save_nbk`  · заглушка
│   │   │   │   └── Импорт / Экспорт `recipe_io_nbk`  · заглушка
│   │   │   ├── Оборудование и каналы `equipment_nbk`  · заглушка
│   │   │   └── Пределы и безопасность `limits_nbk`  · заглушка
│   │   └── Рабочий экран `work_nbk`
│   │       ├── Дашборд `dash_nbk`  · заглушка
│   │       ├── Графики `charts_nbk`  · заглушка
│   │       ├── Журнал режима `journal_nbk`  · заглушка
│   │       ├── Аварии / E-STOP `alarms_nbk`  · заглушка
│   │       └── Отчёт / Экспорт `report_nbk`  · заглушка
│   ├── ВАКУУМ `mode_vacuum`
│   │   ├── Настройка режима `settings_vacuum`
│   │   │   ├── Параметры процесса `params_vacuum`  · заглушка
│   │   │   ├── Рецепты и профили `recipes_vacuum`
│   │   │   │   ├── Загрузить рецепт `recipe_load_vacuum`  · заглушка
│   │   │   │   ├── Сохранить рецепт `recipe_save_vacuum`  · заглушка
│   │   │   │   └── Импорт / Экспорт `recipe_io_vacuum`  · заглушка
│   │   │   ├── Оборудование и каналы `equipment_vacuum`  · заглушка
│   │   │   └── Пределы и безопасность `limits_vacuum`  · заглушка
│   │   └── Рабочий экран `work_vacuum`
│   │       ├── Дашборд `dash_vacuum`  · заглушка
│   │       ├── Графики `charts_vacuum`  · заглушка
│   │       ├── Журнал режима `journal_vacuum`  · заглушка
│   │       ├── Аварии / E-STOP `alarms_vacuum`  · заглушка
│   │       └── Отчёт / Экспорт `report_vacuum`  · заглушка
│   ├── ДВОЙНАЯ ПЕРЕГОНКА `mode_double`
│   │   ├── Настройка режима `settings_double`
│   │   │   ├── Параметры процесса `params_double`  · заглушка
│   │   │   ├── Рецепты и профили `recipes_double`
│   │   │   │   ├── Загрузить рецепт `recipe_load_double`  · заглушка
│   │   │   │   ├── Сохранить рецепт `recipe_save_double`  · заглушка
│   │   │   │   └── Импорт / Экспорт `recipe_io_double`  · заглушка
│   │   │   ├── Оборудование и каналы `equipment_double`  · заглушка
│   │   │   └── Пределы и безопасность `limits_double`  · заглушка
│   │   └── Рабочий экран `work_double`
│   │       ├── Дашборд `dash_double`  · заглушка
│   │       ├── Графики `charts_double`  · заглушка
│   │       ├── Журнал режима `journal_double`  · заглушка
│   │       ├── Аварии / E-STOP `alarms_double`  · заглушка
│   │       └── Отчёт / Экспорт `report_double`  · заглушка
│   └── БРОЖЕНИЕ `mode_fermentation`
│       ├── Настройка режима `settings_fermentation`
│       │   ├── Параметры процесса `params_fermentation`  · заглушка
│       │   ├── Рецепты и профили `recipes_fermentation`
│       │   │   ├── Загрузить рецепт `recipe_load_fermentation`  · заглушка
│       │   │   ├── Сохранить рецепт `recipe_save_fermentation`  · заглушка
│       │   │   └── Импорт / Экспорт `recipe_io_fermentation`  · заглушка
│       │   ├── Оборудование и каналы `equipment_fermentation`  · заглушка
│       │   └── Пределы и безопасность `limits_fermentation`  · заглушка
│       └── Рабочий экран `work_fermentation`
│           ├── Дашборд `dash_fermentation`  · заглушка
│           ├── Графики `charts_fermentation`  · заглушка
│           ├── Журнал режима `journal_fermentation`  · заглушка
│           ├── Аварии / E-STOP `alarms_fermentation`  · заглушка
│           └── Отчёт / Экспорт `report_fermentation`  · заглушка
├── ПОДГОТОВКА `preparation`  ← ручной экран
│   ├── Импорт настроек режима `prep_import`
│   │   ├── Из файла `prep_import_file`  · заглушка
│   │   ├── С контроллера по CAN `prep_import_can`  · заглушка
│   │   └── Проверка и применение `prep_import_verify`  · заглушка
│   ├── Доступное оборудование `prep_equipment`
│   │   ├── Сканирование `prep_eq_scan`  · заглушка
│   │   ├── Карта каналов `prep_eq_map`  · заглушка
│   │   └── Версии / прошивки `prep_eq_versions`  · заглушка
│   ├── Профили `prep_profiles`
│   │   ├── Список `prep_prof_list`  · заглушка
│   │   ├── Создать `prep_prof_new`  · заглушка
│   │   ├── Копировать `prep_prof_copy`  · заглушка
│   │   └── Удалить / Экспорт `prep_prof_delete`  · заглушка
│   ├── Калибровка `prep_calibration`
│   │   ├── Датчики температуры `prep_cal_temp`  · заглушка
│   │   ├── Уровень / поток / давление `prep_cal_level`  · заглушка
│   │   └── Исполнители и нулевые точки `prep_cal_actuators`  · заглушка
│   ├── Предпусковая проверка `prep_check`
│   │   ├── Чек-лист `prep_check_list`  · заглушка
│   │   ├── Тест клапанов `prep_check_valves`  · заглушка
│   │   ├── Герметичность `prep_check_seal`  · заглушка
│   │   └── Нагрев / промывка `prep_check_heat`  · заглушка
│   └── Экспорт настроек `prep_export`  · заглушка
├── ДИАГНОСТИКА `diagnostics`  ← ручной экран
│   ├── Доступное оборудование `diag_equipment`  · заглушка
│   ├── Тест датчиков и исполнителей `diag_test`
│   │   ├── Датчики `diag_test_sensors`  · заглушка
│   │   ├── Клапаны / насосы / ТЭН `diag_test_actuators`  · заглушка
│   │   └── Результат теста `diag_test_result`  · заглушка
│   ├── Журнал `diag_journal`
│   │   ├── События `diag_journal_events`  · заглушка
│   │   ├── Аварии `diag_journal_alarms`  · заглушка
│   │   └── Ошибки CAN / CRC `diag_journal_can`  · заглушка
│   ├── Приводы `diag_actuators`
│   │   ├── Состояния `diag_act_state`  · заглушка
│   │   ├── Ручное управление `diag_act_manual`  · заглушка
│   │   └── Блокировки `diag_act_locks`  · заглушка
│   ├── AI МОДУЛИ `diag_ai`
│   │   ├── Статус моделей `diag_ai_status`  · заглушка
│   │   ├── Прогнозы / рекомендации `diag_ai_predict`  · заглушка
│   │   ├── Журнал прогнозов `diag_ai_log`  · заглушка
│   │   └── Обновление моделей `diag_ai_update`  · заглушка
│   ├── Сеть `diag_network`
│   │   ├── CAN `diag_net_can`  · заглушка
│   │   ├── Wi-Fi / Ethernet `diag_net_wifi`  · заглушка
│   │   ├── API-клиенты `diag_net_api`  · заглушка
│   │   └── Ping / задержка `diag_net_ping`  · заглушка
│   └── Экспорт отчёта `diag_export`  · заглушка
└── СИСТЕМА `system`  ← ручной экран
    ├── Интерфейс `sys_interface`
    │   ├── Тема `sys_ui_theme`  · заглушка
    │   ├── Яркость `sys_ui_brightness`  · заглушка
    │   ├── Размер шрифтов `sys_ui_font`  · заглушка
    │   └── Кнопки / энкодер `sys_ui_input`  · заглушка
    ├── Роли `sys_roles`
    │   ├── Список ролей `sys_roles_list`  · заглушка
    │   ├── Права доступа `sys_roles_rights`  · заглушка
    │   ├── PIN / вход `sys_roles_pin`  · заглушка
    │   └── Включить навсегда `sys_roles_permanent`  · заглушка
    ├── Импорт и экспорт настроек `sys_io`
    │   ├── Backup `sys_io_backup`  · заглушка
    │   ├── Restore `sys_io_restore`  · заглушка
    │   └── Factory reset `sys_io_factory`  · заглушка
    ├── Обновление `sys_update`
    │   ├── Проверить версии `sys_update_check`  · заглушка
    │   ├── Обновить HMI `sys_update_hmi`  · заглушка
    │   ├── Обновить контроллер `sys_update_ctrl`  · заглушка
    │   └── Откат / Rollback `sys_update_rollback`  · заглушка
    ├── API `sys_api`
    │   ├── Endpoints `sys_api_endpoints`  · заглушка
    │   ├── Токен `sys_api_token`  · заглушка
    │   ├── Rate limit `sys_api_rate`  · заглушка
    │   └── Активные клиенты `sys_api_clients`  · заглушка
    ├── Язык `sys_language`
    │   ├── Русский `sys_lang_ru`  · заглушка
    │   ├── English `sys_lang_en`  · заглушка
    │   ├── Формат даты `sys_lang_date`  · заглушка
    │   └── Единицы измерения `sys_lang_units`  · заглушка
    └── Сервис `sys_service`
        ├── Uptime / Heap / PSRAM `sys_srv_status`  · заглушка
        ├── Температура CPU `sys_srv_temp`  · заглушка
        ├── Логи HMI `sys_srv_logs`  · заглушка
        └── Перезагрузка `sys_srv_reboot`  · заглушка

Глобальные оверлеи (из шапки):
├── СПРАВКА `help`
│   ├── Справка по экрану `help_current`  · заглушка
│   ├── Глоссарий `help_glossary`  · заглушка
│   ├── Безопасность / E-STOP `help_safety`  · заглушка
│   └── О версии HMI `help_about`  · заглушка
└── КАЛЬКУЛЯТОРЫ `calculators`
    ├── Крепость / объём / спирт `calc_strength`  · заглушка
    ├── Температура / давление `calc_temp`  · заглушка
    ├── Расход / время отбора `calc_flow`  · заглушка
    └── Конвертация единиц `calc_units`  · заглушка
```

## Шаблон подэкранов режима

Каждый из 8 режимов даёт одинаковое поддерево из 15 узлов:

| Суффикс id | Назначение |
|---|---|
| `mode_<mode>` | Экран режима (меню) |
| `settings_<mode>` | Настройки режима |
| `params_<mode>` | Параметры процесса |
| `equipment_<mode>` | Оборудование |
| `limits_<mode>` | Ограничения и блокировки |
| `recipes_<mode>` | Рецепты |
| `recipe_load_<mode>` | Загрузить рецепт |
| `recipe_save_<mode>` | Сохранить рецепт |
| `recipe_io_<mode>` | Импорт / экспорт |
| `work_<mode>` | Рабочий экран |
| `dash_<mode>` | Дашборд |
| `charts_<mode>` | Графики |
| `journal_<mode>` | Журнал |
| `alarms_<mode>` | Аварии |
| `report_<mode>` | Отчёт |

## Ручные экраны

| Экран | Файл |
|---|---|
| ГЛАВНОЕ МЕНЮ (`main`) | ui_screen_menu_create — `main/ui/ui_screen_menu.c` |
| Рабочий экран (`work_rectification`) | ui_screen_rectification_create — `main/ui/ui_screen_rectification.c` |
| ПОДГОТОВКА (`preparation`) | ui_screen_preparation_create — `main/ui/ui_screens_modes.c` |
| ДИАГНОСТИКА (`diagnostics`) | ui_screen_diagnostics_create — `main/ui/ui_screens_modes.c` |
| СИСТЕМА (`system`) | ui_screen_system_create — `main/ui/ui_screens_modes.c` |

Остальные экраны обслуживает `ui_gen_screen_create()` в `main/ui/ui_generated.c`.

## Как обновить

```bash
python tools/gen_screen_tree.py          # пересобрать этот документ
python tools/gen_screen_tree.py --check  # проверить актуальность (CI)
```

_Сгенерировано 2026-12-06._
