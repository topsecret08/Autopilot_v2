# Мини-readme: `main/ui`

Краткий указатель по отслеживаемым файлам Git и подпапкам.
Подробности смотрите в `README.md` репозитория и в документации `docs/`.

## Файлы

| Файл | Назначение |
|---|---|
| `haptic.c`, `haptic.h` | Исходный код C. |
| `ui.c`, `ui.h` | Без дисплея LVGL не должен получать ни одного вызова: иначе падение. |
| `ui_ai.c` | Anomaly |
| `ui_ai_warnings.c` | Аномалия |
| `ui_alcohol_balance.c` | Расчёт крепости/спирта. |
| `ui_anim.c`, `ui_anim.h` | Исходный код C. |
| `ui_beer_editor.c` | Кнопка "Создать |
| `ui_beer_editor_callbacks.c` | Реэкспорт callbacks из modes/beer_callbacks.c |
| `ui_builder.c`, `ui_builder.h` | Исходный код C. |
| `ui_calc_loader.c` | Расчёты. |
| `ui_fota.c` | OTA-обновления. |
| `ui_fps.c`, `ui_fps.h` | Исходный код C. |
| `ui_gestures.c`, `ui_gestures.h` | На отпускании координаты могут быть 0 — используем последнюю точку. |
| `ui_glass_theme.c`, `ui_glass_theme.h` | Тёмная тема: белый фон даёт засветку и блики. |
| `ui_graph_sqlite.c` | Список процессов для выбора |
| `ui_headless.c`, `ui_headless.h` | Исходный код C. |
| `ui_help.c` | Дополнительно — статьи с SD |
| `ui_icons.c` | Иконки. |
| `ui_learning.c` | Обучение/автоподбор параметров. |
| `ui_markdown.c` | Исходный код C. |
| `ui_menu.c`, `ui_menu.h` | Меню интерфейса. |
| `ui_physical.c`, `ui_physical.h` | Исходный код C. |
| `ui_power_control.c`, `ui_power_control.h` | Исходный код C. |
| `ui_recipes.c` | Рецепты. |
| `ui_roles.c` | Роли доступа. |
| `ui_scale.c` | Весы и расчёт объёма. |
| `ui_scale_calib.c` | Весы и расчёт объёма. |
| `ui_scheme.c` | Исходный код C. |
| `ui_scheme_canvas.c` | Дополнительные canvas-функции для схем |
| `ui_scheme_menu.c` | Меню интерфейса. |
| `ui_screen_advanced.c`, `ui_screen_advanced.h` | Исходный код C. |
| `ui_screen_home.c`, `ui_screen_home.h` | Исходный код C. |
| `ui_screen_selection.c`, `ui_screen_selection.h` | Исходный код C. |
| `ui_screens.c` | Исходный код C. |
| `ui_screens_full.c` | Калькуляторы |
| `ui_sensor_calib.c` | Датчики. |
| `ui_sensor_calib_callbacks.c` | Датчики. |
| `ui_session_indicator.c`, `ui_session_indicator.h` | Сессии и восстановление состояния. |
| `ui_theme.c`, `ui_theme.h` | Исходный код C. |
| `ui_usb.c` | Исходный код C. |
| `ui_valve_calib.c` | Клапаны. |
| `ui_wd.c` | Индикатор |
| `ui_welcome.c` | Исходный код C. |

## Подпапки

| Папка | Назначение |
|---|---|
| [`fonts/`](fonts/README.mini.md) | Лицензии/файлы шрифтов. |

> Описания составлены по именам файлов и первым комментариям.
> При добавлении новых файлов обновите этот указатель.
