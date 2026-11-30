# Контракт сервиса данных HMI TF

Статус: **актуальный контракт, реализован (PR C/D завершены)**. Назначение: зафиксировать соглашение о переносе владения контентом/логами/историей/backup на HMI TF при сохранении контроллера в роли узла IO/CAN. Версии: контроллер V1.0.1, HMI 0.9.6-hmi1, протокол CAN HMI 2.0.0.

Состояние реализации:
- Мост discovery на контроллере реализован: `/api/storage/status` и настраиваемый `hmi_data_service_base_url`.
- На HMI реализованы endpoint'ы: `GET /api/hmi-storage/status`, `GET /api/hmi-storage/manifest`, `GET /api/hmi-storage/file?domain=&path=&offset=&len=`, `GET /api/hmi-storage/logs`, `GET /api/hmi-storage/db/export`, `POST /api/hmi-storage/db/backup` и `GET /api/hmi-storage/db/backup/:id`, `GET/POST /api/hmi-storage/wifi`. Чтение файлов: списки доменов, защита от path traversal, порции ≤16 КБ, заголовки `X-HMI-File-Size`/`X-HMI-Offset`/`X-HMI-Length`, авторизация при заданном ключе, привязка к IP по событию Wi-Fi.
- Wi-Fi на HMI реализован: STA-креденшелы в NVS (`hmi_wifi`), подключение с повторами и fallback AP `Automatika-HMI-Setup`, `GET/POST /api/hmi-storage/wifi` для статуса/настройки (защищено так же, как сервис). Полноценного captive-портала provisioning пока нет.
- Мост авторизации контроллер→HMI (bringup): контроллер хранит базовый URL сервиса HMI и необязательный API-ключ в NVS; проба `/api/storage/status` отправляет `Authorization: Bearer <key>`, если ключ задан. HMI поддерживает флаг `auth_required` в NVS; при включённом флаге и отсутствии ключа запросы отклоняются. Производственный поток короткоживущих токенов и ужесточение TLS остаются открытыми вопросами.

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
- Не снижать безопасность: сервис данных использует существующую модель auth/device pairing.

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
    "auth": "bearer_device_session",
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

## Домены данных

| Домен | Владелец | Примеры | Характер доступа |
|---|---|---|---|
| Контент | HMI TF | help, lessons, recipes, schemes, calc, images, lang | почти только чтение: manifest + запрос файла |
| Логи времени исполнения | HMI TF | events.csv, process logs, screenshots | дозапись/чтение, скачивание порциями |
| История/DB | HMI TF | automatika.db, verify runs/traces, exports | запрос/экспорт порциями, backup/restore |
| Backup конфигурации | HMI TF или скачивание клиентом | cfg.json, secrets по желанию | явный экспорт/импорт |
| Runtime-конфигурация контроллера | NVS/LFS контроллера | параметры управления, Wi-Fi, состояние калибровок | существующий API контроллера |

## API сервиса данных HMI (реализованные и целевые endpoint'ы)

Endpoint'ы bulk требуют auth, если в NVS HMI задан `hmi_ds/api_key`. Пока ключ не задан, сервис работает в bringup-режиме (open) и должен использоваться только в доверенной сети. Все ответы включают `storage_owner=hmi_tf`.

- `GET /api/hmi-storage/status` — готовность, точка монтирования, free/total KB, manifest, auth, capabilities (`file_read`, `file_write`, `manifest`, `logs`, `db_export`, `db_backup`, `bulk_transfer`). Реализован.
- `GET /api/hmi-storage/manifest` — манифесты доменов: количество, версии, хэши. Реализован.
- `GET /api/hmi-storage/file?domain=...&path=...&offset=&len=` — чтение файла порциями (≤16 КБ за запрос), content-type, `X-HMI-File-Size`/`X-HMI-Offset`/`X-HMI-Length`. Реализован.
- `PUT /api/hmi-storage/file?...` — управляемая запись в разрешённые домены (рецепты/контент/backup) с проверкой роли; **не реализовано**.
- `GET /api/hmi-storage/logs?file=events.csv&cursor=&limit=` — чтение логов порциями; `cursor` — байтовый offset, `limit` ≤16 КБ; заголовки ответа `X-HMI-File-Size`, `X-HMI-Offset`, `X-HMI-Length`, `X-HMI-Next-Cursor`, `X-HMI-Has-More`, `X-HMI-Log-File`. Реализован.
- `GET /api/hmi-storage/db/export?table=...&format=csv|jsonl` — экспорт таблиц порциями (≤16 КБ на ответ), allowlist таблиц; реализован. Сырую полную БД по узким каналам по умолчанию не отдаём.
- `POST /api/hmi-storage/db/backup` — создаёт консистентный snapshot SQLite в `/history/backups`; возвращает `id` и URL для скачивания. Реализован.
- `GET /api/hmi-storage/db/backup/:id?offset=&len=` — скачивание артефакта backup порциями (≤16 КБ на ответ). Реализован.
- `POST /api/hmi-storage/import` — валидированный импорт пачки; **не реализовано** (целевой контракт).

Реализовано на текущем этапе: `status` (schema v2 с `auth`/`capabilities`/`free_kb`/`total_kb`), `manifest`, `file` (только чтение, `offset`/`len`, лимит 16 КБ), `logs` (только чтение, `cursor`/`limit`, лимит 16 КБ), `db/export` (только чтение, allowlist таблиц, CSV/JSONL), `db/backup` (создание и скачивание snapshot), `wifi`. Остальные пункты выше — целевой контракт; клиенты PWA/Windows/Android читают `capabilities` из `/api/storage/status` и опираются на `capabilities.bulk_transfer`, не предполагая, что endpoint существует.

## Коды ошибок/причин

Машиночитаемые значения `code`/`reason`:

- `storage_migrated_to_hmi` — локальное хранилище контроллера не является владельцем.
- `hmi_data_service_unavailable` — владелец HMI TF известен, но сервис недоступен.
- `hmi_data_service_unauthorized` — сервис доступен, авторизация отсутствует или недействительна.
- `bulk_transfer_unavailable` — для запрошенной bulk-операции нет поддерживаемого транспорта.
- `path_namespace_invalid` — вызывающая сторона указала локальный путь контроллера `/sdcard` там, где требуется namespace HMI.
- `db_op_not_supported_on_controller` — после миграции контроллер не может выполнить операцию с DB.
- `db_export_unsupported` — устаревшая причина, сохранённая для совместимости; новые клиенты должны читать `capabilities.db_export`/`capabilities.db_backup` из `GET /api/hmi-storage/status` и пользоваться реализованными endpoint'ами экспорта/backup.

Совместимость: уже выдаваемые логические/строковые поля `storage_owner` и `storage_migrated_to_hmi` сохраняются.

## Безопасность

- Используем существующую модель API-ключа/сессии/JWT; анонимное чтение bulk вне локального доверенного provisioning-сценария недопустимо.
- Запись, backup, импорт и операции с verify DB — под контролем ролей.
- Проверяем домен/путь; отклоняем обход path traversal и абсолютные пути контроллера `/sdcard`.
- Audit log: кто запросил экспорт/импорт/удаление/backup, домен, результат, код причины.
- Секреты в экспорте конфигурации остаются опциональными и по умолчанию маскируются.

## Этапы миграции

1. **PR A выполнен**: capability discovery в `/api/storage/status`.
2. **PR B выполнен**: коды причин и совместимость в endpoint'ах контроллера.
3. **PR C выполнен / PR D1 выполнен**: контракт и capability-поля зафиксированы; PWA, конфигуратор и Android читают `/api/storage/status` и корректно показывают degraded-режим.
4. **PR D2 выполнен**: `status` v2 (`auth`/`capabilities`/`free_kb`/`total_kb`), chunked `logs`, `db/export` и `db/backup` по HMI Wi-Fi HTTP; прямое обращение клиентов к HMI остаётся capability-gated.
5. **PR E выполнен**: очистка proxy/gating на endpoint'ах контроллера; удаление legacy-предположений `/sdcard` из UI/runtime там, где это безопасно.

## Открытые вопросы

- Мост авторизации: будет ли контроллер выдавать короткоживущий токен для прямого доступа к сервису данных HMI (сейчас — ключ в NVS, TLS-усиление не сделано)?
- Discovery: `data_service.base_url` из `/api/storage/status` — основной механизм; нужен ли резервный mDNS/статическая конфигурация?
- Доступ к DB: нужен ли сырой SQLite для maintenance bundle в дополнение к export-only API?
- Офлайн-режим: какие домены кэшируются только для чтения на LFS контроллера при отсутствии HMI TF?