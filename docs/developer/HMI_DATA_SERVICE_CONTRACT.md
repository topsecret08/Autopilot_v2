# Контракт сервиса данных HMI TF

Статус: **актуальный контракт, реализован (PR C/D завершены)**. Назначение: зафиксировать соглашение о переносе владения контентом/логами/историей/backup на HMI TF при сохранении контроллера в роли узла IO/CAN. Версии: контроллер V2.3.0, HMI 2.3.0, протокол CAN HMI 2.3.0.

Состояние реализации:
- Мост discovery на контроллере реализован: `/api/storage/status` и настраиваемый `hmi_data_service_base_url`.
- На HMI реализованы endpoint'ы: `GET /api/hmi-storage/status`, `GET /api/hmi-storage/manifest`, `GET /api/hmi-storage/file?domain=&path=&offset=&len=`, `GET /api/hmi-storage/logs`, `GET /api/hmi-storage/db/export`, `POST /api/hmi-storage/db/backup` и `GET /api/hmi-storage/db/backup/:id`, `GET/POST /api/hmi-storage/wifi`, пошаговые загрузки `POST /api/hmi-storage/upload` и `PUT/POST/DELETE /api/hmi-storage/upload/<id>` (PR #165). Чтение файлов: списки доменов, защита от path traversal, порции ≤16 КБ, заголовки `X-HMI-File-Size`/`X-HMI-Offset`/`X-HMI-Length`, привязка к IP по событию Wi-Fi.
- Wi-Fi на HMI реализован: STA-креденшелы в NVS (`hmi_wifi`), подключение с повторами и fallback AP `Autopilot-HMI-Setup` (WPA2, случайный пароль в NVS `hmi_wifi/ap_pass`, показывается на экране HMI «Система → Клиенты»; AP выключается через 10 минут, повторно — только после перезагрузки), `GET/POST /api/hmi-storage/wifi` для статуса/настройки; менять флаг `write_enabled` можно только с клиента setup AP. Полноценного captive-портала provisioning пока нет.
- Ключ сервиса HMI удалён: HMI data service не хранит и не проверяет API-ключ, контроллер не хранит `hmi_ds_key` и не передаёт ключ в `/api/hmi/access`. Старые NVS-записи `hmi_ds/api_key` и `hmi_ds/auth_req` не читаются.

## Контекст

- Контроллер собирается headless (`CONFIG_HMI_EXTERNAL_UI=y`): локального UI нет, внешняя HMI-панель подключена по CAN/TWAI. Опрос HMI — `HMI_POLL_MS=200` (3 пропущенных ответа = 0.6 с), поэтому bulk-данные через CAN не передаются.
- Локальная SD контроллера отключена; `/api/storage/status` сообщает `storage_owner=hmi_tf`, `storage_migrated_to_hmi=true`.
- DB/verify DB на контроллере могут быть недоступны; API должен деградировать с машиночитаемыми причинами.
- CAN пригоден для команд/телеметрии/малых событий, **но не** для передачи файлов/DB/истории/контента.
- Текущие клиенты: PWA/web, конфигуратор Windows, Android-приложение, HMI-панель.

## Цели

1. Сделать HMI TF единственным источником истины для bulk-данных.
2. Дать всем клиентам стабильный контракт возможностей.
3. Исключить тихий fallback на локальный `/sdcard` контроллера.
4. Позволить постепенный rollout с совместимыми алиасами.

## Не цели

- Не передавать bulk-данные по CAN.
- Не удалять вслепую legacy-константы `/sdcard` контроллера до введения проверок в клиентах/runtime.
- Не снижать безопасность: доступ к сервису ограничен локальной сетью, CORS allowlist и проверкой клиента setup AP для `write_enabled`.

## Модель возможностей

`GET /api/storage/status` остаётся endpoint'ом discovery. Поля ответа (реализованы):

```json
{
  "storage_owner": "hmi_tf",
  "storage_migrated_to_hmi": true,
  "controller_sd_ready": false,
  "controller_db_ready": false,
  "controller_verify_db_ready": false,
  "source_of_truth": "hmi_tf",
  "capabilities": {
    "controller_local_sd": false,
    "controller_db": false,
    "controller_verify_db": false,
    "hmi_tf_owner": true,
    "hmi_data_service": "available|unavailable|unknown",
    "hmi_data_service_transport": "wifi_http|usb|none|unknown",
    "bulk_transfer": "available|unavailable"
  },
  "paths": {
    "controller_local": "/sdcard (отключён на контроллере)",
    "hmi_tf": "hmi_tf:/"
  },
  "data_service": {
    "owner": "hmi_tf",
    "base_url": "http://<hmi-host>/api/hmi-storage",
    "version": 1
  }
}
```

Совместимость: существующие поля верхнего уровня сохраняются до перехода клиентов; новые поля добавляются аддитивно.

## Выбор транспорта

| Транспорт | Применение | Решение |
|---|---|---|
| CAN | команды, телеметрия, малые статусы/события, подтверждение применения рецепта | Оставляем; без bulk-передач |
| Wi-Fi HTTP (LAN/AP) | bulk-контент, манифесты, порции логов/истории, загрузка/выгрузка backup | **Основной транспорт, реализован** |
| USB (сервис HMI/PC) | локальное обслуживание, экспорт/импорт, офлайн-восстановление | Дополнительный вариант |
| Физическая замена SD-карты | только ручное восстановление | Вне контракта |

Решение: **сервис данных HMI по Wi-Fi HTTP**, обнаруживается через `/api/storage/status` контроллера. Контроллер может проксировать небольшие метаданные; bulk-байты по возможности идут напрямую клиент ↔ HMI.

Рецепт, переданный по CAN или резервному Wi‑Fi, сохраняется контроллером в `/spiffs/pending_recipe.json` (до 2 КБ) и сразу подхватывается в список рецептов; сохранённые пользователем рецепты лежат в `/spiffs/recipes/`. По Wi‑Fi (кадры `AWH2`, payload `RESULT`) панель ждёт подтверждение контроллера со статусом/применением и не считает успешной отправку в сокет; OTA по Wi‑Fi также подтверждает фактически записанное смещение. Пути `/sdcard/recipes` больше не используются.

## Домены данных

| Домен | Владелец | Примеры | Характер доступа |
|---|---|---|---|
| Контент | HMI TF | help, lessons, recipes, schemes, calc, images, lang | почти только чтение: manifest + запрос файла |
| Логи времени исполнения | HMI TF | events.csv, process logs, screenshots | дозапись/чтение, скачивание порциями |
| История/DB | HMI TF | autopilot.db, verify runs/traces, exports | запрос/экспорт порциями, backup/restore |
| Backup конфигурации | HMI TF или скачивание клиентом | cfg.json, secrets по желанию | явный экспорт/импорт |
| Runtime-конфигурация контроллера | NVS/LFS контроллера | параметры управления, Wi-Fi, состояние калибровок | существующий API контроллера |

## API сервиса данных HMI (реализованные и целевые endpoint'ы)

Endpoint'ы доступны без API-ключа в локальной сети. Все ответы включают `storage_owner=hmi_tf`. Изменение `hmi_ds/write_enabled` через `POST /api/hmi-storage/wifi` разрешено только клиенту локального setup AP `Autopilot-HMI-Setup` (WPA2, AP работает 10 минут) и фиксируется в аудите; старые записи `hmi_ds/api_key` и `hmi_ds/auth_req` игнорируются.

CORS: HMI выдаёт `Access-Control-Allow-Origin` только для разрешённого `Origin` (хост контроллера из `hmi_link`, `autopilot.local`/`autopilot`, локальные IPv4-адреса) и добавляет `Vary: Origin`. Чужой `Origin` получает `403 origin_not_allowed` на изменяющих запросах и preflight; запросы без `Origin` разрешены без CORS-заголовка.

- `GET /api/hmi-storage/status` — готовность, точка монтирования, free/total KB, manifest, capabilities (`file_read`, `file_write`, `manifest`, `logs`, `db_export`, `db_backup`, `bulk_transfer`). Реализован.
- `GET /api/hmi-storage/manifest` — манифесты доменов: количество, версии, хэши. Реализован.
- `GET /api/hmi-storage/file?domain=...&path=...&offset=&len=` — чтение файла порциями (≤16 КБ за запрос), content-type, `X-HMI-File-Size`/`X-HMI-Offset`/`X-HMI-Length`. Реализован. Допустимые домены чтения: `help`, `lessons`, `recipes`, `schemes`, `calc`, `images`, `lang`, `tests`, `logs`, `verify`, `history`, `manifest`. Все они есть в `dirs`/`counts` манифеста и создаются при монтировании TF.
- `POST /api/hmi-storage/upload?domain=&path=&size=` — начало пошаговой загрузки в доступные для записи домены (`help`, `lessons`, `tests`, `recipes`, `imports`); возвращает `id`, `next_offset`, `chunk_max` (≤16 КБ) и `url`; существующие файлы перезаписывать отказывается. Реализован.
- `PUT /api/hmi-storage/upload/<id>` — передача части с заголовком `X-HMI-Offset` (строго по порядку, ≤16 КБ, всего ≤1 МиБ); возвращает `next_offset`/`complete`. Реализован.
- `POST /api/hmi-storage/upload/<id>` — фиксация завершённой загрузки: публикация временного файла только если целевой ещё не существует (`O_CREAT|O_EXCL`, иначе `409 upload_target_exists`), обновление манифеста, запись в audit. Реализован.
- `DELETE /api/hmi-storage/upload/<id>` — отмена загрузки и удаление временного файла. Сессии истекают после 5 минут простоя. Реализован.
- `GET /api/hmi-storage/logs?file=events.csv&cursor=&limit=` — чтение логов порциями; `cursor` — байтовый offset, `limit` ≤16 КБ; заголовки ответа `X-HMI-File-Size`, `X-HMI-Offset`, `X-HMI-Length`, `X-HMI-Next-Cursor`, `X-HMI-Has-More`, `X-HMI-Log-File`. Реализован.
- `GET /api/hmi-storage/db/export?table=...&format=csv|jsonl` — экспорт таблиц порциями (≤16 КБ на ответ), allowlist таблиц; реализован. Сырую полную БД по узким каналам по умолчанию не отдаём.
- `POST /api/hmi-storage/db/backup` — создаёт консистентный snapshot SQLite в `/history/backups`; возвращает `id` и URL для скачивания. Реализован.
- `GET /api/hmi-storage/db/backup/:id?offset=&len=` — скачивание артефакта backup порциями (≤16 КБ на ответ). Реализован.
- `POST /api/hmi-storage/import[/<id>]` — публикация готовой загрузки с перезаписью цели (в отличие от `upload/<id>`, существующий файл заменяется). Для БД staged-файл сначала проверяется как SQLite (`integrity_check`), предыдущая БД копируется в `/history/backups`. Требует включённой записи; `id` берётся из пути или из JSON `{"id":"..."}`. Реализован (`firmware_hmi_project/main/hmi_data_service.c`, `h_upload_import`).

Реализовано на текущем этапе: `status` (schema v2 с `capabilities`/`write`/`free_kb`/`total_kb`), `manifest`, `file` (только чтение, `offset`/`len`, лимит 16 КБ), `logs` (только чтение, `cursor`/`limit`, лимит 16 КБ), `db/export` (только чтение, allowlist таблиц, CSV/JSONL), `db/backup` (создание и скачивание snapshot), пошаговая `upload` (создание/часть/фиксация/отмена), `import` (публикация с перезаписью), `wifi`. Остальные пункты выше — целевой контракт; клиенты PWA/Windows/Android читают `capabilities` из `/api/storage/status` и опираются на `capabilities.bulk_transfer`, не предполагая, что endpoint существует.

`GET /api/hmi-storage/status` дополнительно сообщает:
- `capabilities.file_write` / `capabilities.bulk_import` — `true` только при включённом флаге `hmi_ds/write_enabled` и смонтированной TF-карте;
- `write` — блок discovery: `enabled` (NVS-флаг), `require_auth` (всегда `false`), `chunk_max`, `max_file_bytes`, список доступных для записи `domains`.

## Коды ошибок/причин

Машиночитаемые значения `code`/`reason`:

- `storage_migrated_to_hmi` — локальное хранилище контроллера не является владельцем.
- `hmi_data_service_unavailable` — владелец HMI TF известен, но сервис недоступен.
- `bulk_transfer_unavailable` — для запрошенной bulk-операции нет поддерживаемого транспорта.
- `path_namespace_invalid` — вызывающая сторона указала локальный путь контроллера `/sdcard` там, где требуется namespace HMI.
- `db_op_not_supported_on_controller` — после миграции контроллер не может выполнить операцию с DB.
- `db_export_unsupported` — устаревшая причина, сохранённая для совместимости; новые клиенты должны читать `capabilities.db_export`/`capabilities.db_backup` из `GET /api/hmi-storage/status` и пользоваться реализованными endpoint'ами экспорта/backup.
- `write_not_enabled` — bulk-запись отключена (не задан NVS `hmi_ds/write_enabled` или TF не готова).
- `upload_not_found` / `upload_incomplete` / `upload_offset_mismatch` — неизвестная сессия, неполная загрузка или часть не по порядку.
- `file_too_large` / `upload_chunk_too_large` / `upload_size_exceeded` — ограничения размера (1 МиБ на файл, 16 КБ на часть).
- `upload_target_exists` — целевой файл уже существует; загрузки по умолчанию не перезаписывают его.

Совместимость: уже выдаваемые логические/строковые поля `storage_owner` и `storage_migrated_to_hmi` сохраняются.

Ответы с `reason=storage_migrated_to_hmi` дополнительно несут опциональное
поле `storage.data_service_base_url` (если адрес сервиса настроен). Клиент
может сразу обратиться к HMI, не делая лишний запрос к `/api/storage/status`;
отсутствие поля означает «сервис не настроен», а не ошибку.

## Безопасность

- Сервис доступен в локальной сети без API-ключа; он не предназначен для публикации в интернет.
- Bulk-запись остаётся выключенной, пока не задан NVS `hmi_ds/write_enabled=1` и TF-карта не готова; флаг меняется только с клиента setup AP `Autopilot-HMI-Setup`, смена флага аудируется.
- Проверяем домен/путь по фиксированному списку (разрешённые расширения, без обхода и абсолютных путей); логи, DB, verify и манифест остаются только для чтения.
- Пошаговые загрузки пишутся в `<target>.part-<id>` и публикуются только при фиксации; сессии однопользовательские, последовательные, ограничены (4 одновременно, таймаут 5 минут) и удаляются при отмене или истечении.
- Audit log `/sdcard/logs/audit.csv`: действие, домен/путь, байты, код результата (без секретов).
- Секреты в экспорте конфигурации остаются опциональными и по умолчанию маскируются.

## Этапы миграции

1. **PR A выполнен**: capability discovery в `/api/storage/status`.
2. **PR B выполнен**: коды причин и совместимость в endpoint'ах контроллера.
3. **PR C выполнен / PR D1 выполнен**: контракт и capability-поля зафиксированы; PWA, конфигуратор и Android читают `/api/storage/status` и корректно показывают degraded-режим.
4. **PR D2 выполнен**: `status` v2 (`auth`/`capabilities`/`free_kb`/`total_kb`), chunked `logs`, `db/export` и `db/backup` по HMI Wi-Fi HTTP; прямое обращение клиентов к HMI остаётся capability-gated.
5. **PR E выполнен**: очистка proxy/gating на endpoint'ах контроллера; удаление legacy-предположений `/sdcard` из UI/runtime там, где это безопасно.

## Открытые вопросы

- Ключ сервиса HMI удалён; вопрос TLS-усиления для прямого доступа клиентов к сервису данных HMI остаётся открытым.
- Discovery: `data_service.base_url` из `/api/storage/status` — основной механизм; нужен ли резервный mDNS/статическая конфигурация?
- Доступ к DB: нужен ли сырой SQLite для maintenance bundle в дополнение к export-only API?
- Офлайн-режим: какие домены кэшируются только для чтения на LFS контроллера при отсутствии HMI TF?