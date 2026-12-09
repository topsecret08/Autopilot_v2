# Дерево экранов HMI

> Сгенерировано `python tools/gen_screen_tree.py` из
> `firmware_hmi/ui_tree/menu_tree.json` — источника истины для HMI.
> Не редактировать вручную.

Интерактивная версия дерева: [`HMI_SCREEN_TREE.html`](HMI_SCREEN_TREE.html).
В ней можно выбрать экран и оставить комментарий, есть поиск и выгрузка в
Markdown. Файл собирает `python tools/gen_screen_tree_html.py`; CI проверяет
его командой `python3 tools/gen_screen_tree_html.py --check`.

Чтобы открыть страницу, скачайте файл и откройте его в браузере. Сеть не нужна.

- Разрешение: **800x480**, LVGL: **8.3.x**
- Всего экранов: **127** (меню: 31, листьев: 96)
- Максимальная глубина от `main`: **3**
- Корневые разделы: `modes`, `preparation`, `diagnostics`, `system`
- Глобальные оверлеи из шапки: `help`, `calculators`

## Правила

- Вход — короткое нажатие; назад — кнопка в подвале, свайп вправо,
  удержание 2 с; вперёд — свайп влево.
- Свайп сверху вниз — шторка быстрого доступа; снизу вверх — переходы.
- Режим глобальных экранов (`settings`, `params`, `equipment`, `limits`,
  `alarms`, `journal`, `report`, `recipe_*`) берётся из NVS `ui/mode`.
- `help` и `calculators` — оверлеи из шапки, в детях `main` их нет.

## Структура

```text
main
├── РЕЖИМЫ (`modes`)
│   ├── ДИСТИЛЯЦИЯ (`mode_distillation`)
│   │   ├── Дашборд (`dash_distillation`)
│   │   └── Графики (`charts_distillation`)
│   ├── РЕКТИФИКАЦИЯ (`mode_rectification`)
│   │   ├── Дашборд (`dash_rectification`)
│   │   └── Графики (`charts_rectification`)
│   ├── ПИВОВАРНЯ (`mode_beer`)
│   │   ├── Дашборд (`dash_beer`)
│   │   └── Графики (`charts_beer`)
│   ├── ПВК (`mode_pvk`)
│   │   ├── Дашборд (`dash_pvk`)
│   │   └── Графики (`charts_pvk`)
│   ├── НБК (`mode_nbk`)
│   │   ├── Дашборд (`dash_nbk`)
│   │   └── Графики (`charts_nbk`)
│   ├── ВАКУУМ (`mode_vacuum`)
│   │   ├── Дашборд (`dash_vacuum`)
│   │   └── Графики (`charts_vacuum`)
│   ├── ДВОЙНАЯ ПЕРЕГОНКА (`mode_double`)
│   │   ├── Дашборд (`dash_double`)
│   │   └── Графики (`charts_double`)
│   ├── БРОЖЕНИЕ (`mode_fermentation`)
│   │   ├── Дашборд (`dash_fermentation`)
│   │   └── Графики (`charts_fermentation`)
│   ├── Настройка режима (`settings`)
│   │   ├── Параметры процесса (`params`)
│   │   ├── Оборудование и каналы (`equipment`)
│   │   ├── Пределы и безопасность (`limits`)
│   │   ├── Загрузить рецепт (`recipe_load`)
│   │   ├── Сохранить рецепт (`recipe_save`)
│   │   └── Импорт / Экспорт (`recipe_io`)
│   ├── Аварии / E-STOP (`alarms`)
│   ├── Журнал (`journal`)
│   └── Отчёт / Экспорт (`report`)
├── ПОДГОТОВКА (`preparation`)
│   ├── Импорт настроек режима (`prep_import`)
│   │   ├── Из файла (`prep_import_file`)
│   │   ├── С контроллера по CAN (`prep_import_can`)
│   │   └── Проверка и применение (`prep_import_verify`)
│   ├── Сканирование (`prep_eq_scan`)
│   ├── Карта каналов (`prep_eq_map`)
│   ├── Версии / прошивки (`prep_eq_versions`)
│   ├── Профили (`prep_profiles`)
│   │   ├── Список (`prep_prof_list`)
│   │   ├── Создать (`prep_prof_new`)
│   │   ├── Копировать (`prep_prof_copy`)
│   │   └── Удалить / Экспорт (`prep_prof_delete`)
│   ├── Калибровка (`prep_calibration`)
│   │   ├── Датчики температуры (`prep_cal_temp`)
│   │   ├── Уровень / поток / давление (`prep_cal_level`)
│   │   └── Исполнители и нулевые точки (`prep_cal_actuators`)
│   ├── Предпусковая проверка (`prep_check`)
│   │   ├── Чек-лист (`prep_check_list`)
│   │   ├── Тест клапанов (`prep_check_valves`)
│   │   ├── Герметичность (`prep_check_seal`)
│   │   └── Нагрев / промывка (`prep_check_heat`)
│   └── Экспорт настроек (`prep_export`)
├── ДИАГНОСТИКА (`diagnostics`)
│   ├── Оборудование и каналы (`equipment`)
│   ├── Тест датчиков и исполнителей (`diag_test`)
│   │   ├── Датчики (`diag_test_sensors`)
│   │   ├── Клапаны / насосы / ТЭН (`diag_test_actuators`)
│   │   └── Результат теста (`diag_test_result`)
│   ├── Журнал (`diag_journal`)
│   │   ├── События (`diag_journal_events`)
│   │   ├── Аварии (`diag_journal_alarms`)
│   │   └── Ошибки CAN / CRC (`diag_journal_can`)
│   ├── Приводы (`diag_actuators`)
│   │   ├── Состояния (`diag_act_state`)
│   │   ├── Ручное управление (`diag_act_manual`)
│   │   └── Блокировки (`diag_act_locks`)
│   ├── AI МОДУЛИ (`diag_ai`)
│   │   ├── Статус моделей (`diag_ai_status`)
│   │   ├── Прогнозы / рекомендации (`diag_ai_predict`)
│   │   ├── Журнал прогнозов (`diag_ai_log`)
│   │   └── Обновление моделей (`diag_ai_update`)
│   ├── Сеть и API (`network`)
│   │   ├── CAN (`diag_net_can`)
│   │   ├── Wi-Fi / Ethernet (`diag_net_wifi`)
│   │   ├── API-клиенты (`diag_net_api`)
│   │   ├── Ping / задержка (`diag_net_ping`)
│   │   ├── Endpoints (`sys_api_endpoints`)
│   │   ├── Токен (`sys_api_token`)
│   │   ├── Rate limit (`sys_api_rate`)
│   │   └── Активные клиенты (`sys_api_clients`)
│   └── Экспорт отчёта (`diag_export`)
└── СИСТЕМА (`system`)
    ├── Интерфейс (`sys_interface`)
    │   ├── Тема (`sys_ui_theme`)
    │   ├── Яркость (`sys_ui_brightness`)
    │   ├── Размер шрифтов (`sys_ui_font`)
    │   └── Кнопки / энкодер (`sys_ui_input`)
    ├── Роли (`sys_roles`)
    │   ├── Список ролей (`sys_roles_list`)
    │   ├── Права доступа (`sys_roles_rights`)
    │   ├── PIN / вход (`sys_roles_pin`)
    │   └── Включить навсегда (`sys_roles_permanent`)
    ├── Импорт и экспорт настроек (`sys_io`)
    │   ├── Backup (`sys_io_backup`)
    │   ├── Restore (`sys_io_restore`)
    │   └── Factory reset (`sys_io_factory`)
    ├── Обновление (`sys_update`)
    │   ├── Проверить версии (`sys_update_check`)
    │   ├── Обновить HMI (`sys_update_hmi`)
    │   ├── Обновить контроллер (`sys_update_ctrl`)
    │   └── Откат / Rollback (`sys_update_rollback`)
    ├── Сеть и API (`network`)
    │   ├── CAN (`diag_net_can`)
    │   ├── Wi-Fi / Ethernet (`diag_net_wifi`)
    │   ├── API-клиенты (`diag_net_api`)
    │   ├── Ping / задержка (`diag_net_ping`)
    │   ├── Endpoints (`sys_api_endpoints`)
    │   ├── Токен (`sys_api_token`)
    │   ├── Rate limit (`sys_api_rate`)
    │   └── Активные клиенты (`sys_api_clients`)
    ├── Язык (`sys_language`)
    │   ├── Русский (`sys_lang_ru`)
    │   ├── English (`sys_lang_en`)
    │   ├── Формат даты (`sys_lang_date`)
    │   └── Единицы измерения (`sys_lang_units`)
    └── Сервис (`sys_service`)
        ├── Uptime / Heap / PSRAM (`sys_srv_status`)
        ├── Температура CPU (`sys_srv_temp`)
        ├── Логи HMI (`sys_srv_logs`)
        └── Перезагрузка (`sys_srv_reboot`)
```

## Экраны по разделам

| Раздел | Экранов | Листьев | Глубина |
|---|---:|---:|---:|
| `modes` · РЕЖИМЫ | 35 | 25 | 3 |
| `preparation` · ПОДГОТОВКА | 23 | 18 | 3 |
| `diagnostics` · ДИАГНОСТИКА | 29 | 23 | 3 |
| `system` · СИСТЕМА | 39 | 31 | 3 |

## Все экраны

| id | Заголовок | Родитель | Детей |
|---|---|---|---:|
| `help` | СПРАВКА | `main` | 4 |
| `help_current` | Справка по экрану | `help` | 0 |
| `help_glossary` | Глоссарий | `help` | 0 |
| `help_safety` | Безопасность / E-STOP | `help` | 0 |
| `help_about` | О версии HMI | `help` | 0 |
| `calculators` | КАЛЬКУЛЯТОРЫ | `main` | 4 |
| `calc_strength` | Крепость / объём / спирт | `calculators` | 0 |
| `calc_temp` | Температура / давление | `calculators` | 0 |
| `calc_flow` | Расход / время отбора | `calculators` | 0 |
| `calc_units` | Конвертация единиц | `calculators` | 0 |
| `modes` | РЕЖИМЫ | `main` | 12 |
| `settings` | Настройка режима | `modes` | 6 |
| `params` | Параметры процесса | `settings` | 0 |
| `equipment` | Оборудование и каналы | `settings` | 0 |
| `limits` | Пределы и безопасность | `settings` | 0 |
| `recipe_load` | Загрузить рецепт | `settings` | 0 |
| `recipe_save` | Сохранить рецепт | `settings` | 0 |
| `recipe_io` | Импорт / Экспорт | `settings` | 0 |
| `alarms` | Аварии / E-STOP | `modes` | 0 |
| `journal` | Журнал | `modes` | 0 |
| `report` | Отчёт / Экспорт | `modes` | 0 |
| `mode_distillation` | ДИСТИЛЯЦИЯ | `modes` | 2 |
| `dash_distillation` | Дашборд | `mode_distillation` | 0 |
| `charts_distillation` | Графики | `mode_distillation` | 0 |
| `mode_rectification` | РЕКТИФИКАЦИЯ | `modes` | 2 |
| `dash_rectification` | Дашборд | `mode_rectification` | 0 |
| `charts_rectification` | Графики | `mode_rectification` | 0 |
| `mode_beer` | ПИВОВАРНЯ | `modes` | 2 |
| `dash_beer` | Дашборд | `mode_beer` | 0 |
| `charts_beer` | Графики | `mode_beer` | 0 |
| `mode_pvk` | ПВК | `modes` | 2 |
| `dash_pvk` | Дашборд | `mode_pvk` | 0 |
| `charts_pvk` | Графики | `mode_pvk` | 0 |
| `mode_nbk` | НБК | `modes` | 2 |
| `dash_nbk` | Дашборд | `mode_nbk` | 0 |
| `charts_nbk` | Графики | `mode_nbk` | 0 |
| `mode_vacuum` | ВАКУУМ | `modes` | 2 |
| `dash_vacuum` | Дашборд | `mode_vacuum` | 0 |
| `charts_vacuum` | Графики | `mode_vacuum` | 0 |
| `mode_double` | ДВОЙНАЯ ПЕРЕГОНКА | `modes` | 2 |
| `dash_double` | Дашборд | `mode_double` | 0 |
| `charts_double` | Графики | `mode_double` | 0 |
| `mode_fermentation` | БРОЖЕНИЕ | `modes` | 2 |
| `dash_fermentation` | Дашборд | `mode_fermentation` | 0 |
| `charts_fermentation` | Графики | `mode_fermentation` | 0 |
| `preparation` | ПОДГОТОВКА | `main` | 8 |
| `prep_import` | Импорт настроек режима | `preparation` | 3 |
| `prep_import_file` | Из файла | `prep_import` | 0 |
| `prep_import_can` | С контроллера по CAN | `prep_import` | 0 |
| `prep_import_verify` | Проверка и применение | `prep_import` | 0 |
| `prep_eq_scan` | Сканирование | `preparation` | 0 |
| `prep_eq_map` | Карта каналов | `preparation` | 0 |
| `prep_eq_versions` | Версии / прошивки | `preparation` | 0 |
| `prep_profiles` | Профили | `preparation` | 4 |
| `prep_prof_list` | Список | `prep_profiles` | 0 |
| `prep_prof_new` | Создать | `prep_profiles` | 0 |
| `prep_prof_copy` | Копировать | `prep_profiles` | 0 |
| `prep_prof_delete` | Удалить / Экспорт | `prep_profiles` | 0 |
| `prep_calibration` | Калибровка | `preparation` | 3 |
| `prep_cal_temp` | Датчики температуры | `prep_calibration` | 0 |
| `prep_cal_level` | Уровень / поток / давление | `prep_calibration` | 0 |
| `prep_cal_actuators` | Исполнители и нулевые точки | `prep_calibration` | 0 |
| `prep_check` | Предпусковая проверка | `preparation` | 4 |
| `prep_check_list` | Чек-лист | `prep_check` | 0 |
| `prep_check_valves` | Тест клапанов | `prep_check` | 0 |
| `prep_check_seal` | Герметичность | `prep_check` | 0 |
| `prep_check_heat` | Нагрев / промывка | `prep_check` | 0 |
| `prep_export` | Экспорт настроек | `preparation` | 0 |
| `diagnostics` | ДИАГНОСТИКА | `main` | 7 |
| `diag_test` | Тест датчиков и исполнителей | `diagnostics` | 3 |
| `diag_test_sensors` | Датчики | `diag_test` | 0 |
| `diag_test_actuators` | Клапаны / насосы / ТЭН | `diag_test` | 0 |
| `diag_test_result` | Результат теста | `diag_test` | 0 |
| `diag_journal` | Журнал | `diagnostics` | 3 |
| `diag_journal_events` | События | `diag_journal` | 0 |
| `diag_journal_alarms` | Аварии | `diag_journal` | 0 |
| `diag_journal_can` | Ошибки CAN / CRC | `diag_journal` | 0 |
| `diag_actuators` | Приводы | `diagnostics` | 3 |
| `diag_act_state` | Состояния | `diag_actuators` | 0 |
| `diag_act_manual` | Ручное управление | `diag_actuators` | 0 |
| `diag_act_locks` | Блокировки | `diag_actuators` | 0 |
| `diag_ai` | AI МОДУЛИ | `diagnostics` | 4 |
| `diag_ai_status` | Статус моделей | `diag_ai` | 0 |
| `diag_ai_predict` | Прогнозы / рекомендации | `diag_ai` | 0 |
| `diag_ai_log` | Журнал прогнозов | `diag_ai` | 0 |
| `diag_ai_update` | Обновление моделей | `diag_ai` | 0 |
| `diag_net_can` | CAN | `network` | 0 |
| `diag_net_wifi` | Wi-Fi / Ethernet | `network` | 0 |
| `diag_net_api` | API-клиенты | `network` | 0 |
| `diag_net_ping` | Ping / задержка | `network` | 0 |
| `diag_export` | Экспорт отчёта | `diagnostics` | 0 |
| `system` | СИСТЕМА | `main` | 7 |
| `sys_interface` | Интерфейс | `system` | 4 |
| `sys_ui_theme` | Тема | `sys_interface` | 0 |
| `sys_ui_brightness` | Яркость | `sys_interface` | 0 |
| `sys_ui_font` | Размер шрифтов | `sys_interface` | 0 |
| `sys_ui_input` | Кнопки / энкодер | `sys_interface` | 0 |
| `sys_roles` | Роли | `system` | 4 |
| `sys_roles_list` | Список ролей | `sys_roles` | 0 |
| `sys_roles_rights` | Права доступа | `sys_roles` | 0 |
| `sys_roles_pin` | PIN / вход | `sys_roles` | 0 |
| `sys_roles_permanent` | Включить навсегда | `sys_roles` | 0 |
| `sys_io` | Импорт и экспорт настроек | `system` | 3 |
| `sys_io_backup` | Backup | `sys_io` | 0 |
| `sys_io_restore` | Restore | `sys_io` | 0 |
| `sys_io_factory` | Factory reset | `sys_io` | 0 |
| `sys_update` | Обновление | `system` | 4 |
| `sys_update_check` | Проверить версии | `sys_update` | 0 |
| `sys_update_hmi` | Обновить HMI | `sys_update` | 0 |
| `sys_update_ctrl` | Обновить контроллер | `sys_update` | 0 |
| `sys_update_rollback` | Откат / Rollback | `sys_update` | 0 |
| `sys_api_endpoints` | Endpoints | `network` | 0 |
| `sys_api_token` | Токен | `network` | 0 |
| `sys_api_rate` | Rate limit | `network` | 0 |
| `sys_api_clients` | Активные клиенты | `network` | 0 |
| `network` | Сеть и API | `system` | 8 |
| `sys_language` | Язык | `system` | 4 |
| `sys_lang_ru` | Русский | `sys_language` | 0 |
| `sys_lang_en` | English | `sys_language` | 0 |
| `sys_lang_date` | Формат даты | `sys_language` | 0 |
| `sys_lang_units` | Единицы измерения | `sys_language` | 0 |
| `sys_service` | Сервис | `system` | 4 |
| `sys_srv_status` | Uptime / Heap / PSRAM | `sys_service` | 0 |
| `sys_srv_temp` | Температура CPU | `sys_service` | 0 |
| `sys_srv_logs` | Логи HMI | `sys_service` | 0 |
| `sys_srv_reboot` | Перезагрузка | `sys_service` | 0 |

