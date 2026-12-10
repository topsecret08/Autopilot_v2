# Мини-readme: `firmware_hmi_project`

Краткий указатель по отслеживаемым файлам Git и подпапкам.
Подробности смотрите в `README.md` репозитория и в документации `docs/`.

## Файлы

| Файл | Назначение |
|---|---|
| `CMakeLists.txt` | Файл сборки CMake. |
| `partitions.csv` | Automatika HMI - 16MB flash, single factory app |
| `sdkconfig.defaults` | Настройки ESP-IDF по умолчанию. |

## Подпапки

| Папка | Назначение |
|---|---|
| [`components/`](components/README.mini.md) | Компоненты ESP-IDF. |
| [`main/`](main/README.mini.md) | Исходники прошивки панели: UI, CAN, хранилище, Wi-Fi. |
| [`tests/`](tests/README.mini.md) | Тесты. |

> Описания составлены по именам файлов и первым комментариям.
> При добавлении новых файлов обновите этот указатель.
