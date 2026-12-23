# Мини-readme: `tools/tests`

Краткий указатель по отслеживаемым файлам Git и подпапкам.
Подробности смотрите в `README.md` репозитория и в документации `docs/`.

## Файлы

| Файл | Назначение |
|---|---|
| `__init__.py` | Python-скрипт. |
| `test_android_assets.py` | Ресурсы/ассеты. |
| `test_check_no_ios.py` | Тесты. |
| `test_configurator.py` | Тесты. |
| `test_gen_android_menu.py` | Тесты. |
| `test_gui_log.py` | Тесты. |
| `test_param_step.py` | Тесты. |
| `test_sign_firmware.py` | Тесты. |
| `test_source_build.py` | Тесты. |
| `test_tools.py` | Тесты. |
| `test_verify_async_safety.py` | Проверка порядка safety-эскалации и асинхронного журналирования. |
| `test_event_logging_async.py` | Потокобезопасность EventBus и асинхронная запись журнала событий. |
| `test_watchdog_lock_boundary.py` | Проверка границ блокировки watchdog и инициализации state mutex. |
| `test_startup_readiness.py` | Проверка watchdog-backed готовности задач и закрытого Safety gate до первого полного прохода монитора. |
| `test_state_read_snapshots.py` | Проверка локальных снимков в фоновых читателях состояния. |
| `test_state_command_locks.py` | Проверка коротких блокировок для command-side и PID gain переходов состояния. |
| `test_lua_state_snapshot.py` | Проверка снимка состояния в Lua API. |
| `test_state_management_snapshots.py` | Проверка снимков и порядка блокировок session/OTA. |
| `test_usb.py` | Тесты. |

> Описания составлены по именам файлов и первым комментариям.
> При добавлении новых файлов обновите этот указатель.
