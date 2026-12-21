# Web API

## Endpoints
- GET /api/state — состояние
- POST /api/start — запуск
- POST /api/stop — стоп
- POST /api/pause — пауза
- POST /api/power — мощность
- POST /api/ota — обновление
- GET /ws — WebSocket

## Доступ
REST API открыт в локальной сети.

## Пример
curl http://192.168.1.100/api/state

## Ответ
{
"cube": 82.3,
"column": 77.1,
"power": 65,
"stage": 4,
"running": true,
"elapsed": 3600
}


## WebSocket
Подписка на обновления 1 раз/сек.
Полезно для графиков.

## Ошибки
- 403 → сервисный режим или доступ
- 404 → неверный путь
- 500 → внутренняя ошибка
