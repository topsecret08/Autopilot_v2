# Мини-readme: `корень репозитория`

Краткий указатель по отслеживаемым файлам Git и подпапкам.
Подробности смотрите в `README.md` репозитория и в документации `docs/`.

## Файлы

| Файл | Назначение |
|---|---|
| `.gitattributes` | Атрибуты Git (переводы строк и т.п.). |
| `.gitignore` | Исключения Git. |
| `CHANGELOG.md` | История изменений. |
| `CHANGES.md` | Заметки к последнему релизу. |
| `CMakeLists.txt` | Файл сборки CMake. |
| `LICENSE.txt` | Текст лицензии. |
| `README.md` | Основная документация каталога. |
| `README_TECHNICAL.md` | Техническое описание: стек, протоколы, хранение. |
| `README.mini.md` | Этот указатель. |
| `SETUP.md` | Сборка и первичная настройка «Автоматика Автопилот» |
| `USER_GUIDE.md` | Руководство пользователя |
| `VERSION.json` | Конфигурационный JSON. |
| `generate_sdcard.py` | Работа с SD-картой. |
| `partitions.csv` | Таблица разделов «Автоматика Автопилот» (flash 16 МБ). |
| `sdkconfig.defaults` | Настройки ESP-IDF по умолчанию. |

## Подпапки

| Папка | Назначение |
|---|---|
| [`.github/`](.github/README.mini.md) | CI/CD и проверки GitHub. |
| [`android/`](android/README.mini.md) | Android-приложение. |
| [`ci/`](ci/README.mini.md) | Конфигурация CI. |
| [`components/`](components/README.mini.md) | Компоненты ESP-IDF. |
| [`design/`](design/README.mini.md) | Дизайн-материалы. |
| [`docs/`](docs/README.mini.md) | Документация. |
| [`firmware_hmi/`](firmware_hmi/README.mini.md) | Генератор UI панели: дерево меню, превью, шрифты. |
| [`firmware_hmi_project/`](firmware_hmi_project/README.mini.md) | Проект прошивки HMI. |
| [`littlefs/`](littlefs/README.mini.md) | Файловая система устройства (веб-интерфейс). |
| [`main/`](main/README.mini.md) | Основной исходный код прошивки ESP-IDF. |
| [`protocol/`](protocol/README.mini.md) | Протокол обмена. |
| [`sdcard_src/`](sdcard_src/README.mini.md) | Файлы для SD-карты. |
| [`test/`](test/README.mini.md) | Тесты. |
| [`tools/`](tools/README.mini.md) | Утилиты и инструменты. |

> Описания составлены по именам файлов и первым комментариям.
> При добавлении новых файлов обновите этот указатель.
