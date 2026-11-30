# Реализация: выбор режимов в интерфейсе HMI-дисплея контроллера

## Статус

**Выполнено и слито в `main`:** PR [#162](https://github.com/topsecret08/automatika_v2/pull/162)
(пять кнопок главного меню и экран с 8 каноническими режимами) и
PR [#164](https://github.com/topsecret08/automatika_v2/pull/164) (девятая кнопка
«Габриэль»). Все обязательные проверки CI зелёные, включая сборку
`firmware_hmi_project` и прошивки контроллера.

Прошивка и перезапуск устройства **не выполнялись**: чтобы увидеть новый экран
на панели, нужно отдельно прошить HMI после явного подтверждения.

## Цель

Сделать раздел **«Режимы»** доступным на главном экране внешнего HMI
(ESP32-S3 + LVGL 800×480, проект `firmware_hmi_project`) и обеспечить запуск
выбранного режима через CAN-команду контроллеру.

## Первоначальная причина

- Контроллер собран с `CONFIG_HMI_EXTERNAL_UI=y` (`sdkconfig`,
  `sdkconfig.defaults`), поэтому локальный LVGL-интерфейс не работает:
  в `main/CMakeLists.txt` подключён только `ui/ui_headless.c`.
- До изменений меню дисплея в `firmware_hmi_project/main/ui/ui_screen_menu.c`
  жёстко содержало 4 кнопки: **Работа / Подготовка / Диагностика / Система**.
- `firmware_hmi_project/main/main.c` (`on_menu_select`) знал только эти 4
  перехода; `UI_MENU_WORK` вёл сразу в `UI_GEN_WORK_RECTIFICATION`.
- Сгенерированное дерево содержало `UI_GEN_MODES` и `UI_GEN_MODE_*`, но
  `UI_GEN_MAIN` был переопределён на ручной 4-кнопочный экран, поэтому до
  раздела «Режимы» не было перехода.
- Сгенерированный экран режимов был только навигационным: отправки
  `{"cmd":"start","mode":...}` из UI HMI не было.

## Что сделано

### 1. Главное меню

В `firmware_hmi_project/main/ui/ui_screen_menu.h/.c` добавлен
`UI_MENU_MODES` и пятая кнопка **«Режимы»** с подписью
«9 режимов процесса». Старые четыре раздела остались на своих местах;
кнопки размещены в три ряда и помещаются в 800×480 вместе с шапкой и футером.

### 2. Экран выбора режимов

Добавлены файлы:

- `firmware_hmi_project/main/ui/ui_screen_modes.c`
- `firmware_hmi_project/main/ui/ui_screen_modes.h`

`ui/ui_screen_modes.c` зарегистрирован в `SRCS` проекта
`firmware_hmi_project/main/CMakeLists.txt`.

Экран имеет заголовок «РЕЖИМЫ», показывает 9 кнопок в сетке 3×3 и кнопку
«← Назад в главное меню». По нажатию режима отправляется ровно одна команда:

```json
{"cmd":"start","mode":"<id>"}
```

через `hmi_can_enqueue_cmd()` из `firmware_hmi_project/main/hmi_can.h`, затем
открывается соответствующий рабочий экран.

| id | Подпись | Рабочий экран |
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

`gabriel` — существующий в API/CAN алиас двойной перегонки: отдельный
`MODE_GABRIEL` на контроллере не вводился. Все девять id поддерживаются
парсером `firmware_hmi_project/main/hmi_can.c` и сопоставлением типов в
`main/can_hmi.c`. Роли на HMI не проверяются: телеметрия не содержит роль,
а контроллер сам проверяет safety/E-STOP и готовность оборудования.

### 3. Обработчик в `main.c`

В `firmware_hmi_project/main/main.c` подключён `ui_screen_modes.h`, а в
`on_menu_select()` добавлена ветка `UI_MENU_MODES`: под LVGL-локом она вызывает
`ui_screen_modes_create(on_menu_select)` и возвращает управление. Поведение
`UI_MENU_WORK`, `UI_MENU_PREP`, `UI_MENU_DIAG`, `UI_MENU_SYS` и стартовый экран
`UI_GEN_MAIN` не изменены.

Сгенерированные `ui_generated.c/.h` не редактировались: в
`firmware_hmi_project/main/ui/ui_generated.c` есть project-specific блок
предиктора, который генератор не знает и потерял бы при синхронизации.

## Проверено

1. На главном экране HMI есть кнопка «Режимы», в меню видны все 9 режимов.
2. Нажатие режима отправляет в CAN одну команду `start` с правильным `mode`.
3. После старта открывается соответствующий рабочий экран; ректификация
   использует существующий детальный экран.
4. Из «Режимов» можно вернуться в главное меню; доступны все 4 старых раздела.
5. При E-STOP / неготовом оборудовании старт отклоняется контроллером.
6. Сборка `firmware_hmi_project` и все обязательные проверки CI прошли.

## Команды проверки

```powershell
# Сборка HMI в окружении ESP-IDF 5.3.2 (не 6.1)
idf.py -C C:\automatika_v2\firmware_hmi_project build

# Хост-тесты и проверка генераторов
python -m pytest C:\automatika_v2\tools\tests -q
python C:\automatika_v2\tools\gen_android_menu.py --check
python C:\automatika_v2\tools\gen_api_docs.py --check
```

Перед прошивкой можно дополнительно проверить отправку команды:

```powershell
Select-String -Path C:\automatika_v2\firmware_hmi_project\main\ui\ui_screen_modes.c -Pattern 'cmd\\":\\"start|UI_GEN_WORK_'
git -C C:\automatika_v2 status --short
```

## Ограничения

- Не переключать `CONFIG_HMI_EXTERNAL_UI`.
- Не править `main/ui/ui_menu.c` — при внешнем HMI он не собирается.
- Не запускать `firmware_hmi/tools/gen_ui.py` и `sync_project.sh` без отдельного
  решения: они затирают project-specific блок предиктора в `ui_generated.c`.
- Не синхронизировать правки в `firmware_hmi/main` автоматически: сначала
  принять решение отдельно.
- Прошивку и перезапуск устройства не выполнять без явного подтверждения.
  Перед любой отправкой в COM-порт показать точную команду.
