# REST API и WebSocket

Все эндпоинты ниже реально зарегистрированы в `main/web/web_api.c`,
`main/web/actuator_test.c` и `main/web/ws_telemetry.c` (актуально для `main`;
выпущенная версия — V2.3.6, см. `CHANGELOG.md`).
Никаких «предполагаемых» `/api/sensors/*` и `/api/openapi.json` в прошивке
нет.

## 1. Аутентификация

- Заголовок: `X-API-Key: <ключ>`.
- Ключ хранится в NVS, генерируется на устройстве:
  `POST /api/config/generate-key`.
- Пока ключ не создан, только этот запрос разрешён без авторизации, и только
  до первой успешной генерации (маркер в NVS). После очистки ключа анонимный
  bootstrap не открывается повторно: ротация требует текущий ключ или локальный
  сервисный режим.
- Все остальные `/api/*`, включая GET и WebSocket-handshake, требуют ключ.
  `GET /api/health` — единственное публичное исключение (только liveness).
- Политика каждого маршрута описана в `main/web/route_policy.h` и таблице
  `main/web/route_policy_table.inc` (генерируется `tools/gen_route_policy.py`).
  Общий wrapper проверяет политику до вызова handler'а; неизвестный маршрут
  отклоняется.
- Ответ при ошибке: `401` и `{"error":"unauthorized","hint":"send X-API-Key"}`.

Обозначения в таблицах:

- 🔓 — без ключа (только `/api/health`);
- 🔑 — требуется `X-API-Key`;
- 🛠 — дополнительно требуется сервисный режим
  (`POST /api/diag/service {"enabled":true}`).

Rate limit: общий backstop 10 запросов/с, burst 20, плюс отдельные квоты на
каждый IP по классу маршрута: `api` 10/20, `auth` 2/5, `ota` 1/2, `config` 3/6,
`ws` 5/10. Проверка политики выполняется до списания квоты, поэтому ответ
`401` не расходует токены. При превышении возвращается `429` с целочисленным
`Retry-After` (минимум 1 с). Таблица до 32 активных IP, при переполнении
вытесняется самый давно неактивный. WebSocket-маршруты не проходят через
обёртку (ограничение httpd), их проверяет handler.

## 2. Состояние и телеметрия

| Метод | Путь | Доступ | Описание |
|---|---|---|---|
| GET | `/api/state` | 🔓 | текущее состояние процесса |
| GET | `/api/health` | 🔓 | уровень здоровья, heap, RSSI, reset reason |
| GET | `/api/env` | 🔓 | барометр, давление колонны, фракция, reflux |
| GET | `/api/ota` | 🔓 | статус OTA |
| GET | `/api/script/state` | 🔓 | состояние Lua-движка |
| GET | `/api/control` | 🔓 | текущие параметры регулирования |
| GET | `/api/config` | 🔓 | конфигурация без секретов |
| GET | `/api/hardware` | 🔓 | карта оборудования: роли, источники, устройства |
| GET | `/api/ntc` | 🔓 | восемь каналов NTC: значения и признак ответа |
| GET/POST | `/api/ntc/calib` | 🔑 | R25 и B канала NTC (хранятся в NVS `ntc`) |
| GET/POST | `/api/calib/sensors` | 🔑 | поправки всех датчиков и текущие значения |

`GET /api/state`:

```json
{"type":0,"stage":2,"cube":78.4,"col":77.9,"power":42.0,
 "heads":150,"body":820,"tails":0,"pressure":0.0,"vacuum":0,
 "running":1,"paused":0,"elapsed":3120,"safety":1,"estop":0,
 "slope0":0.12,"rising0":1}
```

`abv_est_valid`: `1` — расчёт остатка спирта идёт; `0` — датчик куба
недоступен, оценка заморожена (в ректификации процесс при этом идёт
по колонне).

`boost_active`: разгон включён (2-й ТЭН и мощность разгона);
`boost_power`, `boost_stop_cube`, `boost_stop_col` — настройки разгона;
`cool_guard` — сторож резкого роста колонны включил охлаждение.

`GET /api/health`:

```json
{"level":"ok","reason":"","free_heap":182344,"min_free_heap":154112,
 "free_psram":4123456,"largest_internal_bytes":65536,
 "caller_stack_min_bytes":1200,"mcp_ready":1,"mcp_fault":0,"wifi_stack_min":1800,
 "uptime_s":9876,"reset":1,"wifi_rssi":-61,"sd":1,"db":1,"sensors":2,
 "safety":1,"estop":0,"running":1,"stage":2,"version":"V2.3.6","tasks":14}
```

`level`: `ok` | `degraded` | `fail`. `reason` заполняется при `fail`.
- `largest_internal_bytes` — крупнейший свободный блок внутренней RAM (PSRAM не
  входит); `caller_stack_min_bytes` — минимальный остаток стека вызывающей задачи
  (обычно HTTP); `mcp_ready`/`mcp_fault` — состояние MCP23017 (ошибка I²C
  блокирует выходы и поднимает `MCP23017_IO`); `wifi_stack_min` — минимальный
  остаток стека задачи резервного Wi‑Fi (`-1`, пока не запущена).
- `GET /api/diag/watchdog` возвращает массив задач с `timeout_ms`, `age_ms`,
  `max_stale_ms`, `restarts` (число просрочек, не перезапусков; алиас
  `timeouts`), `enabled`, `critical`. `health_check_healthy()`/OTA требуют
  актуальной работоспособности (`wd_healthy()`), а не только исторического
  максимума задержки; окно подтверждения OTA — 30 с непрерывного здоровья.

`GET /api/env`:

```json
{"baro":{"present":1,"hpa":1012.40,"boiling_c":100.02},
 "column":{"kpa":0.00,"source":"bmp280"},
 "flow":{"present":1,"lpm":2.10,"ok":1},
 "fraction":"body","reflux_ratio":3.00,"reflux":0}
```

## 3. Управление процессом

| Метод | Путь | Доступ | Тело / примечание |
|---|---|---|---|
| POST | `/api/start` | 🔑 | запуск по текущей конфигурации |
| POST | `/api/pause` | 🔑 | пауза |
| POST | `/api/stop` | 🔑 | остановка, нагрев снимается |
| POST | `/api/power` | 🔑 | `{"power":0..100}` — ручной режим; `{"mode":"auto"}` — авто |
| GET/POST | `/api/boost` | 🔑 | разгон: `{"action":"start"}` или `{"action":"stop"}`; необязательные `power`, `stop_cube_c`, `stop_column_c` меняют настройки |
| POST | `/api/work/finish` | 🔑 | конец работы: `{"confirm":true}` — стоп, запись журнала в новый файл `/lfs/logs/events_finish_<метка>.csv`, охлаждение и насос флегмы (по поплавку) на 3 минуты. Метка — местное время `ГГГГММДД-ЧЧММСС`, при ненастроенных часах `boot<секунды>s`; при совпадении метки добавляется `_2`. Старые журналы не удаляются. Ответ: `{"ok":true,"cool_s":180,"log_saved":true,"log_path":"/lfs/logs/events_finish_20261209-183012.csv","log_lines":N}` |
| GET | `/api/logs/finish` | 🔑 | скачать последний журнал кнопки «Конец работы» (CSV, имя файла — в `Content-Disposition`) |
| POST | `/api/safety` | 🔑 | сброс защёлки; `409` с `detail`, если процесс/нагрев/уровень/E-STOP не позволяют |
| GET | `/api/safety` | 🔑 | `safety`, `estop`, `relay_enabled/closed/forced`, `loop_valid/aggregate/flags/latency` |
| POST | `/api/estop` | 🔑 | программная фиксация E-STOP |
| POST | `/api/dose` | 🔑 | `{"volume_ml":10,"rate_mlmin":60}` |
| POST | `/api/control` | 🔑 | параметры регулирования и внешний регулятор (см. ниже) |

`POST /api/control` / `POST /api/config`:

```json
{"ctrl_mode":1,"out_dev":0,"hys":0.5,
 "rate_mlmin":60,"flow_mlmin":2.0,"steps_per_ml":320,
 "regulator":1,"reg_baud":9600,"adaptive_pid":true}
```

`regulator`: 0 — нет, 1 — KVIC, 2 — РМВ-К, 3 — SEM, 4 — SSR/ШИМ.
`adaptive_pid` включает многоуровневый адаптивный PID после
`verified=true` и соответствующего этапа.
Все поля необязательны; меняются только переданные.

## 4. События и сессии

| Метод | Путь | Доступ | Описание |
|---|---|---|---|
| GET | `/api/events?limit=N` | 🔑 | журнал, N ≤ 200 |
| GET | `/api/trust` | 🔑 | доверие к датчикам: trust/trend/status/last_good_us |
| GET | `/api/session` | 🔑 | снимок последней сессии |
| POST | `/api/session` | 🔑 | `{"action":"restore"}` или `{"action":"clear"}` |

`GET /api/events` возвращает массив:

```json
[{"type":0,"msg":"Web started (HTTPS)","ts":1731500000}]
```

`ts` — Unix-время (секунды), если время синхронизировано; иначе 0.

## 5. Профили и автотюн

| Метод | Путь | Доступ | Описание |
|---|---|---|---|
| GET | `/api/profiles` | 🔑 | массив имён |
| GET | `/api/profiles?name=NAME` | 🔑 | JSON профиля |
| POST | `/api/profiles` | 🔑 | создать/перезаписать (тело — JSON профиля) |
| DELETE | `/api/profiles?name=NAME` | 🔑 | удалить |
| GET | `/api/autotune` | 🔑 | `{running,done,kp,ki,kd}` |
| POST | `/api/autotune` | 🔑 | `{"action":"start","target":80}` или `{"action":"stop"}` |

## 6. OTA

| Метод | Путь | Доступ | Описание |
|---|---|---|---|
| POST | `/api/ota` | 🔑 | тело — сырой `.bin`, потоковая запись в OTA-слот |
| GET | `/api/ota` | 🔓 | статус и версия |
| POST | `/api/ota/url` | 🔑 | `{"url":"https://..."}` — managed OTA |
| POST | `/api/ota/secure` | 🔑 | `{"url":"https://..."}` — secure OTA |
| POST | `/api/ota/confirm` | 🔑 | подтвердить текущий образ вручную |

Ограничения: слот 3 МиБ, при `estop`/`safety fault` — `409`.

## 7. Настройки и сервис

| Метод | Путь | Доступ | Описание |
|---|---|---|---|
| POST | `/api/settings` | 🔑 | `{"key":"...","value":...}` |
| GET | `/api/wifi/status` | 🔓 | состояние STA: `state`, `ssid`, `ip`, `connected` |
| GET | `/api/wifi/scan` | 🔓 | результат асинхронного сканирования: `scanning`, `networks[]` |
| POST | `/api/wifi/scan` | 🔑 | запустить фоновый скан 2.4 ГГц; во время `CONNECTING` откладывается до подключения, соединение не разрывается |
| POST | `/api/wifi` | 🔑 | `{"ssid":"...","pass":"..."}` — применить сразу, без ребута |
| POST | `/api/mqtt` | 🔑 | параметры MQTT: `uri`, `user`, `pass`, `token` (приватный топик команд) |
| POST | `/api/telegram` | 🔑 | токен и chat_id |
| POST | `/api/telegram/test` | 🔑 | тестовое уведомление |
| POST | `/api/brewfather` | 🔑 | параметры интеграции |
| POST | `/api/calendar` | 🔑 | параметры календаря |
| GET/POST | `/api/remote` | 🔓/🔑 | статус / настройка |
| GET/POST | `/api/i18n` | 🔑 | `{"lang":"ru"|"en"}` |
| POST | `/api/script/run` | 🔑 | запуск Lua-скрипта |
| POST | `/api/script/enable` | 🔑 | `{"enabled":true}` (нужен сервисный режим) |
| POST | `/api/config/export` | 🔑 | `{"path":"/spiffs/cfg.json","secrets":false}`; `/lfs/www` запрещён (публичная статика) |
| POST | `/api/config/import` | 🔑 | `{"path":"..."}` или `{"reset":true}` |
| POST | `/api/config/generate-key` | 🔑/bootstrap | создать или rotate ключ |
| POST | `/api/config/clear-key` | 🔑 | удалить ключ |
| POST | `/api/backup/telegram` | 🔑 | отправить резервную копию |

`POST /api/wifi` возвращает `{"status":"ok","applied":true,"reboot_required":false,"state":"connecting"}`. Креденшелы записываются в STA-конфигурацию IDF (`nvs.net80211`), provisioning/AP останавливается и выполняется переподключение без перезагрузки; если ответ уходит через setup AP, выключение AP откладывается на ~2 с. `GET /api/wifi/status`, `GET/POST /api/wifi/scan` и `POST /api/wifi` доступны с ключом либо без него, пока поднят setup AP (`Autopilot-Setup`: нет STA-креденшелов или fallback AP); вне этого состояния требуется `X-API-Key`. В setup AP также можно повторно вызвать `POST /api/config/generate-key`, если ключ потерян в браузере. Результат сканирования: до 12 сетей с `ssid`, `rssi`, `channel`, `auth`; повторный запуск во время сканирования даёт `409 scan_in_progress`. Скан фоновый: `home_chan_dwell_time=30`, окна 50…100 мс, без принудительного отключения STA; если STA ещё подключается, запрос ставится в очередь и выполняется после подключения (или fallback AP).

## 8. Диагностика приводов

| Метод | Путь | Доступ | Описание |
|---|---|---|---|
| GET | `/api/diag/status` | 🔑 | сервисный режим, safety, estop |
| GET | `/api/diag/watchdog` | 🔑 | задачи watchdog: возраст отметки, максимум, просрочки, critical |
| POST | `/api/diag/service` | 🔑 | `{"enabled":true|false}` |
| POST | `/api/diag/actuators` | 🔑🛠 | команда приводу |

`POST /api/diag/actuators`:

```json
{"actuator":"heater","action":"on","pct":20,"seconds":5}
{"actuator":"heater","action":"off"}
{"actuator":"valve","action":"open"}
{"actuator":"valve","action":"close"}
{"actuator":"pump","action":"dose","ml":10,"rate":60}
{"actuator":"relay","action":"set","ch":0,"state":1}
```

## 9. WebSocket

| Путь | Доступ | Описание |
|---|---|---|
| `/ws/telemetry` | 🔑 токен | телеметрия раз в секунду |
| `/ws` | 🔑 токен | legacy-канал, тот же набор полей |
| `GET /api/ws-token` | 🔑 | короткоживущий токен (60 с) для WebSocket |

WebSocket-handshake требует `Sec-WebSocket-Protocol: autopilot,<token>`
(или `Authorization: Bearer <token>`). Постоянный API-ключ в URL не
передаётся. Без валидного токена handshake отклоняется до регистрации
клиента; `/ws/telemetry` защищён так же, как `/ws`.

Кадр `/ws/telemetry`:

```json
{"tc":78.40,"ts":77.90,"p":42.0,"m":12.5,
 "sa":1,"es":0,"lv":68,"r":1,"stg":2}
```

- `tc` — куб, °C;
- `ts` — царга, °C;
- `p` — мощность, %;
- `m` — скорость отбора, мл/мин;
- `sa` — safety ok;
- `es` — E-STOP;
- `lv` — уровень, %;
- `r` — процесс запущен;
- `stg` — этап.

Соединение работает и по `ws://`, и по `wss://` (при поднятом HTTPS).
Сервер отслеживает клиентов отдельно для HTTP и HTTPS.

## 10. Статические ресурсы PWA

| Путь | Тип | Кэш |
|---|---|---|
| `/` | `text/html` | `no-cache` |
| `/js/app.js`, `/js/ux.js`, `/js/menu.js`, `/css/tokens.css`, `/css/components.css` | JS/CSS | `public, max-age=86400` |
| `/vendor/uPlot.iife.min.js`, `/vendor/uPlot.min.css` | JS/CSS | `public, max-age=604800` |
| `/app.js`, `/style.css` | алиасы совместимости | `public, max-age=86400` |
| `/manifest.json` | `application/manifest+json` | `public, max-age=3600` |
| `/sw.js` | JS + `Service-Worker-Allowed: /` | `no-cache` |
| `/offline.html` | HTML | `no-cache` |
| `/icons/*.png` | PNG | `public, max-age=604800` |
| `/cert.pem` | `application/x-pem-file` | `no-store` |

`/key.pem`, `/cert.pem` через статический обработчик не отдаются
(`/cert.pem` — отдельный обработчик, `/key.pem` — всегда 404).

## 11. Примеры

```bash
KEY=$(curl -s -X POST http://autopilot.local/api/config/generate-key \
      | sed -E 's/.*"api_key":"([^"]+)".*/\1/')

curl -s -H "X-API-Key: $KEY" http://autopilot.local/api/health

curl -s -X POST -H "X-API-Key: $KEY" -H "Content-Type: application/json" \
     -d '{"power":35}' http://autopilot.local/api/power

curl -s -H "X-API-Key: $KEY" "http://autopilot.local/api/events?limit=20"
```

`POST /api/power` возвращает
`{"power","power_auto","power_manual","running","service","regulator_ready","regulator_gpio","pwm_freq_hz","pwm_resolution","pwm_inverted","analog_range","analog_min_pct","analog_max_pct","ssvr_power_sqrt","regulator_error"}`.
Числовое значение включает ручной override; `{"mode":"auto"}` возвращает
управление режиму/PID. При неготовом регуляторе — `409`.

`GET /api/state` дополнительно содержит `power_auto`, `power_manual`,
`regulator`, `regulator_name`, `regulator_ready`, `regulator_gpio`,
`pwm_freq_hz`, `pwm_resolution`, `pwm_inverted`, `analog_range`,
`analog_min_pct`, `analog_max_pct`, `ssvr_power_sqrt`,
`estop_healthy`, `level_required_fault`, `service`, `regulator_error`.

## 12. Telegram-бот

Бот работает через long polling `getUpdates` в задаче `tg_bot`
(ядро 0, приоритет 3). Токен и chat_id хранятся в NVS и задаются через
`POST /api/telegram`.

**Авторизация:** команды и callback-кнопки принимаются только из chat_id,
сохранённого в NVS. Сообщения из других чатов игнорируются без ответа.

| Команда | Действие |
|---|---|
| `/start`, `/help` | справка и inline-клавиатура |
| `/status` | режим, этап, температуры, мощность, фракция, E-STOP |
| `/run` | запуск через `process_control_start()` |
| `/stop` | остановка, нагрев снимается |
| `/pause`, `/resume` | пауза/продолжение |
| `/power N` | мощность 0–100 %, через `ctrl_heater_set_percent()` |
| `/fraction` | текущая фракция и пороги |
| `/setpoint N` | `target_cube_t`, °C (порог хвостов) |
| `/log` | последние 8 событий |
| `/profile` | список профилей; `load` не поддерживается |

Inline-кнопки: `run`, `stop`, `restart`, `status`, `log`, `estop_ack`.
`estop_ack` сбрасывает защёлку только если физическая кнопка отпущена;
`ctrl_safety_reset()` вызывается после успешного подтверждения.

Ограничение по дизайну: загрузка профиля и смена режима из бота не
поддерживаются намеренно. Они меняют уставки и режим процесса, поэтому выполняются
только в веб-интерфейсе с подтверждением. Команда /profile load возвращает отказ.

## 13. Периодический отбор

Дополнительный алгоритм отбора HEADS → BODY → TAILS, выключен по умолчанию.
При включении заменяет `fraction_update()`/`fraction_apply()` в
`mode_distill.c`; два алгоритма одновременно клапаном не управляют.

| Метод | Путь | Доступ | Описание |
|---|---|---|---|
| GET | `/api/selection/state` | 🔓 | этап, `t_fix`, `open_time`, `close_time`, `countdown`, клапан, спирт |
| GET | `/api/selection/config` | 🔓 | полный конфиг отбора |
| POST | `/api/selection/config` | 🔑 | частичное обновление параметров |
| POST | `/api/selection/options` | 🔑 | устройство, переходы, режим отбора, датчик, `enabled` |
| POST | `/api/selection/param` | 🔑 | `{"name":...,"value":...}` — inline-редактор |
| POST | `/api/selection/algo` | 🔑 | `{"algo":0|1|2}` — классический/тренд/адаптивный |
| POST | `/api/selection/next`, `/api/selection/next_stage` | 🔑 | принудительный следующий этап |
| GET | `/api/alcohol` | 🔓 | начальная заливка и остаток спирта |
| POST | `/api/alcohol` | 🔑 | `{"volume_ml":20000,"abv_percent":40}` |

`GET /api/selection/state`:

```json
{"stage":1,"stage_name":"body","t_fix":83.10,
 "open_time":1.20,"close_time":8.80,"period":10.00,
 "countdown":3.40,"valve_open":1,
 "ethanol_ml":6420.5,"ethanol_percent":80.3,
 "active":1,"enabled":1}
```

`stage`: 0 — heads, 1 — body, 2 — tails, 3 — done. `countdown` — секунды до
смены состояния клапана (открытия или закрытия).

`POST /api/selection/options`:

```json
{"enabled":true,"out_device":0,"transition_mode":0,
 "select_mode":0,"sensor":1,"auto_mode_defaults":true}
```

`out_device`: 0 — клапан, 1 — насос. `transition_mode`: 0 — авто,
1 — вручную. `select_mode`: 0 — периодический, 1 — непрерывный.
`sensor`: 0 — T куба, 1 — T пара, 2 — T колонны (по умолчанию 1).
`auto_mode_defaults`: подставлять тайминги под режим при старте процесса.

`POST /api/selection/config` принимает любые поля из таблицы:

```json
{"heads_timer_sec":3600,"heads_open_time_sec":2.0,"heads_close_time_sec":8.0,
 "body_open_time_sec":1.5,"body_close_time_sec":8.5,
 "body_hysteresis_c":0.2,"body_decrement_percent":10,
 "body_min_open_time_sec":0.1,"body_temp_fix_delay_sec":0,
 "tails_temperature_end":98.0,"tails_open_time_sec":1.0,
 "tails_close_time_sec":9.0,"auto_mode_defaults":false,
 "algo":2,"trend_pause_c_per_min":0.3,"trend_decrement_c_per_min":0.1}
```

`*_period_sec` при записи поддерживается для совместимости: из периода
вычисляется `close = period - open`. В ответе `GET` всегда есть и
`*_period_sec`, и `*_close_time_sec`.

`POST /api/selection/param`:

```json
{"name":"open_time_sec","value":1.5}
```

Имена: `open_time_sec`, `close_time_sec`, `period_sec`, `t_fix`,
`body_hysteresis_c`, `body_decrement_percent`, `body_min_open_time_sec`,
`heads_timer_sec`, `tails_temperature_end`. Изменение пишется в NVS и
применяется к текущему этапу; `open_time_sec`/`close_time_sec`/`period_sec`
сбрасывают текущий цикл.

`GET /api/alcohol`:

```json
{"volume_start_ml":20000,"abv_start_percent":40.0,
 "remaining_ml":6420.5,"remaining_percent":80.3,
 "current_abv_percent":31.4,"boiling_c":86.2,"ethanol_g":5066.0}
```

Модель: Антуан (T в K, P в бар) + коэффициенты активности Ван-Лаара +
Рауль/Дальтон + интегрирование по Рэлею. Обновляется в safety-задаче
каждые 500 мс. Это оценка, зависит от начальной заливки и скорости
отбора; при старте процесса сбрасывается.

Конфиг хранится в NVS (`fsel/cfg`) с magic/version. При включённом отборе
`out_device` синхронизируется с `control_config` (`out_dev`), чтобы
`ctrl_dose_process()` и `valve_set_pct()` управляли тем же устройством.

Логика и защита:

- BODY фиксирует `T_fix` по пару (датчик `sensor`, по умолчанию T пара с
  поправкой на давление) через `body_temp_fix_delay_sec`; при
  `T > T_fix + body_hysteresis_c` выход закрывается, `open_time`
  уменьшается на `body_decrement_percent` (не чаще раза в секунду), а
  `close_time` растёт так, чтобы период сохранялся.
- Когда `open_time < body_min_open_time_sec`, этап завершается; в ручном
  режиме отбор остаётся закрытым до `POST /api/selection/next`.
- TAILS завершается при `T куба >= tails_temperature_end`.
- `apply_output()` закрывает выход при E-STOP или `!ctrl_safety_ok()`;
  это дополнение к safety-задаче, а не её замена.
- Непрерывный режим для клапана — постоянно открыт (без ШИМ 50 %, чтобы
  соленоид не дребезжал); для насоса — постоянная подача.
- `fsel_mode_tick()` используется дистилляционными режимами (distill,
  rectify, pvk, nbk, vacuum, double): он включает охлаждение, задаёт
  мощность по этапу, reflux и `state->stage`. Beer/ferment не
  перехватываются.

## 14. Сессия и редактируемые параметры

| Метод | Путь | Доступ | Описание |
|---|---|---|---|
| GET | `/api/session/state` | 🔓 | состояние, `running`, `visible`, `paused` |
| POST | `/api/session/minimize` | 🔑 | пользователь ушёл с главного экрана |
| POST | `/api/session/restore` | 🔑 | пользователь вернулся |
| POST | `/api/session/stop` | 🔑 | остановка, тело `{"confirm":true}` |
| GET | `/api/param` | 🔓 | реестр параметров с текущими значениями |
| POST | `/api/param` | 🔑 | `{"name":"open_time","value":1.5}` |

`GET /api/session/state`:

```json
{"state":2,"state_name":"minimized","running":1,"visible":0,"paused":0}
```

`state`: 0 — idle, 1 — running visible, 2 — running minimized, 3 — paused.

`GET /api/param`:

```json
{"running":1,"params":[
 {"id":"t_fix","label":"T фиксации","unit":"°C","value":83.1,
  "min":0,"max":150,"step":0.01,"decimals":2,"editable":1,"editable_running":1}
]}
```

`POST /api/param` при успехе возвращает `{"ok":true,"name":"open_time","value":1.5}`.
Если параметр существует, но заблокирован на время работы:

```json
HTTP 403
{"ok":false,"error":"locked_while_running"}
```

`decimals` — каноническое число знаков после запятой; `step` всегда равен `10^-decimals` и используется кнопками `−`/`+` (последний разряд). Клиенты без поддержки `decimals` продолжают использовать `step`.

Правила реестра: `editable_running=false` — только до старта (уставка);
мощность заблокирована в PID-режиме; калибровка и safety в реестр не входят.
`heads_timer` в реестре задаётся в минутах, остальные тайминги — в секундах.
Имена-алиасы (`open_time_sec`, `body_hysteresis_c` и т.п.) принимаются для
совместимости с прежним inline-редактором.

## 15. Датчики и внешние регуляторы

Температурный конвейер (`hal/sensor_pipeline.c`):

1. валидация (85 °C, −127 °C, диапазон);
2. медиана по 5;
3. Калман с оценкой тренда °C/мин;
4. компенсация давления относительно 1013.25 гПа.

`hal_1wire_read()` возвращает сглаженное значение, `hal_1wire_read_fast()` —
последний сэмпл с калибровкой (для safety, без дополнительной фильтрации),
`hal_1wire_read_compensated(idx, hpa)` — с поправкой, `hal_1wire_trend(idx)` —
тренд. Невалидное значение/отказ датчика — `-127.0` (не `NAN`).

Внешний регулятор (`control/regulator_driver.c`) выбирается в
`POST /api/control` полем `regulator`:

| Значение | Тип | Интерфейс |
|---|---|---|
| 0 | нет | внутренний DAC |
| 1 | KVIC | UART, `Pxxx` |
| 2 | РМВ-К | UART, `Pxxx` |
| 3 | SEM | UART, `Pxxx` |
| 4 | SSR/ШИМ | LEDC, GPIO/частота/биты/полярность настраиваются |
| 5 | Finglai SSVR | PWM → преобразователь → 0–5 В → CONT/COM |

Настройки PWM (`POST /api/control`):

```json
{
  "regulator": 4,
  "reg_gpio": 7,
  "reg_freq": 1000,
  "reg_resolution": 10,
  "reg_inverted": false,
  "reg_baud": 9600,
  "analog_range": 0,
  "analog_min_pct": 0,
  "analog_max_pct": 100,
  "ssvr_power_sqrt": true
}
```

`analog_range`: 0 = 0–5 В, 1 = 0–10 В, 2 = 0–3,3 В. Для Finglai SSVR
`analog_min_pct`/`analog_max_pct` — калибровка duty для 0 В и полной шкалы.
`ssvr_power_sqrt=true` означает, что процент интерфейса — электрическая
мощность резистивного нагревателя, команда = `100·sqrt(P/100)`.
`reg_inverted` для Finglai SSVR должен быть `false`: инверсия запрещена,
иначе аварийный ноль даёт максимальную скважность (`400`).

`GET /api/control` возвращает `regulator`, `regulator_name`,
`regulator_ready`, `regulator_gpio`, `pwm_freq_hz`, `pwm_resolution`,
`pwm_inverted`, `reg_baud`, `analog_range`, `analog_min_pct`,
`analog_max_pct`, `ssvr_power_sqrt`, `regulator_error`. При недопустимом
GPIO/частоте/калибровке — `400`; при ошибке инициализации — `409`,
`regulator_ready=false`, выход 0.

NVS-ключи: `reg_type`, `reg_gpio`, `reg_freq`, `reg_res`, `reg_inv`,
`reg_baud`, `ana_range`, `ana_min`, `ana_max`, `ana_sqrt`. Старые
устройства без новых ключей получают 0–5 В, 0/100 %, `sqrt=1`.

Пины UART — `REG_UART_TX_GPIO`, `REG_UART_RX_GPIO`; PWM GPIO по умолчанию
`-1` (у ESP32-S3 нет GPIO 22–25; 26–37 обычно заняты flash/PSRAM).
UART подключается только через оптронную развязку; при `-1` драйвер
не активируется.

## 15.1 Storage status (SD/HMI migration)

`GET /api/storage/status` — capability endpoint для клиентов (PWA/configurator/Android/HMI). Контроллер не является владельцем bulk-контента.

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
    "hmi_can_control": true,
    "hmi_data_service": "unavailable",
    "hmi_data_service_transport": "none",
    "bulk_transfer": "unavailable"
  },
  "paths": {
    "controller_local": "/sdcard (disabled on controller)",
    "hmi_tf": "hmi_tf:/ (owner)"
  },
  "data_service": {
    "owner": "hmi_tf",
    "transport": "none",
    "status": "unavailable",
    "reason": "hmi_data_service_not_configured",
    "can_control_ready": true,
    "can_last_cmd_age_ms": 1234,
    "base_url": null,
    "auth": {"type": "none", "required": false},
    "hmi_capabilities": {"probed": false},
    "version": 1
  }
}
```

Семантика:
- `controller_sd_ready` — локальная SD контроллера; при миграции ожидаемо `false`.
- `controller_db_ready`/`controller_verify_db_ready` — локальные БД контроллера; не источник истины при HMI TF.
- `hmi_can_control` — CAN control-plane контроллера инициализирован.
- `hmi_data_service`/`data_service.status` — состояние сервиса данных HMI: `unavailable` (не задан endpoint или недоступен), `configured` (endpoint задан, проба ещё не прошла), `available`, `degraded` (некорректный ответ).
- `hmi_data_service_transport` — транспорт (`wifi_http|none`); CAN для bulk не используется.
- `bulk_transfer` — `unavailable|unknown|available`; `unknown` означает, что endpoint задан, но доступность ещё не подтверждена пробой. После успешной пробы значение берётся из `capabilities.bulk_transfer` сервиса HMI.
- `data_service` — discovery-блок (additive); legacy top-level поля сохраняются. `reason` — машинно-читаемая причина (`endpoint_configured_not_probed`, `hmi_data_service_not_configured` (ранее `hmi_data_service_not_implemented`), `hmi_data_service_unreachable`, `hmi_data_service_unauthorized`, `hmi_data_service_bad_response`, `ok`). `hmi_capabilities` — возможности сервиса HMI из последней успешной пробы: `probed`, `version`, `status`, `hmi_sd_ready`, `file_read`, `file_write`, `manifest`, `logs`, `db_export`, `db_backup`, `bulk_transfer`, `bulk_import`, `write_enabled`, `auth_required`, `free_kb`, `total_kb`, `probed_at_ms`, `age_ms`, `truncated`; при отсутствии пробы — `{"probed":false}`. `age_ms` — возраст пробы, `truncated` — тело ответа HMI не поместилось в буфер пробы (часть флагов может быть неполной). `auth` — объект `{"type":"none|bearer","required":bool}`; клиенты принимают и legacy-строку для совместимости. `base_url` служит только для discovery/статуса: он не владелец хранилища и не канал прошивки контроллера. Если `hmi_data_service_base_url` настроен, контроллер выполняет короткий HTTP probe `GET <base_url>/status` (800 мс, TTL 15 с) без следования редиректам. `can_last_cmd_age_ms` — возраст последней CAN-команды HMI или `null`, если команд не было.

Настройка endpoint (controller-side bridge, additive):
- `GET /api/config` включает `hmi_data_service_base_url`.
- `POST /api/control` принимает `hmi_data_service_base_url` (строка `http(s)://...` или `""` для очистки), сохраняет в NVS.
- `GET /api/storage/status?refresh=1` обходит TTL пробы (15 с): используйте после смены endpoint или ключа, чтобы UI сразу увидел новое состояние.

### `GET /api/hmi/access`

Выдаёт аутентифицированному клиенту (`X-API-Key` как у остальных `/api/*`) адрес и ключ сервиса HMI, чтобы PWA обращалась к HMI напрямую — bulk-байты по-прежнему не идут через контроллер. Ответ: `{"base_url":"http://...","api_key":"...","auth_required":true,"storage_owner":"hmi_tf","note":"..."}`; ключ опускается, если на HMI он не задан. Ответ с `Cache-Control: no-store`, клиент обязан держать ключ только в памяти и не писать его в localStorage. Если endpoint не настроен — `409 Conflict` с `code=hmi_data_service_not_configured`.

CORS: HMI data service отвечает на `OPTIONS /api/hmi-storage/*` с `Allow-Headers: Authorization, X-API-Key, Content-Type`, `Allow-Methods: GET, POST, PUT, DELETE, OPTIONS` и `Expose-Headers` для `X-HMI-*`; без этого браузер не пропускает прямые запросы PWA.

### HMI data service: read-only DB export/backup

HMI data service (`http://<hmi>/api/hmi-storage`) отдаёт capability-флаги `db_export`/`db_backup` в своём `GET /status`. При `true` доступны:

| Метод | Путь | Описание |
|---|---|---|
| `GET` | `/api/hmi-storage/db/export?table=processes\|measurements\|events\|recipes\|autolearn_history\|verify_runs\|verify_trace&format=csv\|jsonl` | read-only построчный экспорт таблицы, ≤16 КБ на ответ; имена таблиц/колонок — allowlist |
| `POST` | `/api/hmi-storage/db/backup` | создаёт консистентный SQLite snapshot в `/sdcard/history/backups`, возвращает `id`/`url` |
| `GET` | `/api/hmi-storage/db/backup/:id?offset=&len=` | chunked скачивание snapshot-артефакта, ≤16 КБ на ответ |

Запросы требуют тот же `X-API-Key`/`Bearer`, что и остальные HMI data service endpoints, когда ключ задан в NVS `hmi_ds/api_key`. Контроллер не является владельцем БД; bulk-байты идут напрямую клиент ↔ HMI. `db_export_unsupported` сохраняется только как legacy reason для старых клиентов.

### Сервис данных HMI: управляемая запись и импорт

Запись на HMI TF выключена по умолчанию и доступна только при `hmi_ds/write_enabled=1`, заданном API-ключе (`hmi_ds/api_key` + `auth_req=1`) и смонтированной TF-карте. `GET /api/hmi-storage/status` возвращает `capabilities.file_write`/`bulk_import` и блок `write` с лимитами. Домены записи: `help`, `lessons`, `tests`, `recipes`, `imports` (каталог `history/imports`); `logs`, `history`, `verify`, `manifest` и БД остаются read-only.

| Метод | Путь | Описание |
|---|---|---|
| `POST` | `/api/hmi-storage/upload?domain=&path=&size=` | создать staged-сессию; ответ `id`/`next_offset`/`chunk_max`/`url`, заголовки `X-HMI-Upload-Id`/`X-HMI-Next-Offset`/`X-HMI-Chunk-Max`; существующие файлы не перезаписываются |
| `PUT` | `/api/hmi-storage/upload/:id` | записать чанк (raw body ≤16 КБ) с заголовком `X-HMI-Offset`; только последовательные смещения, ответ `next_offset`/`complete` |
| `POST` | `/api/hmi-storage/upload/:id` | зафиксировать полный файл: `rename()` из `.part-<id>`, обновление manifest, запись в `logs/audit.csv` |
| `DELETE` | `/api/hmi-storage/upload/:id` | отменить сессию и удалить staged-файл |

Лимиты: файл ≤1 MiB, чанк ≤16 КБ, 4 одновременные сессии, таймаут 5 минут. При нарушении порядка чанков — `409 upload_offset_mismatch`; при незавершённой записи — `409 upload_incomplete`; при выключенном флаге — `403 write_not_enabled`. Публикация с перезаписью — `POST /api/hmi-storage/import[/<id>]` (ключ и включённая запись; для БД файл проверяется как SQLite до замены).

## 16. Верификация и теневой режим

| Метод | Путь | Доступ | Описание |
|---|---|---|---|
| GET | `/api/verify/state` | 🔓 | этап, политика, прогоны, модули |
| POST | `/api/verify/shadow` | 🔑 | `{"policy":0..3}` |
| POST | `/api/verify/stage` | 🔑 | `{"stage":0..6}` |
| POST | `/api/verify/action` | 🔑 | `run`, `step`, `cancel` (clean только автоматически) |
| POST | `/api/verify/module` | 🔑 | `{"module":"...","verified":true\|false}` — поле обязательно |
| POST | `/api/verify/replay` | 🔑 | `{"run_id":N}` |
| POST | `/api/verify/freeze` | 🔑 | сохранить текущие коэффициенты adaptive PID |
| POST | `/api/verify/fuzz` | 🔑 | TP/FP/FN детектора аномалий |

Таблицы `verify_runs` и `verify_trace` (целевой формат) хранятся в `autopilot.db`; после миграции владелец БД — HMI TF. **Текущее состояние:** SD контроллера отключена, поэтому verify DB на контроллере недоступна; read-only экспорт выполняется через HMI data service (`GET /api/hmi-storage/db/export?table=verify_runs|verify_trace`). Historic controller-local `/sdcard/autopilot.db` больше не является источником истины.
Запись — через очередь и задачу на ядре 0; replay сравнивает пересчитанный
выход с `value_shadow`. Полное описание — [`docs/verify.md`](../verify.md).
