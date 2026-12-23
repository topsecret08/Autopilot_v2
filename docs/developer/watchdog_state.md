# Watchdog и синхронизация состояния

## Watchdog registry

Реестр задач защищён mutex. Мониторная задача выполняет под ним только
короткий проход по записям: обновляет возраст и флаг overdue, увеличивает
счётчик просрочек и копирует диагностические поля в локальный буфер.

Запись в журнал, задержка перед reboot и сам reboot выполняются после
освобождения mutex. Это важно для wd_feed()/wd_register(): зависший или
просроченный участник не должен блокировать обновление отметок других задач
из-за журналирования либо паузы перед перезагрузкой.

Вызовы wd_register() требуют непустое имя. wd_feed() безопасно игнорирует
пустое имя и вызов до инициализации реестра.

## State mutex

Создание recursive mutex — обязательная часть state_init(). При нехватке
памяти запуск останавливается через ESP_ERROR_CHECK, а не продолжает работу
с незащищёнными state_snapshot()/state_lock().

state_snapshot() даёт согласованную копию относительно тех групповых
обновлений, которые выполняются под state_lock()/state_unlock(). Сырой
указатель state_get() остаётся legacy-интерфейсом для control-кода: его нельзя
считать автоматически защищённым. При добавлении нового кода следует
использовать state_snapshot() для чтения и короткие state_lock() секции для
связанных записей. Нельзя держать state_lock() во время I/O, ожидания очередей,
задержек или вызова сетевых функций.

Полная миграция старых одиночных записей через state_get() не входит в эту
итерацию: её нужно выполнять по отдельным владельцам/подсистемам, чтобы не
внести задержки в циклы safety и control.

## Diagnostic name storage

Task names are copied into the monitor's fixed-size diagnostic buffer with a
bounded byte copy and an explicit trailing NUL. The monitor owns this scratch
buffer and performs all logging only after releasing the registry mutex.
Registration also stores names in the same fixed-size registry field, so the
monitor never needs to copy an unbounded caller string into diagnostics.
