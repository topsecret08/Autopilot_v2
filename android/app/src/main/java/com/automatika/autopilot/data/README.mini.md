# Мини-readme: `android/app/src/main/java/com/automatika/autopilot/data`

Краткий указатель по отслеживаемым файлам Git и подпапкам.
Подробности смотрите в `README.md` репозитория и в документации `docs/`.

## Файлы

| Файл | Назначение |
|---|---|
| `AppUpdater.kt` | Сеть и установка обновления приложения из GitHub Releases. |
| `ControllerApi.kt` | Состояние контроллера, как его отдаёт GET /api/state. |
| `ControllerParser.kt` | Разбор JSON контроллера. Отсутствующие поля получают безопасные значения. |
| `DemoController.kt` | Демо-режим: имитирует процесс, когда контроллер не подключён. |
| `HttpControllerApi.kt` | Исходный код Kotlin. |
| `StaticContent.kt` | Исходный код Kotlin. |
| `UpdateLogic.kt` | Исходный код Kotlin. |

> Описания составлены по именам файлов и первым комментариям.
> При добавлении новых файлов обновите этот указатель.
