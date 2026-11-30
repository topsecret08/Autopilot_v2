# Мини-readme: `main`

Краткий указатель по отслеживаемым файлам Git и подпапкам.
Подробности смотрите в `README.md` репозитория и в документации `docs/`.

## Файлы

| Файл | Назначение |
|---|---|
| `CMakeLists.txt` | Файл сборки CMake. |
| `Kconfig.projbuild` | Меню конфигурации ESP-IDF (Kconfig). |
| `can_hmi.c`, `can_hmi.h` | Протокол CAN между контроллером и HMI. |
| `config.h` | Конфигурация. |
| `idf_component.yml` | Описание и зависимости компонента ESP-IDF. |
| `main.c` | Точка входа. |
| `selftest.c` | Тесты. |
| `version.h` | Версия прошивки. |

## Подпапки

| Папка | Назначение |
|---|---|
| [`ai/`](ai/README.mini.md) | Модули ИИ/аналитики. |
| [`assets/`](assets/README.mini.md) | Ассеты прошивки. |
| [`control/`](control/README.mini.md) | Управление нагревом и исполнителями. |
| [`core/`](core/README.mini.md) | Ядро логики устройства. |
| [`db/`](db/README.mini.md) | Работа с базой данных. |
| [`hal/`](hal/README.mini.md) | Аппаратный слой (HAL). |
| [`level/`](level/README.mini.md) | Датчик уровня. |
| [`modes/`](modes/README.mini.md) | Режимы работы. |
| [`net/`](net/README.mini.md) | Сетевые функции. |
| [`ota/`](ota/README.mini.md) | OTA-обновления. |
| [`script/`](script/README.mini.md) | Lua-скрипты. |
| [`third_party/`](third_party/README.mini.md) | Сторонние материалы. |
| [`ui/`](ui/README.mini.md) | Интерфейс приложения. |
| [`verify/`](verify/README.mini.md) | Верификация. |
| [`web/`](web/README.mini.md) | Веб-API и телеметрия. |

> Описания составлены по именам файлов и первым комментариям.
> При добавлении новых файлов обновите этот указатель.
