<p align="center">
  <img src="../littlefs/icons/icon-192.png" width="96" height="96" alt="Autopilot">
</p>

# Документация Autopilot

Выберите маршрут по своей задаче:

| Роль | Начните здесь | Следующий шаг |
|---|---|---|
| Владелец установки | [Быстрый старт](user/QUICK_START.md) | [Руководство пользователя](user/USER_GUIDE.md) |
| Установка PWA | [PWA на телефон и ПК](user/PWA_INSTALL.md) | [FAQ](user/FAQ.md) |
| Монтажник | [Схема подключений](hardware/CONNECTIONS_ALL.md) | [Датчики и актуаторы](hardware/SENSORS_ACTUATORS.md) |
| Приёмка устройства | [Проверка на реальном контроллере](service/ON_DEVICE_ACCEPTANCE.md) | [Проверка безопасности](service/SAFETY_VERIFICATION.md) |
| Сервис | [Сервис-мануал](service/SERVICE_MANUAL.md) | [Поиск неисправностей](service/TROUBLESHOOTING.md) |
| Разработчик | [Архитектура](developer/ARCHITECTURE.md) | [Сборка и тесты](developer/BUILD.md) |

## Важные документы

- [ON_DEVICE_ACCEPTANCE.md](service/ON_DEVICE_ACCEPTANCE.md) — пошаговая приёмка Wi-Fi, PWA, HMI/CAN, датчиков, исполнительных выходов и E-STOP.
- [TEST_PROCEDURES.md](service/TEST_PROCEDURES.md) — карта процедур и автоматических проверок.
- [API.md](developer/API.md) и [API_ROUTES.md](developer/API_ROUTES.md) — HTTP API контроллера и HMI.
- [HMI_DATA_SERVICE_CONTRACT.md](developer/HMI_DATA_SERVICE_CONTRACT.md) — обмен данными с HMI TF по Wi-Fi HTTP.
- [MODES_FLOWCHARTS.md](developer/MODES_FLOWCHARTS.md) — схемы стадий режимов.
- [COMPATIBILITY.md](COMPATIBILITY.md) и [KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md) — поддерживаемые конфигурации и ограничения.
- [SECURITY.md](SECURITY.md) — модель безопасности.
- [RELEASES.md](RELEASES.md) — история версий.

## Примечание о проверках

Сборка и CI проверяют программную часть. Они не могут подтвердить качество радиоканала в корпусе, правильность монтажа, калибровку датчиков или реальное размыкание силовой цепи. Для этого нужен стенд и [протокол испытаний на устройстве](service/ON_DEVICE_ACCEPTANCE.md).
