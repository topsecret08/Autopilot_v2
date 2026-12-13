# Мини-readme: `tools`

Краткий указатель по отслеживаемым файлам Git и подпапкам.
Подробности смотрите в `README.md` репозитория и в документации `docs/`.

## Файлы

| Файл | Назначение |
|---|---|
| `__init__.py` | Python-скрипт. |
| `autopilot.ico` | Иконка Windows-приложения Autopilot.
| `autopilot_app.py` | Python-скрипт. |
| `autopilot_cli.py` | Autopilot CLI и минимальный конфигуратор. |
| `bootstrap.ps1`, `bootstrap.sh` | Сборка Autopilot V0.5 alfa в PowerShell. |
| `check_build_size.py` | Бюджет сборки: flash и внутренняя RAM. |
| `check_docs_text.py` | Управляющие символы и битый UTF-8 в текстовых файлах. |
| `check_no_ios.py` | Блокировка нативного iOS-порта. |
| `collect_licenses.py` | Собирает тексты лицензий компонентов, которые входят в Autopilot.exe. |
| `cppcheck-suppressions.txt` | cppcheck: только подтверждённые ложные срабатывания. |
| `gen_android_assets.py` | Ресурсы/ассеты. |
| `gen_android_menu.py` | Меню интерфейса. |
| `gen_api_docs.py` | Генерация справочника API из исходников. |
| `gen_boil_table.py` | Кипение. |
| `gen_design_tokens.py` | Generate platform-specific design token files from design/tokens.json. |
| `gen_release_metadata.py` | SBOM и метаданные релиза Autopilot. |
| `gen_screen_tree.py` | Дерево экранов HMI: docs/developer/HMI_SCREEN_TREE.md из menu_tree.json. |
| `manifest_mode.py` | Переключение main/idf_component.yml между режимом реестра и офлайн-режимом. |
| `sign_firmware.py` | Подпись образа прошивки для OTA: ECDSA P-256 по SHA-256. |
| `verify_hmi_bundle.sh` | Локальные проверки перед push. Запускать из корня клона autopilot_v2. |

## Подпапки

| Папка | Назначение |
|---|---|
| [`config_profiles/`](config_profiles/README.mini.md) | Профили конфигурации. |
| [`configurator/`](configurator/README.mini.md) | Windows-конфигуратор. |
| [`e2e/`](e2e/README.mini.md) | End-to-end тесты. |
| [`keys/`](keys/README.mini.md) | Ключи подписи OTA (только публичные). |
| [`lua_block_editor/`](lua_block_editor/README.mini.md) | Редактор Lua-сценариев из блоков. |
| [`tests/`](tests/README.mini.md) | Тесты инструментов. |

> Описания составлены по именам файлов и первым комментариям.
> При добавлении новых файлов обновите этот указатель.
