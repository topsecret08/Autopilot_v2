# Мини-readme: `firmware_hmi_project/main`

Краткий указатель по отслеживаемым файлам Git и подпапкам.
Подробности смотрите в `README.md` репозитория и в документации `docs/`.

## Файлы

| Файл | Назначение |
|---|---|
| `CMakeLists.txt` | Файл сборки CMake. |
| `design_tokens.h` | Generated from design/tokens.json by tools/gen_design_tokens.py. |
| `hmi_can.c`, `hmi_can.h` | Исходный код C. |
| `hmi_data_service.c`, `hmi_data_service.h` | Bulk writes stay off until explicitly enabled; data endpoints are open on the local network. |
| `hmi_data_store.c`, `hmi_data_store.h` | Исходный код C. |
| `hmi_proto.h` | Заголовочный файл C/C++. |
| `hmi_storage.c`, `hmi_storage.h` | Хранилище. |
| `hmi_telemetry.c`, `hmi_telemetry.h` | Телеметрия. |
| `hmi_upload_contract.c`, `hmi_upload_contract.h` | Исходный код C. |
| `hmi_wifi.c`, `hmi_wifi.h` | Исходный код C. |
| `idf_component.yml` | Описание и зависимости компонента ESP-IDF. |
| `main.c` | Точка входа. |

## Подпапки

| Папка | Назначение |
|---|---|
| [`ai/`](ai/README.mini.md) | Модули ИИ/аналитики. |
| [`ui/`](ui/README.mini.md) | Интерфейс приложения. |

> Описания составлены по именам файлов и первым комментариям.
> При добавлении новых файлов обновите этот указатель.
