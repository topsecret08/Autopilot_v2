# MQTT

## Назначение
Интеграция с Home Assistant, Node-RED.

## Настройки
- Брокер: IP/порт (1883)
- Client ID: autopilot-01
- Логин/пароль

## Топики
- /autopilot/state — JSON
- /autopilot/cmd — команды
- /autopilot/events — события
- /autopilot/sensors — датчики

## MQTT Discovery
Home Assistant автоматически обнаружит:
- Датчики температуры
- Управление мощностью
- Статус процесса

## Пример
topic: autopilot/state
payload: {
"cube": 82.3,
"column": 77.1,
"power": 65,
"stage": 4,
"running": true
}

## Команды
autopilot/cmd/start → "1"
autopilot/cmd/stop → "1"
autopilot/cmd/power → "65"


## Ошибки
- Не подключается → порт
- Отключается → keep-alive
- Дубли сообщений → QoS
