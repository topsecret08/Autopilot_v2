# SD/HMI storage audit (controller `main` @ 76b3a52)

Дата аудита: 2026-11-29. Цель: зафиксировать фактическое состояние миграции `SD контроллера -> HMI TF`, риски совместимости и безопасный план следующего контракта.

## Текущее решение

- **Контроллер** — IO/CAN-узел. Локальная SD на контроллере отключена в runtime.
- **HMI TF** — источник истины для content/logs/history/recipes/help/lessons/tests/screenshots/db (целевое состояние).
- **CAN** — управление/телеметрия/малые сообщения; не подходит для полного file/DB/content serving.

## Фактические точки в коде

### 1) Controller storage gate (уже enforced)

| Область | Файлы | Поведение | Риск |
|---|---|---|---|
| Storage API | `main/core/storage.c`, `main/core/storage.h` | `/sdcard/*` read/write отклоняются при отключённой SD; `storage_sd_ready()` отражает локальную SD контроллера. | Низкий, но любой новый код должен не обходить gate. |
| SD content | `main/core/sd_content.c`, `main/core/sd_content.h` | Каталоги `/sdcard/help|recipes|lessons|schemes|calc|lang|images` считаются legacy controller paths; при `!storage_sd_ready()` операции недоступны. | Средний: UI/web могут ожидать старые пути. |
| DB | `main/db/db_manager.c`, `main/verify/verify_db.c` | DB пути на `/sdcard/automatika.db`; init отключён, если SD не ready. | Высокий для истории/verify: нужен remote data service или явный degraded mode. |
| Config backup | `main/core/config_backup.c` | Экспорт/импорт по `/sdcard/*` отклоняется (storage owner HMI). | Средний: нужен HMI TF путь/прокси. |

### 2) Web/API compatibility layer (частично оформлен)

| Endpoint/область | Файлы | Текущее поведение | Что нужно |
|---|---|---|---|
| `/api/storage/status` | `main/web/web_api.c` | Возвращает `storage_owner=hmi_tf`, `storage_migrated_to_hmi=true`, состояние controller SD/DB/verify DB, note про HMI TF source of truth. | Стабилизировать как контракт для PWA/конфигуратора/Android. |
| `/api/preflight` | `main/web/web_api.c` | `sd` отражает локальную SD контроллера; есть `sd_migrated_to_hmi=true`. | Явно документировать семантику поля `sd` (legacy local SD) vs `hmi_storage`. |
| `/api/maint/db` | `main/web/web_api.c` | При DB not ready — `409` с `storage_owner=hmi_tf`; backup/vacuum/export используют legacy `/sdcard/...` и помечаются как controller paths. | Перевести операции на HMI data service; оставить compatibility ответ с `migrated` метаданными. |
| `/api/config/export|import` | `main/web/web_api.c` | Ошибки/ограничения возвращают `storage_owner=hmi_tf`. | Определить, где хранится backup: HMI TF, клиент, или контроллер `/lfs` только для малого конфига. |
| Recipes API | `main/web/web_api.c` | Ошибка unknown recipe содержит `storage_owner=hmi_tf, storage_migrated_to_hmi=true`. | Нужен единый источник рецептов (HMI TF) и read-only proxy/кэш стратегия. |

### 3) Legacy content/runtime consumers

| Область | Файлы | Статус | План |
|---|---|---|---|
| Help/Lessons/Schemes UI | `main/ui/ui_help.c`, `main/ui/ui_screens.c`, `main/core/help_db.*` | Legacy `/sdcard/...` ссылки/пути; контент должен жить на HMI TF. | Контроллер не должен читать TF напрямую; HMI показывает локально, контроллер получает метаданные/команды. |
| Recipes/learning/menu | `main/core/recipes_db.h`, `main/core/learning.c`, `main/core/menu_callbacks.c`, `main/core/menu_validator.c` | Смешение legacy путей и controller DB export. | Разделить: runtime recipe execution на контроллере vs хранение/редактирование на HMI. |
| Lua scripts | `main/script/lua_engine.c`, `main/script/lua_engine.h` | Legacy `PATH_SCRIPTS_SD=/sdcard/scripts`, фактически ограничение пути; SD disabled. | Оставить `/lfs/scripts` как controller-local, HMI TF scripts — через явный deploy/import, не прямой `/sdcard`. |
| OTA SD | `main/ota/ota_sd.c` | Ищет `/sdcard/firmware` или `/sdcard`. | Для контроллера SD-off: отключить/скрыть или перевести на HMI TF/USB/OTA URL; не обещать локальный `/sdcard`. |
| Events/log paths | `main/core/events.c`, `main/config.h` | Константы PATH_* всё ещё `/sdcard/...`. | Не менять массово без аудита всех потребителей; ввести абстракцию storage target/provider. |

### 4) HMI side (foundation есть)

| Область | Файлы | Статус |
|---|---|---|
| HMI data store | `firmware_hmi_project/main/hmi_data_store.c/.h` | Есть `storage_owner=hmi_tf`, manifest refresh, controller storage snapshot fields. |
| HMI storage mount | `firmware_hmi_project/main/hmi_storage.h` | `HMI_SD_MOUNT_POINT "/sdcard"` локально для HMI TF — это нормально, это **HMI-local** mount, не controller SD. |

Важно: одинаковый путь `/sdcard` на HMI и legacy controller — источник путаницы в документации/коде. В контрактах нужно явно различать `controller_local:/sdcard` (disabled) и `hmi_tf:/...` / `hmi_local:/sdcard`.

## Документация/контракты, которые нужно синхронизировать

- `docs/developer/API.md` — уже частично описывает SD-off/HMI TF.
- `docs/developer/C_API.md`, `CODE_STRUCTURE.md`, `MONOREPO.md` — содержат legacy `/sdcard` и generate_sdcard.py следы.
- `docs/user/FIRST_BOOT_HMI.md`, `docs/service/SERVICE_MANUAL.md` — operational docs, нужно убедиться, что пути/ожидания соответствуют HMI TF.
- `docs/developer/SD_HMI_MIGRATION.md` — если есть/будет, сделать каноническим контрактом; этот аудит — вход для него.

## Проблемы/риски

1. **Двойная семантика `/sdcard`**: на контроллере disabled legacy, на HMI — локальная точка монтирования TF. Нужны явные namespace-имена в API/доках.
2. **DB/history/export**: web API exposes operations, but controller DB unavailable. Сейчас часть ответов корректно degraded; нужна цельная модель: либо HMI service proxy, либо explicit "not available on controller".
3. **File/content serving**: PWA/web не могут прозрачно читать HMI TF через текущий CAN. Нужен отдельный транспорт (Wi-Fi/HTTP proxy to HMI, USB, sync service) — решение не принято.
4. **OTA SD / scripts / recipes**: legacy features выглядят доступными по путям/константам. Нужен feature audit и UI gating.
5. **Совместимость клиентов**: Android/PWA/configurator должны опираться на `/api/storage/status` и явные capability flags, не на угадывание по `sd_ready`.

### Выполнено: capability-адаптеры клиентов (PR D1)

- PWA: `littlefs/js/storage-status.js` нормализует ответ `/api/storage/status`; страница «Состояние» показывает владельца, транспорт и причину degraded, а строку `SD` больше не смешивают с HMI TF.
- Конфигуратор Windows: `tools/configurator/storage.py` + `DeviceClient.storage_status()`; card «Состояние устройства» показывает capability-сводку и причину недоступности bulk.
- Android: `StorageCapabilities`, `ControllerParser.storageStatus()`, методы `storageStatus()` в HTTP/demo-клиентах; maintenance-операции не пытаются писать в контроллер, если bulk недоступен.
- Клиенты Summary принимают `bulk_transfer` как строку (`available`) и как объект, `auth` — как строку и как объект `{"type","required"}`.

## Безопасный план (следующие PR)

### PR A — Contract & capability flags (без изменения поведения)

- Документировать контракт storage capabilities:
  - `storage_owner`: `hmi_tf | controller_local | none`
  - `controller_sd_ready`, `hmi_tf_ready`, `controller_db_ready`, `hmi_db_proxy_ready`
  - `paths_namespace`: `controller_local`, `hmi_tf`
- Обновить `/api/storage/status` и docs/PWA/client typings.
- Не менять существующие поля без compatibility alias.

### PR B — Web API compatibility cleanup

- В `maint/db`, `config export/import`, `recipes`, `preflight` вернуть единый объект `storage`/capabilities.
- Где операция невозможна на контроллере — `501 Not Implemented` или `409 Conflict` с machine-readable reason `storage_migrated_to_hmi`, но только после обновления клиентов.
- Добавить audit log reason codes.

### PR C — HMI data service contract

- Определить минимальный сервис HMI TF (локально на HMI): manifest, recipes, help/lessons, logs/history, backups.
- Выбрать транспорт controller/PWA -> HMI: HTTP over Wi-Fi LAN / direct HMI AP / USB. CAN исключить для bulk.
- Зафиксировать auth model (reuse API key/session, device pairing).

### PR D — Targeted runtime cleanup

- После принятия контракта: убрать/зафичефлагить `ota_sd`, controller `/sdcard` exports, legacy UI paths.
- Ввести storage provider abstraction для PATH_* constants.

### Выполнено: gated cleanup legacy controller `/sdcard` (PR E)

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

## Критерий готовности миграции

- Ни один runtime путь контроллера не предполагает локальную SD как источник истины.
- PWA/конфигуратор/Android получают capabilities из API и работают в degraded/remote mode предсказуемо.
- HMI TF сервис закрывает content/logs/history/backup сценарии, подтверждённые на железе.
