# Валидация миграции SD контроллера → HMI TF

Чеклист для реального стенда. Без железа эти проверки не считаются пройденными.

**Важно:** прошивка, перезапуск и отправка любых команд в COM-порт выполняются
только после явного подтверждения пользователя. Перед отправкой показывается
точная команда. GPIO 15 (TXD) / 16 (RXD) панели не трогать.

## 1. Сборка и прошивка

- [ ] `idf.py build` для контроллера зелёный в каталоге без кириллицы.
- [ ] `idf.py build` для `firmware_hmi_project` зелёный.
- [ ] Прошивка контроллера и HMI выполнена с подтверждением; версии совпадают с целевым коммитом.
- [ ] После перезагрузки нет `ESP_ERR_NO_MEM`, watchdog/I2C/CAN стартуют без ошибок.

## 2. Хранилище и discovery

- [ ] HMI TF смонтирован: в логе HMI `hmi_storage: SD OK`, каталоги `help`, `lessons`, `tests`, `recipes`, `logs`, `verify`, `history` существуют.
- [ ] `GET http://<controller>/api/storage/status` → `storage_owner=hmi_tf`, `storage_migrated_to_hmi=true`, `capabilities.hmi_tf_owner=true`, `capabilities.hmi_can_control=true`.
- [ ] При настроенном `hmi_data_service_base_url` и успешном probe: `capabilities.bulk_transfer=available`, `data_service.status=available`, поле `data_service.auth` отсутствует.
- [ ] При недоступном HMI: `bulk_transfer=unavailable`, machine-readable `reason` не пустой; PWA/Windows/Android показывают причину, а не «SD готова».
- [ ] CAN остаётся control-plane: в логах нет попыток передавать файлы/DB через CAN.

Команды для проверки (только чтение):

```sh
curl -sS http://<controller>/api/storage/status | python -m json.tool
curl -sS http://<controller>/api/preflight | python -m json.tool
```

## 3. HMI data service

- [ ] `GET http://<hmi>/api/hmi-storage/status` → `storage_owner=hmi_tf`, `status=available`, `capabilities.file_read=true`, `capabilities.logs=true`, `capabilities.db_export=true`, `capabilities.db_backup=true` (если `/sdcard/autopilot.db` присутствует).
- [ ] В `status` есть `free_kb`/`total_kb`, поле `auth` отсутствует.
- [ ] `GET /api/hmi-storage/manifest` возвращает список доменов/файлов.
- [ ] `GET /api/hmi-storage/file?domain=help&path=01.md&offset=0&len=4096` возвращает ровно запрошенный диапазон и заголовки `X-HMI-File-Size`, `X-HMI-Offset`, `X-HMI-Length`.
- [ ] Запрос с `len>16384` или путём `../` отклоняется.
- [ ] `GET /api/hmi-storage/logs?file=events.csv&cursor=0&limit=16384` возвращает `X-HMI-Next-Cursor` и `X-HMI-Has-More`; повтор с новым cursor читает продолжение без потери строк.
- [ ] `GET /api/hmi-storage/db/export?table=events&format=csv` возвращает CSV с заголовком и ≤16 КБ; `format=jsonl` — валидные JSON-строки; неизвестная таблица → `400 path_namespace_invalid`.
- [ ] `POST /api/hmi-storage/db/backup` возвращает `id`/`url`; `GET /api/hmi-storage/db/backup/<id>?offset=0&len=4096` возвращает ровно диапазон и `X-HMI-Backup-Id`.
- [ ] Запросы без заголовков `Authorization`/`X-API-Key` работают: ключ сервиса HMI не используется.
- [ ] AP `Autopilot-HMI-Setup` использует WPA2, пароль совпадает с экраном «Система → Клиенты», AP выключается примерно через 10 минут.
- [ ] Изменяющие запросы HMI с чужим `Origin` и preflight получают `403 origin_not_allowed`; с разрешённым `Origin` приходит `Access-Control-Allow-Origin` и `Vary: Origin`; без `Origin` CORS-заголовка нет.

### Управляемая запись (только после явного включения `hmi_ds/write_enabled=1`)

- [ ] `POST /api/hmi-storage/wifi` с `write_enabled` с клиента STA/вне подсети AP → `403 provisioning_setup_ap_required`.
- [ ] Без write-флага `POST /api/hmi-storage/upload` → `403 write_not_enabled`; `capabilities.file_write=false`.
- [ ] С флагом и смонтированной TF-картой write разрешён: `capabilities.file_write=true`.
- [ ] `POST /api/hmi-storage/upload?domain=recipes&path=test.json&size=<N>` → `id`, `chunk_max=16384`; повторный create для того же path → `409 upload_target_exists`.
- [ ] `PUT /api/hmi-storage/upload/<id>` с `X-HMI-Offset=0` и чанком ≤16 КБ → `next_offset`; неверный offset → `409 upload_offset_mismatch`; чанк >16 КБ → `413 upload_chunk_too_large`.
- [ ] `POST /api/hmi-storage/upload/<id>` до завершения → `409 upload_incomplete`; после последнего чанка → target появился, `.part-<id>` удалён, manifest обновлён, строка добавлена в `logs/audit.csv`.
- [ ] `DELETE /api/hmi-storage/upload/<id>` удаляет staged-файл; домены `logs`/`verify`/`manifest`/БД отклоняются как `403 path_namespace_invalid`.

## 4. Legacy-пути контроллера

- [ ] `POST /api/config/export {"path":"/sdcard/cfg.json"}` → `409` с `code=storage_migrated_to_hmi`, `reason`, `storage.path_namespace=controller_legacy`.
- [ ] `POST /api/config/import {"path":"/sdcard/cfg.json"}` → та же форма ответа.
- [ ] `POST /api/maint/db {"op":"backup"}` и `{"op":"export"}` → `409` с `code=db_op_not_supported_on_controller`.
- [ ] `GET /api/help?id=<несуществующая>` → `404` с `code=content_migrated_to_hmi`.
- [ ] UI/FOTA на контроллере не предлагает экспорт/backup/прошивку с локальной SD; сообщения указывают на HMI TF.
- [ ] HMI-local `/sdcard` не затронут: сервис HMI продолжает читать/писать свои каталоги.

## 5. Клиенты

Автоматические проверки CI (зелёные; на реальном стенде не заменяют пункты ниже):

- PWA: `pytest tools/e2e -q` — состояние хранилища, причина degraded, редактор параметров,
  шаг `+/-` = `10^-decimals`, отсутствие горизонтального overflow на экране 360 px.
- Прошивка: host-тесты `param_step_from_decimals()`; `decimals` отдаётся API `/api/param`.
- Windows: `unittest tools/tests` — шаг `10^-decimals` и сохранение формата числа.
- Android: `gradle testDebugUnitTest` — шаг `10^-decimals` в редакторе JSON.
- Токены: `gen_design_tokens.py --check` — сгенерированные CSS/Python/Kotlin/C-файлы
  согласованы с `design/tokens.json` (фактический вид UI это не проверяет).

Проверки на реальном стенде (отмечать только после запуска на железе):

- [ ] PWA: страница «Состояние» показывает владельца `HMI TF`, транспорт и причину degraded.
- [ ] Windows-конфигуратор: карточка «Состояние устройства» показывает capability-сводку и причину недоступности bulk; рядом с числовым полем есть `+/-` по последнему разряду.
- [ ] Android: maintenance-операции не пытаются писать в контроллер при `bulkAvailable=false`; `+/-` в редакторе JSON меняет последний разряд.
- [ ] PWA/LCD/HMI: тап по числовому полю открывает popup `+/-` с шагом `10^-decimals` (последний разряд).
- [ ] PWA/Windows/Android/HMI: внешний вид соответствует единым токенам из `design/tokens.json` (визуальная сверка).

## 6. Критерий завершения

Все пункты 2–5 отмечены, логи/ответы сохранены в issue проверки. Остатки
`/sdcard` в коде контроллера допустимы только как legacy-константы за guard'ами;
новые bulk-операции идут напрямую клиент↔HMI по Wi-Fi HTTP.
