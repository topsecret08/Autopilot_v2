# Задание: вернуть выбор режимов в интерфейс HMI-дисплея контроллера

## Цель

Сделать раздел **«Режимы»** доступным на главном экране внешнего HMI (ESP32-S3 + LVGL 800×480, проект `firmware_hmi_project`) и обеспечить запуск выбранного режима через CAN-команду контроллеру.

## Контекст / причина

- Контроллер собран с `CONFIG_HMI_EXTERNAL_UI=y` (`sdkconfig`, `sdkconfig.defaults`), поэтому локальный LVGL-интерфейс не работает: в `main/CMakeLists.txt:76` подключён только `ui/ui_headless.c`.
- Реальное меню дисплея строится в `firmware_hmi_project/main/ui/ui_screen_menu.c:13-15,70-77`: жёстко заданы только 4 кнопки — **Работа / Подготовка / Диагностика / Система**.
- `firmware_hmi_project/main/main.c:79-97` (`on_menu_select`) знает только эти 4 перехода; `UI_MENU_WORK` ведёт сразу в `UI_GEN_WORK_RECTIFICATION`.
- В сгенерированном дереве раздел есть: `firmware_hmi/ui_tree/menu_tree.json:122-137` (`modes` + 8 режимов), `ui_generated.c` содержит `UI_GEN_MODES` и `UI_GEN_MODE_*`. Но `UI_GEN_MAIN` переопределён на ручной 4-кнопочный экран (`ui_generated.c:1471`), поэтому до `UI_GEN_MODES` нет перехода.
- Даже если открыть сгенерированный экран режимов, он только навигационный: `ui_generated.c:1371-1426`. Реальной отправки `{"cmd":"start","mode":...}` из UI HMI нет; единственный UI-вызов `hmi_can_enqueue_cmd()` — `ui_screen_rectification.c:48-56` для `set_param`.
- `ui_generated.c:1443-1451` обещает «УДЕРЖАНИЕ 2 С — НАЗАД», но обработчик не реализован; `ui_gen_parent()` (`ui_generated.c:1342-1346`) не используется.

Канонический список — `main/core/menu_tree.c:8-17`: 8 режимов (дистилляция, ректификация, пивоварня, ПВК, НБК, вакуум, двойная, брожение). Девятый режим `gabriel` есть в API/CAN (`process_type_t`, `hmi_can.c`) и в HMI показывается отдельной кнопкой: на контроллере он работает как алиас двойной перегонки.

## Рабочее дерево

`C:\automatika_v2` (ASCII-путь, сборка разрешена). Не трогать чужие изменения: сейчас в `git status` значится `M main/web/web_api.c`.

## Рекомендуемое решение

Не редактировать сгенерированные `ui_generated.*` вручную и не запускать `gen_ui.py` / `sync_project.sh`: в `firmware_hmi_project/main/ui/ui_generated.c:1680-1690` есть project-specific блок предиктора, который генератор не знает и потеряет при синхронизации.

Сделать отдельный ручной экран выбора режимов и повесить на новую кнопку главного меню.

### 1. Новая кнопка в главном меню

Файлы:

- `firmware_hmi_project/main/ui/ui_screen_menu.h`
- `firmware_hmi_project/main/ui/ui_screen_menu.c`

Шаги:

1. Добавить `UI_MENU_MODES` в `enum ui_menu_item_t` перед `UI_MENU_COUNT`.
2. Дополнить `s_ids[]` значением `UI_MENU_MODES`.
3. Добавить 5-ю кнопку «Режимы» с подписью, например, «Дистилляция · Ректификация · …».
4. Разместить кнопки 2+2+1 (пятая — на всю ширину) либо 3+2; сохранить рабочим `ui_screen_menu_set_active()`.
5. Оставить существующие 4 раздела на своих местах.

### 2. Экран выбора режимов

Новые файлы:

- `firmware_hmi_project/main/ui/ui_screen_modes.c`
- `firmware_hmi_project/main/ui/ui_screen_modes.h`

Зарегистрировать `ui/ui_screen_modes.c` в `firmware_hmi_project/main/CMakeLists.txt` в списке `SRCS`.

Сигнатура:

```c
lv_obj_t *ui_screen_modes_create(lv_event_cb_t on_select);
```

Требуется `on_select`, чтобы кнопка «Назад» вернулась в главное меню с рабочим обработчиком:
`ui_gen_screen_create(UI_GEN_MAIN, on_select)`.

Экран должен:

- иметь заголовок «РЕЖИМЫ» через `ui_fut_header()`;
- показывать 9 кнопок в стиле `ui_fut_panel()` / `ui_fut_menu_button()`;
- по нажатию отправлять ровно одну команду:

```c
{"cmd":"start","mode":"<id>"}
```

- после отправки открывать соответствующий рабочий экран;

| id | подпись | рабочий экран |
|---|---|---|
| `distill` | Дистилляция | `UI_GEN_WORK_DISTILLATION` |
| `rectify` | Ректификация | `UI_GEN_WORK_RECTIFICATION` |
| `beer` | Пивоварня | `UI_GEN_WORK_BEER` |
| `pvk` | ПВК | `UI_GEN_WORK_PVK` |
| `nbk` | НБК | `UI_GEN_WORK_NBK` |
| `vacuum` | Вакуум | `UI_GEN_WORK_VACUUM` |
| `double` | Двойная | `UI_GEN_WORK_DOUBLE` |
| `gabriel` | Габриэль | `UI_GEN_WORK_DOUBLE` |
| `ferment` | Брожение | `UI_GEN_WORK_FERMENTATION` |

- иметь работающую кнопку «← Назад» в `UI_GEN_MAIN` (не оставлять экран тупиковым);
- использовать `hmi_can_enqueue_cmd()` из `main/hmi_can.h` — парсер уже умеет эти 9 id (`hmi_can.c:70-83`).

Роли на HMI не проверять: телеметрия не содержит роль, а контроллер всё равно проверяет safety/E-STOP и готовость оборудования в `can_hmi.c:220-230`.

### 3. Обработчик в main.c

Файл: `firmware_hmi_project/main/main.c`

- включить `ui_screen_modes.h`;
- в `on_menu_select()` добавить ветку `UI_MENU_MODES`, которая под LVGL-локом вызывает `ui_screen_modes_create(on_menu_select)` и возвращает управление;
- не менять существующее поведение `UI_MENU_WORK`, `UI_MENU_PREP`, `UI_MENU_DIAG`, `UI_MENU_SYS`;
- стартовый экран оставить `UI_GEN_MAIN`.

## Критерии приёмки

1. На главном экране HMI есть кнопка «Режимы» и видны все 9 режимов.
2. Нажатие режима отправляет в CAN одну команду `start` с правильным `mode`.
3. После старта открывается рабочий экран выбранного режима; ректификация использует существующий детальный экран.
4. Из «Режимов» можно вернуться в главное меню; из главного меню доступны все 4 старых раздела.
5. При E-STOP / неготовом оборудовании контроллер отклоняет старт; HMI не падает и не блокируется.
6. Сгенерированные `ui_generated.c/.h` и `main/web/web_api.c` не изменены.
7. Проект `firmware_hmi_project` собирается без ошибок и предупреждений, связанных с новыми файлами.

## Проверка

```powershell
# Сборка HMI в его окружении ESP-IDF 5.3.2 (не 6.1)
idf.py -C C:\automatika_v2\firmware_hmi_project build

# Хост-тесты и проверка генераторов
python -m pytest C:\automatika_v2\tools\tests -q
python C:\automatika_v2\tools\gen_android_menu.py --check
```

Дополнительно перед прошивкой проверить:

```powershell
Select-String -Path C:\automatika_v2\firmware_hmi_project\main\ui\ui_screen_modes.c -Pattern 'cmd\\":\\"start|UI_GEN_WORK_'
git -C C:\automatika_v2 status --short
```

Прошивку и перезапуск устройства **не выполнять без явного подтверждения пользователя**. Перед любой отправкой в COM-порт показать точную команду.

## Что не делать в этой задаче

- Не переключать `CONFIG_HMI_EXTERNAL_UI`.
- Не править `main/ui/ui_menu.c` — при внешнем HMI он не собирается.
- Не запускать `firmware_hmi/tools/gen_ui.py` и `sync_project.sh` без отдельного решения: они затирают project-specific блок предиктора в `ui_generated.c`.
- Не добавлять отдельную реализацию `MODE_GABRIEL` на контроллере: в HMI достаточно существующего CAN-алиаса. Не править PWA/Android/конфигуратор — это отдельные задачи.
- Не синхронизировать правки в `firmware_hmi/main` автоматически: сначала принять решение отдельно.
