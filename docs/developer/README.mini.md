# Мини-readme: `docs/developer`

Краткий указатель по отслеживаемым файлам Git и подпапкам.
Подробности смотрите в `README.md` репозитория и в документации `docs/`.

## Файлы

| Файл | Назначение |
|---|---|
| `API.md` | REST API и WebSocket |
| `API_ROUTES.md` | HTTP API |
| `ARCHITECTURE.md` | Архитектура |
| `BUILD.md` | Сборка и прошивка |
| `CALIBRATION_API.md` | Калибровки: состояние и действия |
| `CODE_STRUCTURE.md` | Структура кода и план упорядочивания |
| `C_API.md` | C API |
| `FAULT_ISOLATION.md` | Контракт изоляции отказов и границы валидации |
| `HMI_DATA_SERVICE_CONTRACT.md` | Контракт сервиса данных HMI TF |
| `HMI_SD_VALIDATION.md` | Валидация миграции SD контроллера → HMI TF |
| `HMI_SCREEN_TREE.md` | Дерево экранов HMI: фактическая навигация и проектное дерево `menu_tree.json` |
| `HMI_SCREEN_TREE.html` | Дерево экранов как интерактивная страница (поиск, сворачивание) |
| `HMI_UI_800x480.md` | Адаптация UI под Waveshare ESP32-S3-Touch-LCD-7 (800×480) |
| `LVGL9_MIGRATION.md` | Миграция на LVGL 9 (план) |
| `MODES_FLOWCHARTS.md` | Блок-схемы всех режимов процесса: стадии, переходы, защиты |
| `MONOREPO.md` | ТЗ. Работа в GitHub с двумя прошивками (дисплей и контроллер) в одном проекте |
| `OTA_SIGNING.md` | Подпись образа прошивки для OTA |
| `RELEASING.md` | Релиз двух прошивок |
| `RS485_PROTOCOL.md` | Протокол HMI CAN (TWAI) — Automatika |
| `SD_HMI_STORAGE_AUDIT.md` | SD/HMI storage audit (controller `main` @ 76b3a52) |
| `TASK_HMI_MODES.md` | Реализация: выбор режимов в интерфейсе HMI-дисплея контроллера |

> Описания составлены по именам файлов и первым комментариям.
> При добавлении новых файлов обновите этот указатель.
