# ТЗ. Работа в GitHub с двумя прошивками (дисплей и контроллер) в одном проекте

Версия: 1.0
Дата: 2026-11-24
Статус: проект
Связано с: `docs/developer/RS485_PROTOCOL.md` (CAN_HMI)

> Документ вырос из ТЗ. Актуальны структура (раздел 3), локальные команды
> (7.1) и релиз (9.2–9.3); разделы 7.2–7.3, 8 и 14 — проектные требования и
> история внедрения (часть ещё не реализована: OTA панели, выбор платы в
> конфигураторе). Состав релиза — [`docs/RELEASES.md`](../RELEASES.md).

---

## 1. Назначение

Организовать разработку, сборку, тестирование и релизы двух независимых ESP-IDF-прошивок в одном GitHub-репозитории:

1. **Controller** — существующая прошивка Autopilot (ядро управления, датчики, PID, safety, REST/MQTT/OTA).
2. **HMI** — новая прошивка для Waveshare ESP32-S3-Touch-LCD-7 (LVGL 8.4, 800×480, GT911, CAN/TWAI-пульт + резервный Wi‑Fi AWH2).

> Документ содержит исторические сведения о ранней версии 2.3.0. Актуальные
> версии и совместимость — `VERSION.json`, `CHANGELOG.md`, `docs/COMPATIBILITY.md`;
> актуальный протокол — `protocol/README.md` и `docs/developer/RS485_PROTOCOL.md`.

Обе прошивки живут в одном репозитории, но **собираются, версионируются, прошиваются и обновляются раздельно**.

---

## 2. Исходное состояние и принятое решение

### 2.1. Что есть сейчас

- Репозиторий `topsecret08/Autopilot_v2` — один ESP-IDF-проект в корне:
  - `CMakeLists.txt`, `main/`, `components/`, `sdkconfig.defaults`, `partitions.csv`;
  - `idf.py build` в корне собирает `autopilot_v2.bin`.
- CI: `.github/workflows/build.yml`, `release.yml`, `app.yml`, `android.yml`, `codeql.yml`.
- Контейнер сборки: `espressif/idf:v5.3.2`.
- Релиз по тегу `v*` публикует:
  - `autopilot-<версия>.zip`, `Autopilot-<версия>.exe`, `Autopilot-<версия>.apk`,
  - `build-info.json`, `sbom.spdx.json`, `SHA256SUMS*.txt`.
- Версия прошивки: `V2.3.0`, app-раздел почти заполнен (3% свободно).

### 2.2. Решение

**Монорепозиторий без переезда корневого проекта.**

- Корень остаётся **прошивкой контроллера** — это сохраняет все текущие пути, скрипты, конфигуратор и workflow-ы.
- HMI добавляется отдельным ESP-IDF-проектом `firmware_hmi_project/`; папка `firmware_hmi/` — генератор UI (дерево меню, превью, шрифты).
- Общий CAN-протокол выносится в `protocol/can_hmi/` и подключается к обоим проектам через `EXTRA_COMPONENT_DIRS`.
- **Git submodules не используются**: протокол меняется атомарно вместе с обеими сторонами, submodule создал бы рассогласование pin-ов.

### 2.3. Почему не менять структуру сразу

Переезд `main/`, `components/`, `littlefs/`, `tools/configurator/usb.py` в `firmware_controller/` сломает:

- относительные пути в `CMakeLists.txt` и `tools/`;
- `FLASH_PARTS` в конфигураторе;
- все существующие workflow-ы и документацию.

Поэтому переезд — отдельная фаза 2, не часть этого ТЗ.

---

## 3. Структура репозитория

```text
Autopilot_v2/
├─ CMakeLists.txt                 # НЕ трогаем: проект autopilot_v2 = controller
├─ main/                          # НЕ трогаем: код контроллера
├─ components/                    # НЕ трогаем: esp_sqlite3 и др.
├─ littlefs/, sdcard_src/         # PWA и исходники контента (целевое хранение — TF-карта HMI)
├─ partitions.csv
├─ sdkconfig.defaults
├─ test/                          # host + QEMU тесты контроллера
├─ tools/                         # конфигуратор, генераторы, импорт деталей
│
├─ firmware_hmi_project/          # второй ESP-IDF-проект (прошивка панели)
│  ├─ CMakeLists.txt              # project(autopilot_hmi)
│  ├─ sdkconfig.defaults          # LVGL 8.4, RGB 800x480, PSRAM
│  ├─ partitions.csv              # свой размер app (графика на панели)
│  ├─ main/
│  │  ├─ main.c
│  │  ├─ hmi_can.c/.h             # CAN master: POLL/CMD/ACK
│  │  ├─ hmi_data_service.c/.h    # HTTP data service, логи, рецепты
│  │  ├─ hmi_storage.c/.h         # TF-карта, manifest, импорт
│  │  ├─ hmi_wifi.c/.h            # STA + fallback AP
│  │  ├─ ui/                      # экраны 800x480
│  │  └─ ai/                      # экранные предикторы панели
│  ├─ components/
│  │  └─ waveshare_rgb_lcd_port/  # RGB, GT911, CH422G из примера Waveshare
│  └─ tests/                      # host-тесты протокола панели
│
├─ firmware_hmi/                  # генератор UI панели
│  ├─ ui_tree/menu_tree.json      # дерево экранов (источник)
│  ├─ tools/gen_ui.py             # генерирует ui_gen_content.c
│  ├─ main/ui/                    # прототип: метрики, домашний экран
│  └─ preview/                    # 10 превью 800x480 + потоки
│
├─ protocol/                      # общий источник истины
│  ├─ can_hmi/                    # CAN-протокол: can_hmi_proto.c/.h
│  ├─ wifi_hmi/                   # Wi-Fi/HMI протокол: wifi_hmi_proto.c/.h
│  ├─ generated/protocol_version.h# ГЕНЕРИРУЕТСЯ из VERSION.json
│  └─ tools/gen_protocol_version.py
│
├─ docs/
│  ├─ developer/MONOREPO.md       # устройство монорепозитория
│  ├─ developer/RS485_PROTOCOL.md # CAN_HMI: формат кадра, ID, обмен
│  ├─ developer/RELEASING.md      # пошаговый релиз
│  ├─ COMPATIBILITY.md            # матрица совместимости
│  └─ FLASHING.md                 # какой bin куда прошивать
│
├─ VERSION.json                   # единый манифест версий
└─ .github/
   ├─ CODEOWNERS
   ├─ PULL_REQUEST_TEMPLATE.md
   └─ workflows/
      ├─ build.yml                # контроллер + HMI + тесты
      ├─ release.yml              # zip, hmi_panel.bin, SBOM, подпись
      ├─ app.yml                  # Windows-конфигуратор
      ├─ android.yml              # APK
      └─ codeql.yml               # CodeQL
```

Правила:

1. `firmware_hmi_project/` — **полноценный проект**, а не подпапка `main/`. У него свой `sdkconfig`, свой `build/`, своя таблица разделов.
2. `protocol/` — **не копируется** в оба проекта. Подключается через CMake:
   ```cmake
   set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../protocol/can_hmi")
   ```
3. `project()` в HMI называется `autopilot_hmi`. Это попадёт в `esp_app_desc` и защитит от перепрошивки не того устройства.
4. Папки `build/` и `firmware_hmi_project/build/` обе игнорируются `.gitignore`.

---

## 4. Версионирование и совместимость

### 4.1. Единый манифест `VERSION.json`

```json
{
  "schema": 1,
  "generated": "2026-11-26",
  "repository": "topsecret08/Autopilot_v2",
  "controller": {
    "name": "autopilot_v2",
    "version": "V2.3.0",
    "tag": "v2.3.0",
    "target": "esp32s3",
    "path": "."
  },
  "hmi": {
    "name": "autopilot_hmi",
    "version": "2.3.0",
    "tag": "v2.3.0",
    "target": "esp32s3",
    "path": "firmware_hmi_project",
    "display": "Waveshare ESP32-S3-Touch-LCD-7, RGB 800x480, GT911"
  },
  "protocol": {
    "version": "2.3.0",
    "path": "protocol",
    "component": "can_hmi"
  },
  "compatibility": {
    "controller_min": "V2.3.0",
    "hmi_min": "2.3.0",
    "protocol": "2.3.0"
  }
}
```

### 4.2. Правила версий

| Объект | Правило |
|---|---|
| Продукт / тег GitHub | `v2.3.0` — релиз контроллера; `v2.3.0` — релиз HMI |
| Контроллер | семвер, текущая версия `V2.3.0` |
| HMI | **независимый семвер**, текущая версия `2.3.0` |
| Протокол CAN | семвер, текущая версия `2.3.0` |
| Хотфикс только HMI | новый тег `v2.3.1`, в манифесте меняется только `hmi.version` |
| Хотфикс только контроллера | новый тег `v2.3.1`, меняется только `controller.version` |

### 4.3. Генерация заголовка

`protocol/tools/gen_protocol_version.py` читает `VERSION.json` и пишет:

```c
// protocol/generated/protocol_version.h — НЕ редактировать вручную
#define HMI_PROTO_VERSION_MAJOR 2
#define HMI_PROTO_VERSION_MINOR 3
#define HMI_PROTO_VERSION_PATCH 0
#define HMI_PROTO_VERSION_STR   "2.3.0"
```

CI проверяет: если заголовок отличается от сгенерированного — сборка падает.

### 4.4. Матрица совместимости

`docs/COMPATIBILITY.md` — обязательная таблица:

| HMI | Контроллер | Протокол | Статус |
|---|---|---|---|
Актуальная матрица совместимости — в [`docs/COMPATIBILITY.md`](../COMPATIBILITY.md).
Автоматической блокировки по несовпадению мажорной версии в текущем коде нет:
версии доступны через `GET_CONFIG`/`VERSION` для диагностики, а несовместимые
команды отклоняются контроллером с кодом `CAN_HMI_ERR_*`. Для новых функций
(AWH2/RESULT, тест выходов с маркером `0xA7`) обновляйте обе платы.

---

## 5. Ветки, коммиты и Pull Request

### 5.1. Ветки

| Ветка | Назначение |
|---|---|
| `main` | единственная стабильная. Релизы только отсюда |
| `feat/hmi-<имя>` | изменения в `firmware_hmi_project/` и `firmware_hmi/` |
| `feat/ctrl-<имя>` | изменения только в контроллере |
| `feat/can-hmi-<имя>` | изменения в `protocol/` и обеих сторонах одновременно |
| `fix/hmi-<имя>`, `fix/ctrl-<имя>` | hotfix по аналогии |

Запрещены долгоживущие ветки `hmi` и `controller` — они гарантированно расходятся с `main`.

### 5.2. Префиксы коммитов

```
[ctrl]   ...   только контроллер
[hmi]    ...   только HMI-прошивка
[proto]  ...   общий протокол / VERSION.json
[ci]     ...   workflow
[docs]   ...   документация
[tools]  ...   скрипты сборки/прошивки
```

Пример: `[proto] обновить протокол CAN до 2 и обе прошивки`.

### 5.3. Pull Request

Шаблон `.github/PULL_REQUEST_TEMPLATE.md`:

```markdown
## Что затронуто
- [ ] controller (main/)
- [ ] hmi (firmware_hmi_project/)
- [ ] protocol (protocol/)
- [ ] ci/docs/tools

## Версии
- [ ] VERSION.json обновлён (если менялась версия/протокол)
- [ ] docs/COMPATIBILITY.md обновлён
- [ ] protocol_version.h сгенерирован заново

## Проверки
- [ ] controller-firmware зелёный
- [ ] hmi-firmware зелёный
- [ ] protocol-tests зелёный
- [ ] тестовые векторы добавлены при изменении кадра

## Прошивка
- [ ] Описано, куда прошивать новый bin (контроллер / HMI / оба)
```

### 5.4. CODEOWNERS

```text
/main/                     @topsecret08
/components/               @topsecret08
/firmware_hmi_project/     @hmi-maintainer
/protocol/                 @topsecret08 @hmi-maintainer
/VERSION.json              @topsecret08 @hmi-maintainer
/.github/workflows/        @topsecret08 @hmi-maintainer
/docs/COMPATIBILITY.md     @topsecret08 @hmi-maintainer
```

Правило: PR, меняющий `protocol/`, требует одобрения обоих владельцев.

---

## 6. Общий протокол как источник истины

### 6.1. Что лежит в `protocol/`

| Файл | Ответственность |
|---|---|
| `can_hmi/can_hmi_proto.h` | CAN IDs, константы `CMD`/`ACK`/флагов, структуры кадров |
| `can_hmi/can_hmi_proto.c` | упаковка/распаковка, `can_hmi_crc16()` (CRC-16/CCITT-FALSE, poly `0x1021`, init `0xFFFF`) |
| `wifi_hmi/wifi_hmi_proto.c/.h` | кадры Wi-Fi/HMI-обмена: AWH2 (явная длина) + чтение AWH1 |
| `generated/protocol_version.h` | версия протокола |
| `can_hmi/CMakeLists.txt` | компонент `can_hmi` |

Тесты кадра (CRC, LEN, SEQ, NODE, TYPE, timeout) — в
`firmware_hmi_project/tests/run_test_proto.sh` (host).

### 6.2. Подключение к контроллеру

В корневом `main/CMakeLists.txt`:

```cmake
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../protocol/can_hmi")
...
REQUIRES ... can_hmi
```

В `main/can_hmi.c` — только транспорт (TWAI, задача, диспетчер команд), **не своя CRC**.

### 6.3. Подключение к HMI

В `firmware_hmi_project/main/CMakeLists.txt` — так же:

```cmake
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../protocol/can_hmi")
...
REQUIRES ... can_hmi
```

### 6.4. Запреты

- ❌ Дублировать `can_hmi_crc16()` в двух прошивках.
- ❌ Хранить JSON-поля телеметрии сразу в двух `struct` без общего header.
- ❌ Менять формат кадра без bump `protocol.version` и обновления `docs/COMPATIBILITY.md`.
- ❌ Хранить пароли/API-ключи в `protocol/`.

---

## 7. Сборка и прошивка

### 7.1. Локальные команды

| Действие | Команда |
|---|---|
| Собрать контроллер | `idf.py set-target esp32s3 && idf.py build` |
| Собрать HMI | `idf.py -C firmware_hmi_project set-target esp32s3 && idf.py -C firmware_hmi_project build` |
| Собрать оба | обе команды выше по очереди (скрипта-обёртки нет) |
| Размеры | `idf.py size` / `idf.py -C firmware_hmi_project size` |
| Прошить контроллер | `Autopilot.exe` или `idf.py flash` |
| Прошить HMI | `idf.py -C firmware_hmi_project -p COMx flash monitor` |
| Тесты протокола | `bash firmware_hmi_project/tests/run_test_proto.sh` |
| Тесты Python | `python -m unittest discover -s tools/tests` |

Сборка из исходников в Windows-конфигураторе делает то же самое: страница
«Сборка из исходников» → «Собрать прошивку» / «Собрать HMI-панель».

### 7.2. Защита от перепрошивки

| Механизм | Реализация |
|---|---|
| `project()` | `autopilot_v2` vs `autopilot_hmi` → разные `esp_app_desc.project_name` |
| `board_id` | в `VERSION.json` и в NVS: `CTRL_BOARD_V1`, `WAVESHARE_7` |
| OTA guard | перед записью проверить `project_name` и `board_id` из манифеста |
| USB-конфигуратор | выпадающий список «Controller / HMI», не один общий `flash` |
| Имя bin | `autopilot_v2.bin` vs `hmi_panel.bin` — не взаимозаменяемы |

При несовпадении: `ESP_ERR_INVALID_ARG`, в лог `WRONG_FIRMWARE_FOR_BOARD`, обновление прервано, прежняя прошивка сохранена.

### 7.3. Разделы flash

- Контроллер: **не менять** `partitions.csv` в этом ТЗ (3 МБ слоты OTA, assets 1 МБ, storage 6 МБ).
- HMI: свой `firmware_hmi_project/partitions.csv` — `nvs`, `phy_init` и один
  `factory` 3 МБ; OTA на панели не используется, UI встроен в прошивку.
- OTA-пути на сервере обновлений:
  - `.../controller/manifest.json` → `autopilot_v2.bin`;
  - `.../hmi/manifest.json` → `hmi_panel.bin`.
- OTA контроллера **не должна** обновлять HMI и наоборот.

---

## 8. CI/CD в GitHub Actions

### 8.1. `build.yml` — обязательные job-ы

Сохранить существующие:

- `host-tests`
- `static-analysis`
- `python-tools-and-docs`
- `pwa-e2e`
- `config-matrix`
- `qemu-tests`

Добавить:

| job | Что делает |
|---|---|
| `controller-firmware` | существующий `firmware`, переименовать, artifact `controller-${sha}` |
| `hmi-firmware` | `idf.py -C firmware_hmi_project ...`, artifact `autopilot-hmi-<sha>` |
| `protocol-tests` | `pytest protocol/tests`, проверка тестовых векторов |
| `version-check` | сгенерировать `protocol_version.h`, сравнить, проверить `VERSION.json` |
| `compat-check` | проверить, что версии в `VERSION.json`, `docs/COMPATIBILITY.md` и прошивках совпадают |

Минимальный вид нового job-а:

```yaml
  hmi-firmware:
    name: hmi firmware (esp32s3)
    runs-on: ubuntu-latest
    container: espressif/idf:v5.3.2
    steps:
      - uses: actions/checkout@v4
      - name: Build HMI
        shell: bash
        run: |
          set -euo pipefail
          . "$IDF_PATH/export.sh"
          idf.py -C firmware_hmi_project set-target esp32s3
          idf.py -C firmware_hmi_project build
          idf.py -C firmware_hmi_project size | tee firmware_hmi_project/build/size.txt
      - uses: actions/upload-artifact@v4
        with:
          name: autopilot-hmi-${{ github.sha }}
          path: |
            firmware_hmi_project/build/hmi_panel.bin
            firmware_hmi_project/build/hmi_panel.elf
            firmware_hmi_project/build/hmi_panel.map
            firmware_hmi_project/build/bootloader/bootloader.bin
            firmware_hmi_project/build/partition_table/partition-table.bin
            firmware_hmi_project/build/size.txt
          if-no-files-found: error
```

### 8.2. Оптимизация по путям

Использовать `dorny/paths-filter@v3`:

```yaml
- uses: dorny/paths-filter@v3
  id: changes
  with:
    filters: |
      controller:
        - 'main/**'
        - 'components/**'
        - 'tools/**'
        - 'sdkconfig.defaults'
        - 'partitions.csv'
      hmi:
        - 'firmware_hmi_project/**'
      protocol:
        - 'protocol/**'
        - 'VERSION.json'
```

Правила:

- `protocol-tests` и `version-check` запускаются **всегда**.
- `controller-firmware` — при `controller` или `protocol`.
- `hmi-firmware` — при `hmi` или `protocol`.

### 8.3. Защита ветки `main`

- Обязательный PR, 1 одобрение.
- Обязательные проверки: `controller-firmware`, `hmi-firmware`, `protocol-tests`, `version-check`.
- Перед слиянием ветка должна быть актуальной.
- Без force push и прямых коммитов.

---

## 9. Релизы

### 9.1. Теги и артефакты релиза

Тег `v2.3.0` публикует GitHub Release с файлами:

```text
autopilot-v2.3.0.zip      # контроллер (release.yml)
Autopilot-v2.3.0.exe      # конфигуратор (app.yml)
Autopilot-v2.3.0.apk       # Android (versionName 2.3.0, versionCode 15)
hmi_panel.bin              # панель HMI (release.yml)
build-info.json            # из VERSION.json (release.yml)
sbom.spdx.json             # SBOM (release.yml)
SHA256SUMS.txt             # контроллер
SHA256SUMS-app.txt         # Windows-приложение
SHA256SUMS-apk.txt         # APK
```

Образ HMI панели `hmi_panel.bin` собирается в `release.yml`, входит в zip
релиза и прикрепляется отдельным файлом.

### 9.2. `release.yml`

1. `SOURCE_DATE_EPOCH` из `git log -1 --format=%ct` — одинаковое время для
   контроллера и панели.
2. Собрать контроллер (`idf.py build`), подписать OTA (`tools/sign_firmware.py`).
3. Собрать HMI (`idf.py -C firmware_hmi_project build`).
4. `tools/gen_release_metadata.py` → `build-info.json` + `sbom.spdx.json`.
5. Сложить в `dist/`: `autopilot_v2.bin`, bootloader, таблицу разделов,
   `ota_data_initial.bin`, `assets.bin`, `hmi_panel.bin`, `build-info.json`,
   `sbom.spdx.json`, `size.txt`; `SHA256SUMS.txt` по всем файлам.
6. Упаковать один zip `autopilot-<тег>.zip`; `hmi_panel.bin` дополнительно
   прикрепить отдельным файлом к релизу.
7. Опубликовать через `softprops/action-gh-release@v2`.

### 9.3. Проверка релиза

Перед публикацией CI проверяет:

- zip содержит `autopilot_v2.bin`, `assets.bin` и `hmi_panel.bin`;
- `build-info.json` содержит версии контроллера, HMI и протокола;
- `sha256` в `SHA256SUMS*.txt` совпадают с файлами;
- `sbom.spdx.json` валиден как SPDX.

### 9.4. Откат

- Откат контроллера: предыдущий `autopilot-<тег>.zip`, OTA с откатом.
- Откат HMI: предыдущий образ `hmi_panel.bin` (артефакт `autopilot-hmi-<sha>`).
- Откат протокола: только согласованно — вернуть обе прошивки к совместимой паре из `docs/COMPATIBILITY.md`.

---

## 10. Документация

| Файл | Содержание |
|---|---|
| `docs/developer/MONOREPO.md` | этот ТЗ, структура, правила работы |
| `docs/developer/RS485_PROTOCOL.md` | CAN IDs, бинарные кадры, телеметрия/команды |
| `docs/developer/RELEASING.md` | чек-лист релиза: bump → PR → tag → проверить ресурсы |
| `docs/COMPATIBILITY.md` | матрица версий прошивок и протокола |
| `docs/FLASHING.md` | таблица «плата → bin → команда» |
| `README.md` | добавить строку скачивания HMI рядом с контроллером |

Обязательное предупреждение в `README.md` и `docs/FLASHING.md`:

> Контроллер и HMI — разные прошивки для разных плат. Не прошивайте `hmi_panel.bin` в контроллер и наоборот. E-STOP и безопасность остаются на контроллере.

---

## 11. Тестирование и приёмка

### 11.1. Тесты

| Уровень | Что проверяем |
|---|---|
| Host `protocol/tests` | CRC, LEN, SEQ, NODE, TYPE, повреждённый кадр, таймаут |
| Host-тесты HMI | парсер telemetry, отображение экранов 800×480 |
| Host-тесты контроллера | существующие `test/host` + новый `can_hmi_dispatcher` |
| QEMU | существующие Unity-тесты контроллера |
| Bench | кабель 10 м, E-STOP, обрыв A/B, 24 ч CRC-счётчик |
| Release | zip + `hmi_panel.bin`, контрольные суммы |

### 11.2. Критерии приёмки

| Критерий | Значение |
|---|---|
| `build.yml` | все обязательные job-ы зелёные |
| `release.yml` | по тегу публикуются оба zip и manifest |
| Перекрёстная прошивка | отклоняется с `WRONG_FIRMWARE_FOR_BOARD` |
| Протокол | версия совпадает в обоих `build-info.json` |
| HMI без CAN | показывает «НЕТ СВЯЗИ», контроллер продолжает работу |
| Документация | `README`, `COMPATIBILITY`, `FLASHING` обновлены |
| OTA | оба канала обновляются независимо, rollback работает |

---

## 12. Роли и доступы

| Роль | Права |
|---|---|
| Owner | релизы, branch protection, секреты |
| Controller maintainer | PR в `main/`, `components/`, `tools/` |
| HMI maintainer | PR в `firmware_hmi_project/` |
| Protocol reviewer | обязателен на `protocol/` и `VERSION.json` |
| CI-бот | запись артефактов, публикация релиза по тегу |

---

## 13. Риски и митигация

| Риск | Митигация |
|---|---|
| Два `idf.py` в одном репо путают разработчика | явная папка проекта `-C firmware_hmi_project`, документ `MONOREPO.md` |
| Расхождение версий протокола | единый `VERSION.json` + генерация header + CI `version-check` |
| Прошивка HMI в контроллер | `project_name`, `board_id`, отдельные файлы `autopilot_v2.bin` / `hmi_panel.bin`, OTA guard |
| HMI-PR ломает контроллер | paths-filter + обязательные checks; протокол всегда проверяется |
| Раздувание релиза | один zip + `hmi_panel.bin`, artifact retention 30 дней |
| Потеря совместимости | `docs/COMPATIBILITY.md`, `PROTOCOL_VERSION` в ACK/PONG |
| Конфликт LVGL 8 (HMI) и удаление LVGL из контроллера | разные `sdkconfig.defaults`, разные `idf_component.yml` |

---

## 14. План внедрения

| Фаза | Работы | Результат |
|---|---|---|
| 0 | Зафиксировать `VERSION.json`, `docs/COMPATIBILITY.md`, CODEOWNERS, PR-шаблон | правила зафиксированы |
| 1 | Добавить `protocol/` и `can_hmi` компонент, golden tests | общий код протокола |
| 2 | Добавить `firmware_hmi_project/` со скелетом Waveshare + CAN | вторая прошивка собирается |
| 3 | Расширить `build.yml`: hmi-firmware, protocol-tests, version-check | CI видит обе прошивки |
| 4 | Добавить CAN-стек в контроллер, вырезать графику из сборки | контроллер получает ~0,4 МБ flash |
| 5 | `release.yml`: один zip + `hmi_panel.bin` отдельным файлом | один тег = обе прошивки |
| 6 | Обновить README/FLASHING/конфигуратор | пользователь понимает, что куда прошивать |
| 7 (опция) | Переезд контроллера в `firmware_controller/` | симметричная структура, после стабилизации |

---

## 15. Доставка

1. Настоящий ТЗ (`TZ_GITHUB_MONOREPO.md` → `docs/developer/MONOREPO.md`).
2. `VERSION.json` + `protocol/tools/gen_protocol_version.py` + `docs/COMPATIBILITY.md`.
3. `protocol/` с компонентом и тестами.
4. `firmware_hmi_project/` — второй ESP-IDF-проект, `firmware_hmi/` — генератор UI.
5. Обновлённые `.github/workflows/build.yml` и `.github/workflows/release.yml`.
6. Конфигуратор: сборка контроллера и HMI из исходников.
7. Протокол приёмки: логи CI, скриншот релиза с `hmi_panel.bin`, акт стендового теста.
