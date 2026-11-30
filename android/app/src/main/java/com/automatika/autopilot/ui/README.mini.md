# Мини-readme: `android/app/src/main/java/com/automatika/autopilot/ui`

Краткий указатель по отслеживаемым файлам Git и подпапкам.
Подробности смотрите в `README.md` репозитория и в документации `docs/`.

## Файлы

| Файл | Назначение |
|---|---|
| `AutopilotScreen.kt` | Пункт «Приложение»: подключение, роль, журнал и ручная мощность. Есть только в приложении. |
| `AutopilotViewModel.kt` | Роль пользователя в приложении: по ней скрываются пункты меню, как на дисплее. |
| `CalculatorCard.kt` | Расчёты. |
| `Calculators.kt` | Расчёты. |
| `DeviceMenu.kt` | Меню интерфейса. |
| `FieldNames.kt` | Исходный код Kotlin. |
| `GraphCard.kt` | Сколько точек хранится: при опросе раз в 2 с это около 10 минут. |
| `HelpDiagCard.kt` | Что показывает экран диагностики. Ключи совпадают с пунктами меню. |
| `HistoryScreen.kt` | Исходный код Kotlin. |
| `HmiMenu.kt` | Меню интерфейса. |
| `JsonEditor.kt` | Исходный код Kotlin. |
| `MaintenanceCard.kt` | Точка входа. |
| `MenuTree.kt` | Меню интерфейса. |
| `NumericStep.kt` | Шаг `−`/`+` равен последнему разряду текущего значения: `10^-decimals`. |
| `RecipesCard.kt` | Рецепты. |
| `Theme.kt` | Исходный код Kotlin. |
| `ThemeTokens.kt` | Generated from design/tokens.json by tools/gen_design_tokens.py. |
| `UpdateCard.kt` | Обновление приложения из GitHub Releases: проверка, загрузка с проверкой SHA-256, установка. |
| `UpdateViewModel.kt` | Проверка, скачивание и установка обновления приложения. Состояние для карточки на странице «Приложение». |

> Описания составлены по именам файлов и первым комментариям.
> При добавлении новых файлов обновите этот указатель.
