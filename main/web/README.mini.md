# Мини-readme: `main/web`

Краткий указатель по отслеживаемым файлам Git и подпапкам.
Подробности смотрите в `README.md` репозитория и в документации `docs/`.

## Файлы

| Файл | Назначение |
|---|---|
| `actuator_test.c`, `actuator_test.h` | Тесты. |
| `api_auth.c`, `api_auth.h` | Авторизация API. |
| `auth_logic.h` | Constant-time сравнение двух строк. NULL считается несовпадением: во |
| `brewfather.c`, `brewfather.h` | BrewFather требует HTTP Basic: user_id:api_key |
| `calendar.c`, `calendar.h` | Исходный код C. |
| `http_handlers.c`, `http_handlers.h` | Исходный код C. |
| `https_server.c`, `https_server.h` | Исходный код C. |
| `mqtt_app.h` | Заголовочный файл C/C++. |
| `mqtt_client.c` | Исходный код C. |
| `qr_wifi.c`, `qr_wifi.h` | Исходный код C. |
| `rate_limit.c`, `rate_limit.h` | Ограничение частоты запросов. |
| `rate_logic.h` | Чистое пополнение token bucket. Сохраняет семантику прошивки: |
| `remote.c`, `remote.h` | Исходный код C. |
| `remote_blynk.c` | Исходный код C. |
| `remote_mqtt.c` | Исходный код C. |
| `remote_priv.h` | Internal interfaces between remote.c and the two transports. |
| `telegram_bot.c`, `telegram_bot.h` | Исходный код C. |
| `telegram_commands.c` | Исходный код C. |
| `telegram_notify.c`, `telegram_notify.h` | Исходный код C. |
| `tg_backup.c`, `tg_backup.h` | Исходный код C. |
| `web_alice.c`, `web_alice.h` | Ответ для голосового помощника записывается в text, если оборудование не готово. |
| `web_api.c`, `web_api.h` | HTTP API. |
| `web_server.c`, `web_server.h` | Исходный код C. |
| `ws_handler.c`, `ws_handler.h` | Исходный код C. |
| `ws_telemetry.c`, `ws_telemetry.h` | Телеметрия. |

> Описания составлены по именам файлов и первым комментариям.
> При добавлении новых файлов обновите этот указатель.
