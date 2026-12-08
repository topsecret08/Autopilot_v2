# Мини-readme: `firmware_hmi_project/main/ui`

Краткий указатель по отслеживаемым файлам Git и подпапкам.
Подробности смотрите в `README.md` репозитория и в документации `docs/`.

## Файлы

| Файл | Назначение |
|---|---|
| `ui_fonts.h` | Шрифты. |
| `ui_futuristic.c`, `ui_futuristic.h` | Исходный код C. |
| `ui_generated.c`, `ui_generated.h` | Генератор файлов/данных. |
| `ui_metrics.h` | Заголовочный файл C/C++. |
| `ui_screen_home.c`, `ui_screen_home.h` | Гибридный главный экран HMI для 800x480. |
| `ui_screen_menu.c`, `ui_screen_menu.h` | Меню интерфейса. |
| `ui_screen_modes.c`, `ui_screen_modes.h` | Экран «Режимы»: выбор одного из 8 режимов из /api/hardware. |
| `ui_screen_rectification.c`, `ui_screen_rectification.h` | Экран 1: "Ректификация". |
| `ui_screens_modes.c`, `ui_screens_modes.h` | Экраны остальных режимов: Подготовка / Диагностика / Система. |

## Подпапки

| Папка | Назначение |
|---|---|
| [`fonts/`](fonts/README.mini.md) | Лицензии/файлы шрифтов. |

> Описания составлены по именам файлов и первым комментариям.
> При добавлении новых файлов обновите этот указатель.
