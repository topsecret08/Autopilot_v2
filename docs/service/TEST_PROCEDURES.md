# Процедуры тестирования

Для приёмки конкретного собранного контроллера используйте основной протокол:
[ON_DEVICE_ACCEPTANCE.md](ON_DEVICE_ACCEPTANCE.md). Он отделяет безопасную
read-only диагностику от физических испытаний и содержит критерии PASS/WARN/FAIL.

Дополнительные процедуры:

- [SAFETY_VERIFICATION.md](SAFETY_VERIFICATION.md) — E-STOP, защитное реле,
  обратная связь исполнительных устройств, fail-safe и стендовые испытания.
- [SERVICE_MANUAL.md](SERVICE_MANUAL.md) — обслуживание, монтаж и ремонт.
- [TROUBLESHOOTING.md](TROUBLESHOOTING.md) — поиск неисправностей.
- [hardware/SENSORS_ACTUATORS.md](../hardware/SENSORS_ACTUATORS.md) —
  назначение и электрические особенности модулей.
- [hardware/CONNECTIONS_ALL.md](../hardware/CONNECTIONS_ALL.md) — схема
  подключения конкретных узлов.

## Автоматические проверки

Из корня репозитория:

~~~bash
python3 tools/hardware_acceptance.py --url http://autopilot.local
python3 -m unittest tools.tests.test_hardware_acceptance -v
~~~

hardware_acceptance.py выполняет только HTTP GET и чтение WebSocket-телеметрии.
Он не включает и не переключает исполнительные выходы. Успешный скрипт не
заменяет физические испытания E-STOP, защитного контактора, датчиков и
нагрузок на реальном стенде.

Для пяти минут контроля сети:

~~~bash
python3 tools/hardware_acceptance.py --url http://autopilot.local --samples 300 --interval 1
~~~

Если HMI входит в комплектацию:

~~~bash
python3 tools/hardware_acceptance.py --url http://autopilot.local --require-hmi
~~~

Не подключайте рабочую силовую нагрузку, пока обязательные пункты
[приёмочного протокола](ON_DEVICE_ACCEPTANCE.md) не имеют результата PASS,
а каждый WARN не объяснён и документирован.
