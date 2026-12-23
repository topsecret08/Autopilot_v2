# Релиз: тег → артефакты

В репозитории публикуется текущий релиз; старые релизы остаются в архиве
GitHub. `VERSION.json` — единственный источник версий: контроллер, панель HMI
и протокол CAN HMI выпускаются одной версией, поэтому текущий тег — `v2.3.8`.

| Тег | Артефакты релиза | Версия в прошивке |
|---|---|---|
| `v2.3.8` | `autopilot-v2.3.8.zip`, `Autopilot-v2.3.8.apk`, `Autopilot-v2.3.8.exe`, `hmi_panel.bin`, `licenses-app.zip`, `build-info.json`, `sbom.spdx.json`, `SHA256SUMS*.txt` | V2.3.8 (HMI 2.3.8, протокол 2.3.8) |
| `v2.3.7` | `autopilot-v2.3.7.zip`, `Autopilot-v2.3.7.apk`, `Autopilot-v2.3.7.exe`, `hmi_panel.bin`, `licenses-app.zip`, `build-info.json`, `sbom.spdx.json`, `SHA256SUMS*.txt` | V2.3.7 (HMI 2.3.7, протокол 2.3.7) |
| `v2.3.6` | `autopilot-v2.3.6.zip`, `Autopilot-v2.3.6.apk`, `Autopilot-v2.3.6.exe`, `hmi_panel.bin`, `licenses-app.zip`, `build-info.json`, `sbom.spdx.json`, `SHA256SUMS*.txt` | V2.3.6 (HMI 2.3.6, протокол 2.3.6) |
| `v2.3.5` | `autopilot-v2.3.5.zip`, `Autopilot-v2.3.5.apk`, `Autopilot-v2.3.5.exe`, `hmi_panel.bin`, `licenses-app.zip`, `build-info.json`, `sbom.spdx.json`, `SHA256SUMS*.txt` | V2.3.5 (HMI 2.3.5, протокол 2.3.5) |
| `v2.3.4` | `autopilot-v2.3.4.zip`, `Autopilot-v2.3.4.apk`, `Autopilot-v2.3.4.exe`, `hmi_panel.bin`, `licenses-app.zip`, `build-info.json`, `sbom.spdx.json`, `SHA256SUMS*.txt` | V2.3.4 (HMI 2.3.4, протокол 2.3.4) |
| `v2.3.3` | `autopilot-v2.3.3.zip`, `Autopilot-v2.3.3.apk`, `Autopilot-v2.3.3.exe`, `hmi_panel.bin`, `licenses-app.zip`, `build-info.json`, `sbom.spdx.json`, `SHA256SUMS*.txt` | V2.3.3 (HMI 2.3.3, протокол 2.3.3) |
| `v2.3.2` | `autopilot-v2.3.2.zip`, `Autopilot-v2.3.2.apk`, `Autopilot-v2.3.2.exe`, `hmi_panel.bin`, `licenses-app.zip`, `build-info.json`, `sbom.spdx.json`, `SHA256SUMS*.txt` | V2.3.2 (HMI 2.3.2, протокол 2.3.2) |
| `v2.3.1` | `autopilot-v2.3.1.zip` (прошивка, bootloader, таблица разделов, `assets.bin`, `hmi_panel.bin`), `Autopilot-v2.3.1.apk`, `hmi_panel.bin`, `build-info.json`, `sbom.spdx.json`, `SHA256SUMS.txt`, `SHA256SUMS-apk.txt` | V2.3.1 (HMI 2.3.1, протокол 2.3.1) |
| `v2.3.0` | `autopilot-v2.3.0.zip` (прошивка, bootloader, таблица разделов, `assets.bin`, `hmi_panel.bin`), `Autopilot-v2.3.0.exe`, `Autopilot-v2.3.0.apk`, `hmi_panel.bin`, `licenses-app.zip`, `build-info.json`, `sbom.spdx.json`, `SHA256SUMS.txt`, `SHA256SUMS-app.txt`, `SHA256SUMS-apk.txt` | V2.3.0 (HMI 2.3.0, протокол 2.3.0) |

Имена файлов собираются из тега: `autopilot-<тег>.zip` (`release.yml`),
`Autopilot-<тег>.exe` (`app.yml`), `Autopilot-<тег>.apk` (`android.yml`).
В релиз также входит образ панели `hmi_panel.bin`: `release.yml` собирает
`firmware_hmi_project` и кладёт его в zip и отдельным файлом.

## Что нового в V2.3.8

- WebSocket передаёт кэшированные температуры DS18B20 и NTC без новых измерений, дополнительного опроса I²C и записи во flash.
- Telemetry Studio: настольные графики, выбор каналов, масштабирование, запись CSV и анализ истории; Windows portable EXE собирается PyInstaller.
- Уточнено отображение температур в PWA и диагностике NTC; добавлены тесты телеметрии, CSV и PWA.

## Что нового в V2.3.7

- Удалён API-ключ: веб-интерфейс, REST API, PWA, Android, конфигуратор и CLI
  работают в локальной сети без `X-API-Key`; HMI data service тоже без ключа.
- Защита API и HMI: проверка Host/Origin/Content-Type и CORS allowlist;
  setup AP панели `Autopilot-HMI-Setup` — WPA2 со случайным паролем на экране
  и таймаутом 10 минут; `write_enabled` меняется только с клиента AP.
- Безопасность HMI-канала: OTA по CAN отключён (обновление контроллера из
  панели только по Wi‑Fi); рецепты не запускают процесс без подтверждения
  START; уставки, PID и профили не меняются во время работы.
- Сброс Wi‑Fi из веб-интерфейса (`POST /api/wifi/forget`) возвращает плату
  в режим `Autopilot-setup`.
- Конструктор экранов: имя схемы «проект_режим» до 31 символа, как читает панель.

## Что нового в V2.3.6

- Первичная настройка по `http://192.168.4.1/` без TLS и предупреждения о
  сертификате; captive portal (DNS на 192.168.4.1 и 302 на проверки связности)
  только в режиме `Autopilot-Setup`. Пароль домашней сети в этом режиме идёт без
  TLS, см. `docs/SECURITY.md`, раздел 3.
- Скрипты проекта работают с UTF-8 на Windows без `PYTHONUTF8`.

- SoftAP `Autopilot-Setup` стабильно поднимается на «голом» контроллере после
  чистой прошивки: уменьшены Wi‑Fi‑буферы, фоновые задачи и крупные буферы
  перенесены в PSRAM; после задач остаётся ~110 КБ внутренней RAM.
- PWA: исправлены wildcard `/*` (404 на `/`), лимит HTTP-заголовков 4096 Б,
  пропущенные модули `device-settings.js` и `hmi-service.js`, HTTPS keep-alive
  и до 8 сокетов — загрузка без пачек TLS-handshake и сбросов.
- Поиск сетей Wi‑Fi идёт фоновым сканированием и не разрывает STA;
  резервный Wi‑Fi AWH2 с `RESULT`, раздельные CAN/Wi‑Fi, редактор адреса
  резерва на HMI и тест выходов 2…6 с маркером `0xA7`.
- Исправления MCP23017/I²C, watchdog/health/OTA; новый LVGL-интерфейс HMI,
  настройки экрана и E2E-стабильность окна настроек.

## Что нового в V2.3.5

- Единая калибровка всех датчиков: нуль/шкала, эталон температуры, NTC R25/B.
- Сервисный режим с TTL и без сохранения в NVS.
- HMI сообщает версию из `VERSION.json`; Android показывает восемь режимов.
- Чистка PWA и новые Unity-тесты датчиков.

## Что нового в V2.3.4

- NTC-термисторы: до 8 каналов на ADS1115 #3/#4, выбор источника для ролей
  температуры, `GET /api/ntc` и `GET/POST /api/ntc/calib`.
- PWA и Android показывают каналы NTC.

## Что нового в V2.3.3

- Веб-API: политика маршрутов снова понимает query-строку; `POST /api/resume`.
- Android: крепость берётся из масс-баланса (`mb_abv`/`abv_est_valid`).
- Безопасность: setup-AP закрыт паролем PoP до старта провижининга, размер
  OTA-образа ограничен размером раздела.
- Документация и CI: проверка управляющих символов, версии APK и ассетов.

## Что нового в V2.3.2

- 1-Wire: ROM→slot карта, стабильные роли после восстановления шины и
  автоматическое назначение ролей для поздно появившихся датчиков.
- Удалён неработавший TinyML/nn_pie/esp-nn; ETA остаётся на ctrl_time_predict.
- BMP280: безопасное переобнуление baseline после восстановления датчика.
- Уровень жидкости добавлен в process_state_t; CAN берёт его оттуда.
- Контроллер больше не зависит от LVGL/esp_lcd_touch/esp-nn.

## Что нового в V2.3.1

- CAN HMI: исправлены OTA CRC/последний чанк, версия, PID antiwindup,
  `DB_READY`/`level`, `INT16_MIN` давления, mutex/seq и bus-off.
- Добавлены опциональные `TLM_H`/`TLM_I` (весы, фракция, ZMPT) и
  `OTA_CHUNK6` (6 байт/кадр по CAN).
- Контроллер полностью headless; удалён мёртвый LVGL-код.
- `/api/health` без ключа отдаёт минимум; датчики давления/ADC fail-safe;
  1-Wire перечисляет шину после восстановления.
- Параметры/PID/режимы на HMI кэшируются на 5 с.

## Что нового в V2.3.0

- конструктор экранов HMI: мультивыделение, папки слоёв, контекстные меню,
  история, направляющие, зум 50–300 %, шаблоны и ZIP;
- графики до 4 серий с цветами и метками стадий;
- конструктор аппарата из библиотеки деталей: порты N/E/S/W, трубы,
  подсборки, PNG или редактируемая группа;
- редактирование без кода: датчики, действия, уставки, исполнители,
  подтверждения, пороги и условия показа.

Правила:

1. Версия фиксируется тегом `v2.3.8`; фактические коммиты сборки указаны
   в `build-info.json`. Артефакты при необходимости пересобираются из `main`
   с той же версией (например, после правок приложения).
2. Текущий релиз — `v2.3.8`; старые релизы остаются в архиве GitHub и не
   поддерживаются.
3. Версия контроллера, HMI и протокола берётся из `VERSION.json` и совпадает.
4. Проверка артефактов: `SHA256SUMS*.txt` из того же релиза.
5. Образ прошивки в релизе подписан ключом `OTA_SIGNING_KEY`
   (см. [`developer/OTA_SIGNING.md`](developer/OTA_SIGNING.md)). Релиз не выходит, если подпись не проверяется публичным ключом из `tools/keys/`.
