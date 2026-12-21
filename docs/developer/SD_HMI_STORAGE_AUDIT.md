# SD/HMI storage audit (controller `main` @ 76b3a52)

Дата аудита: 2026-11-29 (исторический снимок). Цель: зафиксировать состояние миграции `SD контроллера -> HMI TF`, риски совместимости и план контракта. Статусы ниже приведены к релизу V1.0.1 (контроллер) / 0.9.6-hmi1 (HMI) / протокол 2.0.0: миграция выполнена, PR A/B/C/D1/D2/E закрыты. Контроллер headless (`CONFIG_HMI_EXTERNAL_UI=y`), панель подключена по CAN/TWAI (`HMI_POLL_MS=200`, 3 пропущенных ответа = 0.6 с). Канонический контракт — [HMI_DATA_SERVICE_CONTRACT.md](HMI_DATA_SERVICE_CONTRACT.md).

> Исторический документ: версии ниже — на момент аудита. Актуальные версии
> см. в [`VERSION.json`](../../VERSION.json).

## Текущее решение

- **Контроллер** — IO/CAN-узел. Локальная SD на контроллере отключена в runtime.
- **HMI TF** — источник истины для content/logs/history/recipes/help/lessons/tests/screenshots/db (состояние после миграции).
- **CAN** — управление/телеметрия/малые сообщения; не подходит для полного file/DB/content serving.

## Фактические точки в коде

### 1) Controller storage gate (уже enforced)

| Область | Файлы | Поведение | Статус |
|---|---|---|---|
| Storage API | `main/core/storage.c`, `main/core/storage.h` | `/sdcard/*` read/write отклоняются при отключённой SD; `storage_sd_ready()` отражает локальную SD контроллера. | Gate сохранён; обходить его нельзя. |
| SD content | `main/core/sd_content.c`, `main/core/sd_content.h` | Каталоги `/sdcard/help|recipes|lessons|schemes|calc|lang|images` считаются legacy controller paths; при `!storage_sd_ready()` операции недоступны. | PR E: UI/FOTA больше не обещают старые пути. |
| DB | `main/db/db_manager.c`, `main/verify/verify_db.c` | DB пути на `/sdcard/autopilot.db`; init отключён, если SD не ready. | PR D2/E: remote data service на HMI и явный degraded mode на контроллере. |
| Config backup | `main/core/config_backup.c` | Экспорт/импорт по `/sdcard/*` отклоняется (storage owner HMI). | PR E: legacy-путь закрыт, backup через HMI TF / клиент. |

### 2) Web/API compatibility layer (контракт зафиксирован)

| Endpoint/область | Файлы | Текущее поведение | Что сделано |
|---|---|---|---|
| `/api/storage/status` | `main/web/web_api.c` | Возвращает `storage_owner=hmi_tf`, `storage_migrated_to_hmi=true`, состояние controller SD/DB/verify DB, note про HMI TF source of truth. | Контракт стабилизирован для PWA/конфигуратора/Android; добавлены `capabilities.*` и `data_service.base_url`. |
| `/api/preflight` | `main/web/web_api.c` | `sd` отражает локальную SD контроллера; есть `sd_migrated_to_hmi=true`. | Семантика `sd` (legacy local SD) зафиксирована отдельно от `hmi_storage`; `sd` не признак владельца bulk. |
| `/api/maint/db` | `main/web/web_api.c` | При DB not ready — `409` с `storage_owner=hmi_tf`; backup/vacuum/export используют legacy `/sdcard/...` и помечаются как controller paths. | PR E: legacy-пути отклоняются с machine-readable reason; экспорт/backup доступны через HMI data service. |
| `/api/config/export|import` | `main/web/web_api.c` | Ошибки/ограничения возвращают `storage_owner=hmi_tf`. | PR E: legacy `/sdcard` закрыт; backup хранится на HMI TF или скачивается клиентом, ответы содержат `code`/`reason`. |
| Recipes API | `main/web/web_api.c` | Ошибка unknown recipe содержит `storage_owner=hmi_tf, storage_migrated_to_hmi=true`. | Единый источник — HMI TF; на контроллере осталось выполнение рецепта и явный pending-recipe канал. |

### 3) Legacy content/runtime consumers

| Область | Файлы | Статус в снимке | Результат миграции |
|---|---|---|---|
| Help/Lessons/Schemes UI | `main/ui/ui_help.c`, `main/ui/ui_screens.c`, `main/core/help_db.*` | Legacy `/sdcard/...` ссылки/пути; контент должен жить на HMI TF. | Контроллер не читает TF напрямую; HMI показывает локально, контроллер получает метаданные/команды. |
| Content SD (`sd_content`) | `main/core/sd_content.c` | Чтение `/sdcard/{help,recipes,lessons,schemes,calc,lang,images}` без central guard. | Все операции проходят через `storage_controller_local_path_available()`; при отключённой локальной SD модуль гарантированно возвращает «нет контента». |
| Recipes/learning/menu | `main/core/recipes_db.h`, `main/core/learning.c`, `main/core/menu_callbacks.c`, `main/core/menu_validator.c` | Смешение legacy путей и controller DB export. | Разделено: выполнение рецепта на контроллере, хранение/редактирование на HMI TF. |
| Lua scripts | `main/script/lua_engine.c`, `main/script/lua_engine.h` | Legacy `PATH_SCRIPTS_SD=/sdcard/scripts`, фактически ограничение пути; SD disabled. | `/lfs/scripts` остался controller-local; HMI TF scripts — только через явный deploy/import, не прямой `/sdcard`. |
| OTA SD | `main/ota/ota_sd.c`, `main/ui/ui_fota.c`, `main/core/menu_tree.c` | Ищет `/sdcard/firmware` или `/sdcard`; в меню был пункт «Из SD». | Пункт меню и экран выбора файла удалены; канал прошивки — OTA из релиза, USB/веб-загрузка. Низкоуровневый `fota_flash_from_sd()` оставлен только для явного конфиг-пути. |
| Events/log paths | `main/core/events.c`, `main/config.h` | Константы PATH_* всё ещё `/sdcard/...`. | Константы сохранены как legacy, но доступ централизованно закрыт; namespace различаются в контракте. |

### 4) HMI side (foundation реализована)

| Область | Файлы | Статус |
|---|---|---|
| HMI data store | `firmware_hmi_project/main/hmi_data_store.c/.h` | `storage_owner=hmi_tf`, manifest refresh, controller storage snapshot fields. |
| HMI data service | `firmware_hmi_project/main/hmi_data_service.c` | Реализованы `status`, `manifest`, `file`, `logs`, `db/export`, `db/backup`, `wifi` по Wi-Fi HTTP. |
| HMI storage mount | `firmware_hmi_project/main/hmi_storage.h` | `HMI_SD_MOUNT_POINT "/sdcard"` локально для HMI TF — это нормально, это **HMI-local** mount, не controller SD. |

Важно: одинаковый путь `/sdcard` на HMI и legacy controller — источник путаницы в документации/коде. В контракте явно различаются `controller_local:/sdcard` (отключён) и `hmi_tf:/...` / `hmi_local:/sdcard`.

## Документация/контракты (синхронизировано)

- Канонический контракт: [HMI_DATA_SERVICE_CONTRACT.md](HMI_DATA_SERVICE_CONTRACT.md). Он заменил планировавшийся `SD_HMI_MIGRATION.md` (такого файла в репозитории нет), этот аудит остаётся историческим входом для контракта.
- `docs/developer/API.md` — описание SD-off/HMI TF приведено к контракту.
- `docs/developer/C_API.md`, `CODE_STRUCTURE.md`, `MONOREPO.md` — legacy `/sdcard` и generate_sdcard.py упоминания сохранены как исторические/controller-disabled.
- `docs/user/FIRST_BOOT_HMI.md`, `docs/service/SERVICE_MANUAL.md` — рабочие сценарии используют HMI TF и Wi-Fi data service; локальная SD контроллера не ожидается.

## Риски и итог устранения

1. **Двойная семантика `/sdcard`**: на контроллере legacy отключён, на HMI — локальная точка монтирования TF. Решено явными namespace-именами `controller_local` / `hmi_tf` / `hmi_local` в API и контракте.
2. **DB/history/export**: операции web API на контроллере недоступны, но модель зафиксирована — HMI data service (`db/export`, `db/backup`) плюс явный отказ `409` с `db_op_not_supported_on_controller` на контроллере.
3. **File/content serving**: CAN остаётся только для управления/телеметрии; выбран и реализован Wi-Fi HTTP сервис на HMI, bulk идёт напрямую клиент ↔ HMI, контроллер проксирует только мелкие метаданные.
4. **OTA SD / scripts / recipes**: PR E убрал обещания локальной SD из UI/FOTA; `/lfs/scripts` — controller-local, рецепты хранятся на HMI TF.
5. **Совместимость клиентов**: PR D1 — PWA, конфигуратор и Android опираются на `/api/storage/status` и capability-флаги, а не на угадывание по `sd_ready`.

### Выполнено: capability-адаптеры клиентов (PR D1)

- PWA: `littlefs/js/storage-status.js` нормализует ответ `/api/storage/status`; страница «Состояние» показывает владельца, транспорт и причину degraded, а строку `SD` больше не смешивают с HMI TF.
- Конфигуратор Windows: `tools/configurator/storage.py` + `DeviceClient.storage_status()`; card «Состояние устройства» показывает capability-сводку и причину недоступности bulk.
- Android: `StorageCapabilities`, `ControllerParser.storageStatus()`, методы `storageStatus()` в HTTP/demo-клиентах; maintenance-операции не пытаются писать в контроллер, если bulk недоступен.
- Клиенты Summary принимают `bulk_transfer` как строку (`available`) и как объект, `auth` — как строку и как объект `{"type","required"}`.

## План миграции (выполнен)

Исторический план от 2026-11-29; все этапы закрыты в V1.0.1 / HMI 0.9.6-hmi1.

### PR A — Contract & capability flags — выполнено

- Задокументирован контракт storage capabilities:
  - `storage_owner`: `hmi_tf | controller_local | none`
  - `controller_sd_ready`, `hmi_tf_ready`, `controller_db_ready`, `hmi_db_proxy_ready`
  - `paths_namespace`: `controller_local`, `hmi_tf`
- Обновлены `/api/storage/status`, документация, PWA и client typings.
- Существующие поля сохранены, новые добавлены аддитивно через compatibility alias.

### PR B — Web API compatibility cleanup — выполнено

- В `maint/db`, `config export/import`, `recipes`, `preflight` возвращается единый объект `storage`/capabilities.
- Если операция невозможна на контроллере, возвращаются `501 Not Implemented` или `409 Conflict` с machine-readable reason `storage_migrated_to_hmi`; клиенты обновлены в PR D1.
- Добавлены audit log reason codes.

### PR C — HMI data service contract — выполнено

- Определён минимальный сервис HMI TF (локально на HMI): manifest, recipes, help/lessons, logs/history, backups.
- Выбран транспорт controller/PWA -> HMI: HTTP по Wi-Fi LAN / прямое AP HMI; USB — дополнительный канал. CAN исключён для bulk.
- Модель auth пересмотрена: API-ключ сервиса HMI удалён; доступ ограничен локальной сетью, CORS allowlist и проверкой клиента setup AP для записи.

### PR D — Targeted runtime cleanup (PR D1/D2) — выполнено

- Отключены/скрыты `ota_sd`, экспорт с controller `/sdcard` и legacy UI-пути.
- Введена централизованная проверка хранилища вместо прямых обращений к константам `PATH_*`.

### PR E — gated cleanup legacy controller `/sdcard` (выполнено)

- Введён `storage_controller_local_path_available()`: legacy-путь контроллера `/sdcard/...` признаётся недоступным централизованно; `storage_write_file()`/`storage_read_file()` используют эту проверку.
- `/api/config/export`, `/api/config/import` и `/api/maint/db` при попытке работать с legacy-путями возвращают `409` с `code`/`reason`/`storage{}` вместо двусмысленного успеха или общей ошибки. Для DB операций код `db_op_not_supported_on_controller`.
- `/api/help` при отсутствии статьи возвращает machine-readable `content_migrated_to_hmi`.
- UI-меню и FOTA экран больше не обещают экспорт/backup/прошивку с локальной SD контроллера; действия перенаправлены на HMI TF.
- Локальная SD HMI (`firmware_hmi_project/main/hmi_storage.h`, `/sdcard` на стороне HMI) не изменялась.

## Проверки для следующих изменений

- `python -m py_compile tools/configurator/gui.py` (если затронут конфигуратор).
- Host/unit tests, затронутые web/storage/db контрактами.
- `idf.py build` только в корректном окружении/пути без кириллицы (не запускать из этой папки).
- Для железа: boot log, `/api/storage/status`, `/api/preflight`, отсутствие `ESP_ERR_NO_MEM`, provisioning/AP, watchdog/I2C. Полный чеклист — [HMI_SD_VALIDATION.md](HMI_SD_VALIDATION.md); команды в COM-порт отправляются только после явного подтверждения.

## Критерий готовности миграции (достигнут)

- Ни один runtime путь контроллера не предполагает локальную SD как источник истины.
- PWA/конфигуратор/Android получают capabilities из API и работают в degraded/remote mode предсказуемо.
- HMI TF сервис закрывает content/logs/history/backup сценарии (`status`, `manifest`, `file`, `logs`, `db/export`, `db/backup`, `wifi`).
- Совместимость зафиксирована: контроллер V1.0.1, HMI 0.9.6-hmi1, протокол CAN HMI 2.0.0; опрос `HMI_POLL_MS=200` (3 пропущенных ответа = 0.6 с).
