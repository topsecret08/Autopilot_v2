# CLI и конфигуратор

`tools/autopilot_cli.py` — кроссплатформенная утилита без внешних
зависимостей: HTTP через стандартную библиотеку, поиск устройства по mDNS,
опциональное окно на Tkinter.

## Установка

Ничего устанавливать не нужно, кроме Python 3.9+:

```bash
python tools/autopilot_cli.py --help
```

## Поиск устройства

```bash
python tools/autopilot_cli.py discover
```

Утилита сначала пробует системное разрешение `autopilot.local`, затем
отправляет mDNS A-запрос в группу `224.0.0.251` и проверяет найденные
адреса через `GET /api/health`.

## Настройки

Хост и ключ хранятся в `~/.autopilot.json`:

```bash
python tools/autopilot_cli.py config --set-host 192.168.1.50 --set-key KEY
```

Переменные окружения имеют приоритет:

```bash
export AUTOPILOT_HOST=autopilot.local
export AUTOPILOT_API_KEY=...
```

## Команды

```bash
# состояние
python tools/autopilot_cli.py health
python tools/autopilot_cli.py state
python tools/autopilot_cli.py safety

# управление
python tools/autopilot_cli.py power 40
python tools/autopilot_cli.py power auto
python tools/autopilot_cli.py start distill
python tools/autopilot_cli.py stop

# сброс аварии (те же проверки, что в API)
python tools/autopilot_cli.py safety --reset
```

`health` не требует ключа. Остальные команды отправляют `X-API-Key`, если
он задан; без ключа устройство ответит `401`.

## Окно конфигуратора

```bash
python tools/autopilot_cli.py gui
```

Доступны поля «Устройство» и «API-ключ», кнопки поиска, health, старт,
стоп и safety. Окно не блокирует сетевые запросы: они выполняются в фоне.

## Коды возврата

| Код | Значение |
|---:|---|
| 0 | успех |
| 1 | устройство ответило ошибкой или не найдено |
| 2 | неверные аргументы / нет Tkinter |

## Ограничения

- mDNS может быть заблокирован гостевым Wi-Fi; тогда используйте IP.
- Для HTTPS с самоподписанным сертификатом применяйте `--host https://...`
  и доверяйте сертификату на уровне ОС.
