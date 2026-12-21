# Сборка и прошивка

Проект: ESP-IDF 5.3.2, цель `esp32s3`, модуль ESP32-S3-WROOM-1 N16R8
(16 МБ flash, 8 МБ PSRAM).

## 1. Требования

- ESP-IDF **5.3.2** (другая версия может не собрать mbedTLS/littlefs API).
- Python 3.10–3.14 (см. примечание про 3.14 ниже).
- Git, CMake/Ninja из состава IDF.
- Свободное место 22 ГБ на сборку.
- USB-кабель с передачей данных (не «только зарядка»).

Переменные окружения:

```bash
# Linux/macOS
. $IDF_PATH/export.sh

# Windows (PowerShell)
C:\Espressif\v5.3.2\esp-idf\export.ps1
$env:PYTHONUTF8 = "1"
```

## 2. Основная сборка

```bash
cd Autopilot_v2
idf.py set-target esp32s3      # один раз, создаёт sdkconfig
idf.py build
```

Результат:

- `build/autopilot_v2.bin` — приложение;
- `build/partition_table/partition-table.bin`;
- `build/bootloader/bootloader.bin`;
- `build/assets.bin` — образ littlefs 1 МиБ (PWA-оболочка).

`idf.py flash` пишет всё, включая `assets.bin` по смещению `0x920000`.

## 2.1. Сборка HMI-панели

Панель — отдельный ESP-IDF-проект `firmware_hmi_project/` (Waveshare
ESP32-S3-Touch-LCD-7 800×480, LVGL). Собирается отдельно, контроллер не
затрагивает:

```bash
idf.py -C firmware_hmi_project set-target esp32s3   # один раз
idf.py -C firmware_hmi_project build
idf.py -C firmware_hmi_project size
```

Результат — `firmware_hmi_project/build/hmi_panel.bin` (≈2,5 МБ из 3 МБ слота)
и `bootloader.bin`/`partition-table.bin` для панели. Прошивка:

```bash
idf.py -C firmware_hmi_project -p COM5 flash monitor
```

Скрипт оформления экранов (`firmware_hmi/tools/gen_ui.py`) и превью
`firmware_hmi/preview/` относятся к генерации UI, а не к сборке прошивки:
после правки `firmware_hmi/ui_tree/menu_tree.json` их перегенерируют перед
сборкой (см. `docs/developer/RELEASING.md`).

## 3. Прошивка и монитор

```bash
idf.py -p COM5 flash monitor
# Linux: idf.py -p /dev/ttyUSB0 flash monitor
```

Выход из монитора — `Ctrl+]`.

Только приложение (без образа littlefs):

```bash
idf.py -p COM5 app-flash monitor
```

> `idf.py flash` **перезаписывает раздел `assets` целиком**. Если на
> устройстве есть пользовательские скрипты/профили в `/lfs`, сначала
> сделайте резервную копию: `POST /api/config/export`.

## 4. Образ littlefs

В `main/CMakeLists.txt`:

```cmake
set(WEB_DIR "${CMAKE_CURRENT_LIST_DIR}/../littlefs")
# ...
autopilot_littlefs_image(assets "${WEB_DIR}" FLASH_IN_PROJECT)
```

Что происходит:

1. CMake создаёт venv `build/littlefs_py_venv` и ставит `littlefs-python`.
2. Цель `littlefs_assets_bin` собирает `build/assets.bin` из `littlefs/`.
3. `FLASH_IN_PROJECT` добавляет образ в `idf.py flash`.

Проверить содержимое образа:

```bash
build/littlefs_py_venv/Scripts/littlefs-python.exe list build/assets.bin
```

Собрать вручную:

```bash
build/littlefs_py_venv/Scripts/littlefs-python.exe create littlefs build/assets.bin \
  --fs-size=1048576 --name-max=64 --block-size=4096
```

### Почему не `littlefs_create_partition_image` из компонента

Функция `joltwallet/littlefs` ставит `littlefs-python==0.11.0` из исходного
дистрибутива (`sdist`).
На Python 3.14 у 0.11.0 нет wheel, и pip пытается собрать модуль через
MSVC. Если MSVC нет, команда падает, а ninja, не записав успешный результат
в `.ninja_log`, запускает её на каждой сборке.

Поэтому проект ставит `littlefs-python==0.19.0` и собирает образ собственной
целью `autopilot_littlefs_image()`, повторяющей интеграцию с `idf.py flash`.
CLI `create` совместим; образ получается ровно 1 МиБ.

Wheel для Windows + Python 3.14 (`cp314-win_amd64`) лежит в
`tools/wheels/` и ставится первым с `--no-index`: сборка не ждёт PyPI и не
зависает на таймаутах, если интернета или зеркала нет. Если локальный wheel
не подходит платформе, pip ставит пакет из индекса с `--retries 2
--timeout 15`. Повреждённый venv удаляют: `build/littlefs_py_venv`.

## 5. Тестовая сборка

```bash
cd test
idf.py set-target esp32s3
idf.py build
idf.py -p COM5 flash monitor
```

`test/` — отдельный проект с Unity-тестами (ядро, парсеры, логика).
Он использует те же компоненты через `EXTRA_COMPONENT_DIRS`. Тесты
запускаются на устройстве; без платы их можно только собрать.

## 6. Частые ошибки

| Ошибка | Причина | Решение |
|---|---|---|
| `littlefs-python` wheel build failed | Python 3.14 + pin 0.11.0 | используется 0.19.0; удалите `build/littlefs_py_venv` и пересоберите |
| `implicit declaration mbedtls_x509write_crt_set_serial` | API mbedTLS 3.x | используется `set_serial_raw` |
| `undefined reference to httpd_ssl_*` | нет `esp_https_server` | компонент уже в `REQUIRES` |
| `region overflowed` | образ больше 3 МиБ | уменьшить функциональность/сменить таблицу |
| `littlefs mount failed` | раздел не прошит/повреждён | `idf.py flash`, при необходимости стереть `assets` |
| `CMake Error: partition 'assets' not found` | другая таблица разделов | проверить `partitions.csv` и `CONFIG_PARTITION_TABLE_CUSTOM` |
| `ninja: build stopped` после смены sdkconfig | устаревший build | `idf.py fullclean` |

Полная очистка:

```bash
idf.py fullclean
rm -rf build/littlefs_py_venv
idf.py build
```

## 7. Конфигурация

- `sdkconfig` — локальный, **не коммитится** (в `.gitignore`).
- `sdkconfig.defaults` — отслеживается, задаёт целевую конфигурацию.
- `partitions.csv` — таблица разделов, отслеживается.
- `dependencies.lock` — версии managed-компонентов.

После изменения `sdkconfig.defaults`:

```bash
idf.py fullclean
idf.py set-target esp32s3
idf.py build
```

Полезные опции `main/Kconfig.projbuild` (по умолчанию — из
`sdkconfig.defaults`):

| Опция | По умолчанию | Назначение |
|---|---|---|
| `CONFIG_HMI_EXTERNAL_UI` | `y` | контроллер без локального дисплея, UI на HMI-панели |
| `CONFIG_HMI_CAN_ENABLE` | `n` | связь с панелью по CAN (TWAI), пины `HMI_CAN_*` |
| `CONFIG_CONTROLLER_SD_ENABLE` | `n` | своя microSD на контроллере (SPI), если панели с TF нет |
| `CONFIG_LOOP_VERIFY_ENABLE` | `y` | проверка контура датчик → регулятор → исполнитель |
| `CONFIG_EQ_LOCK_ENABLE` | `y` | блокировка равновесия на этапах ректификации |

`CONFIG_CONTROLLER_SD_ENABLE=y` включает `main/core/sd_resilience.c`:
контроллер работает без IO/CAN-узла, карта монтируется локально, пути
`/sdcard/...` остаются прежними. Включать только при отсутствии HMI-панели
с TF-картой — иначе два владельца хранилища конфликтуют.

## 8. Размеры и запас

Ориентиры для текущей сборки:

| Образ | Размер | Слот |
|---|---:|---:|
| `autopilot_v2.bin` | ≈2,82 МБ (`0x2AFE20` = 2 817 568 байт) | 3 МиБ (`0x300000`, OTA) |
| `assets.bin` | 1,0 МиБ | 1 МиБ (`assets`) |
| bootloader | ≈23 КБ (`0x5A90`) | — |
| `hmi_panel.bin` | ≈2,5 МБ | 3 МиБ |

Запас app-раздела контроллера около 10% (`0x501E0` байт), bootloader — 29%,
панели — около 20%. При добавлении функций проверяйте `idf.py size` и
`idf.py -C firmware_hmi_project size` и не превышайте размер слота.

## 9. CI

CI (`.github/workflows/build.yml`) собирает контроллер (`firmware (esp32s3)`)
и HMI-панель (`hmi-firmware`, артефакт `autopilot-hmi-<sha>`), запускает
модульные тесты в QEMU, cppcheck, host-тесты, E2E-тесты PWA на
`ubuntu-24.04` и проверки генераторов (`gen_api_docs.py --check`,
`gen_route_policy.py --check`, `gen_version_header.py --check`,
`check_versions.py --check`, `gen_design_tokens.py`, `gen_screen_tree_html.py`).
Сборка Windows-приложения (`app.yml`) и релиз (`release.yml`) выполняются по
тегу `v*` или вручную через `workflow_dispatch`; Android (`android.yml`) —
ещё и на PR, если менялся `android/**`.

Локальная проверка ссылок:

```bash
npx markdown-link-check -q docs/**/*.md README.md USER_GUIDE.md
```

## 10. Чек-лист перед коммитом

1. `idf.py build` — зелёный.
2. `build/assets.bin` существует и ровно 1 МиБ.
3. `idf.py -C firmware_hmi_project build` — зелёный, `hmi_panel.bin` на месте.
4. Версия обновлена в `VERSION.json`, затем `python tools/gen_version_header.py --write`;
   `python tools/check_versions.py --check` без расхождений.
5. `CACHE_NAME` в `littlefs/sw.js` обновлён (иначе старая оболочка).
6. Ссылки в документации не битые.
7. В diff нет ключей, токенов и паролей.
