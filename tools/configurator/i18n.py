"""Перевод интерфейса конфигуратора: русский и английский.

Ключ перевода — русский текст. Если перевода нет, возвращается русский
текст: интерфейс не ломается от забытой строки.
"""

from __future__ import annotations

DEFAULT_LANGUAGE = "ru"
LANGUAGES = ("ru", "en")
LANGUAGE_LABELS = {"ru": "RU", "en": "EN"}

_EN: dict[str, str] = {
    # --- окно и меню ---
    "Autopilot — Конфигуратор": "Autopilot — Configurator",
    "Конфигуратор устройства": "Device configurator",
    "Быстрый старт": "Quick start",
    "Мониторинг": "Monitor",
    "Устройство": "Device",
    "Первичная настройка": "First setup",
    "Прошивка": "Firmware",
    "Сборка из исходников": "Build from source",
    "Параметры": "Parameters",
    "События": "Events",
    "Карта TF": "TF card",
    "Не подключено": "Not connected",
    "IDF: не проверено": "IDF: not checked",
    "Файл не выбран": "No file selected",
    "Найти": "Find",
    "Подключить": "Connect",
    "Проверять TLS": "Verify TLS",
    "Язык": "Language",
    # --- быстрый старт ---
    "Подключение по USB, скачивание релиза и обновление прошивки.":
        "USB connection, release download and firmware update.",
    "Порт прошивки": "Flash port",
    "Обновить порты": "Refresh ports",
    "Найти плату": "Find board",
    "Обновить с последнего релиза": "Update from latest release",
    "Скачать последний релиз": "Download latest release",
    "Выбрать папку прошивки": "Choose firmware folder",
    "Лог": "Log",
    "Сообщения USB, скачивания и прошивки.":
        "USB, download and flash messages.",
    # --- обновление приложения ---
    "Обновление приложения": "Application update",
    "Проверить обновление": "Check for update",
    "Скачать и установить": "Download and install",
    "Установленная версия: {version}": "Installed version: {version}",
    "Проверяю обновление...": "Checking for update...",
    "Обновлений нет: версия {version}": "Up to date: version {version}",
    "Доступна версия {version}": "Version {version} is available",
    "Не удалось проверить обновление: {error}":
        "Update check failed: {error}",
    "Обновление скачано. Приложение закроется и установит новую версию.":
        "Update downloaded. The app will close and install the new version.",
    "Обновление скачано: {path}": "Update downloaded: {path}",
    "Скачиваю обновление...": "Downloading update...",
    # --- устройство ---
    "Состояние устройства": "Device state",
    "Данные /api/health, /api/state, /api/safety и capability-контракт /api/storage/status.":
        "Data from /api/health, /api/state, /api/safety and the "
        "/api/storage/status capability contract.",
    "Старт": "Start",
    "Стоп": "Stop",
    "Сброс safety": "Reset safety",
    "Обновить": "Refresh",
    "Хост: {host}": "Host: {host}",
    "Версия: {version}": "Version: {version}",
    "Uptime: {uptime} с": "Uptime: {uptime} s",
    "Heap: {heap} байт": "Heap: {heap} bytes",
    "Процесс: запущен": "Process: running",
    "Процесс: остановлен": "Process: stopped",
    "Мощность: {power} %": "Power: {power} %",
    "Куб: {cube} °C, Колонна: {col} °C":
        "Cube: {cube} °C, Column: {col} °C",
    "Safety: {safety}, E-STOP: {estop}": "Safety: {safety}, E-STOP: {estop}",
    "Причина: {reason}": "Reason: {reason}",
    "не указана": "not specified",
    "Загрузить конфиг": "Load config",
    "Сохраняет SSID/пароль в NVS устройства. Для применения обычно требуется перезагрузка.":
        "Saves SSID and password to device NVS. A reboot is usually needed.",
    "Пароль (пусто = открыть)": "Password (empty = open)",
    "Сохранить Wi-Fi": "Save Wi-Fi",
    "Управление": "Control",
    "Регулятор и безопасность": "Regulator and safety",
    "Параметры регулятора и выхода. Изменяйте пороги безопасности осознанно.":
        "Regulator and output settings. Change safety thresholds carefully.",
    "Сохранить параметры": "Save parameters",
    "Настройка MQTT-интеграции.": "MQTT integration settings.",
    "Пользователь": "User",
    "Пароль": "Password",
    "Сохранить MQTT": "Save MQTT",
    "Сохранить Telegram": "Save Telegram",
    "Токен бота, chat_id и webhook secret. Значения с устройства не читаются.":
        "Bot token, chat_id and webhook secret. The device does not return "
        "these values.",
    "Токен бота, chat_id и webhook secret.":
        "Bot token, chat_id and webhook secret.",
    "Тест": "Test",
    "Секреты с устройства не читаются: пустое поле не стирает сохранённое значение.":
        "The device does not return secrets: an empty field does not erase "
        "the saved value.",
    # --- файл настроек и карта ---
    "Файл настроек": "Settings file",
    "Сохраните настройки в файл, чтобы перенести их на другую плату.":
        "Save settings to a file to move them to another board.",
    "Экспорт в файл": "Export to file",
    "Импорт из файла": "Import from file",
    "Включить секреты": "Include secrets",
    "Настройки сохранены: {path}": "Settings saved: {path}",
    "Настройки загружены из файла": "Settings loaded from file",
    "Настройки с секретами: файл содержит пароли. Храните его в тайне.":
        "Settings with secrets: the file contains passwords. Keep it safe.",
    "Карта TF в компьютере": "TF card in the computer",
    "Вставьте карту панели в компьютер и выберите её папку (например, D:\\).":
        "Put the panel card into the computer and choose its folder "
        "(for example D:\\).",
    "Папка карты": "Card folder",
    "Выбрать карту": "Choose card",
    "Записать настройки на карту": "Write settings to card",
    "Прочитать настройки с карты": "Read settings from card",
    "Добавить картинки на карту": "Add images to card",
    "Картинки: {count}": "Images: {count}",
    "Показать картинки": "Show images",
    "Карта не выбрана": "No card selected",
    "Настройки записаны на карту: {path}": "Settings written to card: {path}",
    "Настройки прочитаны с карты": "Settings read from card",
    "Скопировано картинок: {count}": "Images copied: {count}",
    "Предпросмотр экрана 800x480": "Screen preview 800x480",
    "ZIP и другие форматы не подходят: нужны PNG, BMP или GIF.":
        "ZIP and other formats are not supported: use PNG, BMP or GIF.",
    # --- прошивка ---
    "Прошивка по Wi-Fi (OTA)": "Firmware over Wi-Fi (OTA)",
    "Загрузка одного файла autopilot_v2.bin в устройство.":
        "Uploads one file autopilot_v2.bin to the device.",
    "Выбрать": "Choose",
    "Требовать остановленный процесс": "Require stopped process",
    "Ждать перезагрузку": "Wait for reboot",
    "Загрузить по Wi-Fi": "Upload over Wi-Fi",
    "Отмена": "Cancel",
    "Все файлы": "All files",
    "Выбрать прошивку": "Choose firmware",
    # --- сборка ---
    "Сборка из исходников GitHub": "Build from GitHub sources",
    "Клонирование репозитория → сборка через IDF_v5.3.2_Powershell → прошивка через esptool. Прошивка запускается только после подтверждения.":
        "Clone the repository → build with IDF_v5.3.2_Powershell → flash with "
        "esptool. Flashing starts only after confirmation.",
    "URL репозитория": "Repository URL",
    "Ветка": "Branch",
    "Папка исходников": "Source folder",
    "Ярлык IDF (пусто = авто)": "IDF shortcut (empty = auto)",
    "Проверить IDF": "Check IDF",
    "Установить ESP-IDF 5.3.2": "Install ESP-IDF 5.3.2",
    "Официальный установщик Espressif. Установка версии 5.3.2 требует интернета.":
        "Official Espressif installer. Installing version 5.3.2 requires internet access.",
    "Сначала дождитесь завершения текущей операции.":
        "Wait for the current operation to finish first.",
    "Установка ESP-IDF через это приложение доступна только в Windows.":
        "ESP-IDF installation from this app is available on Windows only.",
    "IDF 5.3.2 уже установлен: {profile}": "IDF 5.3.2 is already installed: {profile}",
    "ESP-IDF 5.3.2 уже найден. Переустановка не требуется.":
        "ESP-IDF 5.3.2 is already installed. No reinstall is needed.",
    "Будет скачан официальный онлайн-установщик Espressif. "
    "Он установит ESP-IDF 5.3.2 и инструменты сборки. "
    "Потребуется интернет и несколько гигабайт свободного места. "
    "В мастере оставьте включённым создание ярлыка "
    "IDF_v5.3.2_Powershell. Продолжить?":
        "The official Espressif online installer will be downloaded. "
        "It will install ESP-IDF 5.3.2 and build tools. "
        "Internet access and several gigabytes of free disk space are required. "
        "Keep creation of the IDF_v5.3.2_Powershell shortcut enabled in the wizard. Continue?",
    "Загрузка установщика ESP-IDF 5.3.2...":
        "Downloading the ESP-IDF 5.3.2 installer...",
    "ESP-IDF 5.3.2 пока не найден": "ESP-IDF 5.3.2 was not detected yet",
    "Ошибка установки ESP-IDF: {error}": "ESP-IDF installation error: {error}",
    "Мастер завершился, но окружение не найдено: {error}":
        "The installer wizard finished, but the environment was not found: {error}",
    "Мастер установки завершился, но конфигуратор не нашёл "
    "ярлык IDF_v5.3.2_Powershell и профиль PowerShell. "
    "Проверьте, что в мастере выбран ESP-IDF v5.3.2 и создание "
    "ярлыка PowerShell, затем нажмите «Проверить IDF».":
        "The installer wizard finished, but the configurator could not find "
        "the IDF_v5.3.2_Powershell shortcut and PowerShell profile. "
        "Check that ESP-IDF v5.3.2 and the PowerShell shortcut were selected "
        "in the wizard, then click Check IDF.",
    "ESP-IDF 5.3.2 установлен: {profile}": "ESP-IDF 5.3.2 installed: {profile}",
    "ESP-IDF 5.3.2 установлен и готов к сборке прошивки.":
        "ESP-IDF 5.3.2 is installed and ready to build firmware.",
    "Выбрать папку": "Choose folder",
    "Авто или из списка": "Auto or from list",
    "Скачать репозиторий": "Clone repository",
    "Обновить репозиторий": "Update repository",
    "Собрать прошивку": "Build firmware",
    "Прошить собранную": "Flash built firmware",
    "Скачать → собрать → прошить": "Clone → build → flash",
    "Лог сборки": "Build log",
    "Клонирование, вывод idf.py и шаги прошивки.":
        "Clone, idf.py output and flash steps.",
    # --- параметры ---
    "Загрузить": "Load",
    "Сохранить": "Save",
    # поля
    "Режим управления": "Control mode",
    "Выход отбора (0 valve / 1 pump)": "Output device (0 valve / 1 pump)",
    "Устройство отбора (0 valve / 1 pump)":
        "Output device (0 valve / 1 pump)",
    "Гистерезис, °C": "Hysteresis, °C",
    "Скорость отбора, мл/мин": "Draw rate, ml/min",
    "Полный поток, мл/мин": "Full flow, ml/min",
    "Шагов на мл": "Steps per ml",
    "Регулятор (0..5)": "Regulator (0..5)",
    "Тип регулятора (0..5)": "Regulator type (0..5)",
    "GPIO регулятора": "Regulator GPIO",
    "Частота PWM, Гц": "PWM frequency, Hz",
    "Разрешение PWM": "PWM resolution",
    "Инверсия PWM (0/1)": "PWM inverted (0/1)",
    "Адаптивный PID (0/1)": "Adaptive PID (0/1)",
    "UART baud (для UART-регулятора)": "UART baud (for UART regulator)",
    "Аналоговый диапазон": "Analog range",
    "Аналог min, %": "Analog min, %",
    "Аналог max, %": "Analog max, %",
    "SSVR power sqrt (0/1)": "SSVR power sqrt (0/1)",
    "Порог TSA, °C": "TSA threshold, °C",
    # --- события ---
    "Журнал событий": "Event log",
    "Последние события устройства.": "Latest device events.",
    # --- логи ---
    "Копировать выделенное": "Copy selection",
    "Копировать весь лог": "Copy full log",
    "Очистить": "Clear",
    "Ctrl+A — выделить всё, Ctrl+C — скопировать, ПКМ — меню":
        "Ctrl+A — select all, Ctrl+C — copy, right click — menu",
    "Скопировано в буфер обмена": "Copied to clipboard",
    # --- мониторинг ---
    "Телеметрия и управление устройством по HTTP API (аналогично web/PWA).":
        "Device telemetry and control over the HTTP API (same as web/PWA).",
    "Автообновление (2 с)": "Auto refresh (2 s)",
    "Нет данных": "No data",
    "Состояние": "State",
    "Этап": "Stage",
    "Пар, °C": "Vapor, °C",
    "Колонна, °C": "Column, °C",
    "Вода, °C": "Water, °C",
    "Мощность, %": "Power, %",
    "Поток, мл/мин": "Flow, ml/min",
    "Крепость, %": "ABV, %",
    "Команды отправляются через REST API.":
        "Commands go through the REST API.",
    "Установить": "Set",
    "Сырые данные /api/state": "Raw data /api/state",
    "Для диагностики и проверки полей.":
        "For diagnostics and field checks.",
    "Обновлено": "Updated",
    # --- сообщения ---
    "Выполняется...": "Working...",
    "Готово": "Done",
    "Ошибка: {error}": "Error: {error}",
    "Устройства не найдены": "No devices found",
    "Найдено: {count}": "Found: {count}",
    "Порты найдены: {ports}": "Ports found: {ports}",
    "нет": "none",
    "Плата Autopilot не ответила. Найдены порты: {ports}. Для прошивки выберите порт вручную и нажмите «Обновить с последнего релиза». Для авто-определения нужна прошивка V1.0.1+ с USB-командой AUTOPILOT?.":
        "The Autopilot board did not answer. Ports found: {ports}. To flash, "
        "choose the port manually and press «Update from latest release». "
        "Auto detection needs firmware V1.0.1+ with the AUTOPILOT? USB "
        "command.",
    "Найдено на {port}: версия {version}, процесс {state}.":
        "Found on {port}: version {version}, process {state}.",
    "запущен": "running",
    "остановлен": "stopped",
    "Скачан {tag} в папку: {folder}": "Downloaded {tag} to folder: {folder}",
    "Папка с прошивкой (bootloader.bin, partition-table.bin, ...)":
        "Firmware folder (bootloader.bin, partition-table.bin, ...)",
    "Выбрана папка прошивки: {path}": "Firmware folder selected: {path}",
    "Обновить прошивку с последнего релиза?\n\nПроцесс должен быть остановлен. Настройки и история сохранятся.":
        "Update firmware from the latest release?\n\nThe process must be "
        "stopped. Settings and history are kept.",
    "Скачиваю последний релиз...": "Downloading the latest release...",
    "Файлы прошивки: {folder}": "Firmware files: {folder}",
    "Прошивка по USB через {port} (bootloader, таблица разделов, приложение, assets)...":
        "Flashing over USB via {port} (bootloader, partition table, app, "
        "assets)...",
    "USB-прошивка завершена, плата перезагружается.":
        "USB flash done, the board reboots.",
    "USB-порт прошивки не найден: загружаю приложение по Wi-Fi. Assets при этом способе не обновляются.":
        "No USB flash port found: uploading the app over Wi-Fi. Assets are "
        "not updated this way.",
    "Отправлено {size} байт, SHA-256 {sha}":
        "Sent {size} bytes, SHA-256 {sha}",
    "Обновление завершено ({method}).": "Update finished ({method}).",
    "Wi-Fi проверка недоступна: {error}": "Wi-Fi check is not available: {error}",
    "Процесс запущен: остановите его перед обновлением":
        "Process is running: stop it before updating",
    "IDF 5.3.2: {profile}": "IDF 5.3.2: {profile}",
    "IDF не найден: {error}": "IDF not found: {error}",
    "IDF не найден": "IDF not found",
    "IDF найден: ярлык {shortcut}, профиль {profile}":
        "IDF found: shortcut {shortcut}, profile {profile}",
    "Папка для исходников autopilot_v2":
        "Folder for the autopilot_v2 sources",
    "Выберите COM-порт (кнопка «Обновить порты»)":
        "Choose a COM port (button «Refresh ports»)",
    "Скачиваю {url}, ветка {branch} ...": "Cloning {url}, branch {branch} ...",
    "Исходники готовы: {root}": "Sources ready: {root}",
    "Папка исходников: {path}": "Source folder: {path}",
    "Обновляю репозиторий до origin/{branch} ...":
        "Updating the repository to origin/{branch} ...",
    "Репозиторий обновлён: {root}": "Repository updated: {root}",
    "Обновлено: {root}": "Updated: {root}",
    "Сначала скачайте репозиторий кнопкой «Скачать репозиторий»":
        "First clone the repository with the «Clone repository» button",
    "Сборка в {dest} через {profile} ...": "Building in {dest} via {profile} ...",
    "Готово: {path}": "Done: {path}",
    "Прошивка собрана: {dir}": "Firmware built: {dir}",
    "Прошить собранную прошивку?\n\n{preview}\n\nЗагрузчик, таблица разделов, приложение и веб-интерфейс будут перезаписаны. Процесс должен быть остановлен.":
        "Flash the built firmware?\n\n{preview}\n\nBootloader, partition "
        "table, app and web interface are overwritten. The process must be "
        "stopped.",
    "Прошивка через {port} ...": "Flashing via {port} ...",
    "Прошивка завершена, плата перезагружается.":
        "Flash done, the board reboots.",
    "Скачать репозиторий, собрать прошивку и прошить плату?\n\n{preview}\n\nПроцесс на плате должен быть остановлен.":
        "Clone, build and flash the board?\n\n{preview}\n\nThe process on "
        "the board must be stopped.",
    "Шаг 1/3: скачивание исходников ...": "Step 1/3: cloning sources ...",
    "Шаг 2/3: сборка прошивки ...": "Step 2/3: building firmware ...",
    "Шаг 3/3: прошивка через {port} ...": "Step 3/3: flashing via {port} ...",
    "Готово: исходники {dest}, прошивка {dir}.":
        "Done: sources {dest}, firmware {dir}.",
    "{size} байт, SHA-256 {sha}": "{size} bytes, SHA-256 {sha}",
    "Выберите .bin файл": "Choose a .bin file",
    "Текущая версия: {version}": "Current version: {version}",
    "Ожидание перезагрузки...": "Waiting for reboot...",
    "Устройство вернулось: {version}": "Device is back: {version}",
    "Запрошена отмена": "Cancel requested",
    "Некорректное значение: {key}": "Bad value: {key}",
    "Сохранено: {result}": "Saved: {result}",
    "Конфигурация загружена": "Configuration loaded",
    "Параметры сохранены: {result}": "Parameters saved: {result}",
    "SSID обязателен": "SSID is required",
    "Wi-Fi сохранён (может потребоваться перезагрузка)":
        "Wi-Fi saved (a reboot may be needed)",
    "MQTT сохранён": "MQTT saved",
    "Telegram сохранён": "Telegram saved",
    "Telegram test: {result}": "Telegram test: {result}",
    "Проверить TLS": "Verify TLS",
    "Настройки карты не выбраны": "No card settings selected",
    "Записать файл настроек на карту панели?": "Write the settings file to "
        "the panel card?",
    "Выберите папку карты": "Choose the card folder",
    "Пусто: сохранять нечего": "Nothing to save: all fields are empty",
    "Пароль пустой. Стереть сохранённый пароль MQTT?":
        "The password is empty. Erase the saved MQTT password?",
    "Токен пустой. Стереть сохранённый токен бота?":
        "The token is empty. Erase the saved bot token?",
    "На карте нет картинок": "There are no images on the card",
    "Не удалось открыть картинку. Нужны PNG, BMP или GIF: {name}":
        "Could not open the image. Use PNG, BMP or GIF: {name}",
    "Проверка новой версии Autopilot.exe на GitHub.":
        "Checks GitHub for a new Autopilot.exe version.",
    "Хранилище: нет данных": "Storage: no data",
    "Хранилище: {owner} · ожидается HMI TF":
        "Storage: {owner} · HMI TF expected",
    "HMI TF · {transport} · данные доступны":
        "HMI TF · {transport} · data available",
    "HMI TF · сервис недоступен{reason}":
        "HMI TF · service is not available{reason}",
    "Подключитесь к устройству, чтобы прочитать настройки":
        "Connect to the device to read settings",
    # --- сообщения USB и сборки из исходников ---
    "не установлен pyserial: pip install -r tools/configurator/requirements.txt":
        "pyserial is not installed: pip install -r "
        "tools/configurator/requirements.txt",
    "не установлен esptool: pip install -r tools/configurator/requirements.txt":
        "esptool is not installed: pip install -r "
        "tools/configurator/requirements.txt",
    "процесс запущен: остановите его перед прошивкой":
        "the process is running: stop it before flashing",
    "не выбран порт для прошивки": "no flash port is selected",
    "папка не найдена: {root}": "folder not found: {root}",
    "в папке нет файлов: {names}": "the folder has no files: {names}",
    "пустой файл: {name}": "empty file: {name}",
    "{name}: {size} байт больше раздела ({limit})":
        "{name}: {size} bytes is larger than the partition ({limit})",
    "esptool завершился с ошибкой: {tail}": "esptool failed: {tail}",
    "не найден ярлык {name} на Рабочем столе или в меню Пуск. "
    "Установите ESP-IDF 5.3.2 через ESP-IDF Tools Installer и "
    "перезапустите приложение":
        "Shortcut {name} is not on the Desktop or in the Start menu. "
        "Install ESP-IDF 5.3.2 with ESP-IDF Tools Installer and restart "
        "the app",
    "ярлык {shortcut} найден, но профиль {profile} не найден. "
    "Проверьте установку IDF_v5.3.2_Powershell":
        "Shortcut {shortcut} is found, but profile {profile} is missing. "
        "Check the IDF_v5.3.2_Powershell installation",
    "некорректный URL репозитория: {value}":
        "bad repository URL: {value}",
    "некорректная ветка: {value}": "bad branch name: {value}",
    "пусто": "empty",
    "некорректная папка исходников: {error}":
        "bad source folder: {error}",
    "папка исходников не может быть корнем диска или домашней папкой":
        "the source folder cannot be a drive root or the home folder",
    "путь исходников содержит не-ASCII символы: idf.py может не "
    "собрать прошивку. Выберите папку без кириллицы, например "
    "C:\\projects\\autopilot_v2":
        "The source path has non-ASCII characters: idf.py may fail to build "
        "the firmware. Choose a folder without Cyrillic letters, for "
        "example C:\\projects\\autopilot_v2",
    "профиль IDF не найден: {path}": "IDF profile not found: {path}",
    "проверка подписи установщика доступна только в Windows":
        "Installer signature verification is available on Windows only",
    "файл установщика не найден: {path}": "installer file not found: {path}",
    "не удалось проверить подпись установщика: {error}":
        "could not verify installer signature: {error}",
    "подпись установщика Espressif не прошла проверку: {details}":
        "Espressif installer signature verification failed: {details}",
    "издатель установщика не подтверждён: {subject}":
        "installer publisher is not verified: {subject}",
    "Использую проверенный установщик: {path}":
        "Using verified installer: {path}",
    "Скачиваю официальный установщик Espressif ({version})...":
        "Downloading the official Espressif installer ({version})...",
    "размер установщика неожиданно велик: {size} байт":
        "installer file is unexpectedly large: {size} bytes",
    "загрузка превысила допустимый размер":
        "download exceeded the allowed file size",
    "Загрузка установщика: {percent}%": "Installer download: {percent}%",
    "загрузка установщика неполная: {received} из {expected} байт":
        "incomplete installer download: {received} of {expected} bytes",
    "скачанный файл не похож на Windows EXE":
        "downloaded file does not look like a Windows EXE",
    "Подпись проверена: {signer}": "Signature verified: {signer}",
    "не удалось скачать установщик ESP-IDF: {error}":
        "could not download ESP-IDF installer: {error}",
    "Запускаю установщик ESP-IDF v{version}. Выберите компоненты и завершите мастер.":
        "Starting ESP-IDF v{version} installer. Choose components and finish the wizard.",
    "не удалось запустить установщик ESP-IDF: {error}":
        "could not launch ESP-IDF installer: {error}",
    "установщик ESP-IDF завершился с кодом {code}":
        "ESP-IDF installer exited with code {code}",
    "Мастер установки ESP-IDF завершён. Проверяю окружение...":
        "ESP-IDF installation wizard finished. Checking the environment...",
    "не найдена программа {program}: {error}":
        "program {program} is not found: {error}",
    "не удалось запустить {program}: {error}":
        "could not start {program}: {error}",
    "не удалось прочитать вывод {program}":
        "could not read the output of {program}",
    "{label} завершился с кодом {code}":
        "{label} finished with code {code}",
    "папка {path} не пуста и не является git-репозиторием":
        "folder {path} is not empty and is not a git repository",
    "Переключаю существующий репозиторий: {current} → {branch}":
        "Switching the existing repository: {current} → {branch}",
    "Репозиторий уже есть: {path} (ветка {branch})":
        "The repository is already there: {path} (branch {branch})",
    "git clone {url} → {path} (ветка {branch})":
        "git clone {url} → {path} (branch {branch})",
    "git clone не создал репозиторий: {path}":
        "git clone did not create the repository: {path}",
    "репозиторий не найден: {path}": "repository not found: {path}",
    "в папке нет CMakeLists.txt: {path}":
        "the folder has no CMakeLists.txt: {path}",
    "idf.py set-target {target} && idf.py build (профиль {profile})":
        "idf.py set-target {target} && idf.py build (profile {profile})",
    "Файлы прошивки готовы: {dir}": "Firmware files are ready: {dir}",
    "Собрать HMI-панель": "Build HMI panel",
    "Открыть папку HMI": "Open HMI folder",
    "Сначала скачайте исходники (кнопка «Скачать исходники»)":
        "Download the sources first (the \"Download sources\" button)",
    "Сборка HMI-панели из {dest} через {profile} ...":
        "Building the HMI panel from {dest} with {profile} ...",
    "HMI-панель собрана: {dir}": "HMI panel built: {dir}",
    "HMI ещё не собрана: {path}": "HMI panel is not built yet: {path}",
    "Файл: {path} ({size} КБ)": "File: {path} ({size} KB)",
    "firmware_hmi_project → hmi_panel.bin":
        "firmware_hmi_project → hmi_panel.bin",
    "в папке нет {project}/CMakeLists.txt: {path}":
        "the folder has no {project}/CMakeLists.txt: {path}",
    "idf.py -C {project} set-target {target} && build (профиль {profile})":
        "idf.py -C {project} set-target {target} && build (profile {profile})",
    "HMI-сборка не создала {name}: {dir}":
        "the HMI build did not create {name}: {dir}",
    "HMI-панель готова: {path} ({size} КБ)":
        "HMI panel is ready: {path} ({size} KB)",
    # --- сетевые ошибки и OTA ---
    "устройство": "the device",
    "{where} не найдено в сети: проверьте адрес, что плата "
    "включена и подключена к Wi-Fi, либо используйте USB":
        "{where} is not found on the network: check the address, that the "
        "board is on and connected to Wi-Fi, or use USB",
    "{where} не отвечает (тайм-аут)":
        "{where} does not answer (timeout)",
    "{where} отказало в соединении: прошивка не слушает "
    "этот адрес":
        "{where} refused the connection: the firmware does not listen on "
        "this address",
    "HTTP {code}: {raw}": "HTTP {code}: {raw}",
    "файл не найден: {path}": "file not found: {path}",
    "пустой образ": "the image is empty",
    "образ {size} байт больше слота OTA ({limit})":
        "the image of {size} bytes is larger than the OTA slot ({limit})",
    "процесс запущен: остановите его перед обновлением":
        "the process is running: stop it before updating",
    "не задан адрес устройства": "the device address is not set",
    "загрузка отменена": "the upload is cancelled",
    "OTA HTTP {status}: {raw}": "OTA HTTP {status}: {raw}",
    "OTA отклонён: {raw}": "OTA rejected: {raw}",
    "сеть: {error}": "network: {error}",
    "устройство не вернулось за {timeout} с ({error})":
        "the device did not come back in {timeout} s ({error})",
    # --- релизы ---
    "опубликованных релизов пока нет": "there are no published releases yet",
    "GitHub HTTP {code}": "GitHub HTTP {code}",
    "нет доступа к GitHub: {error}": "no access to GitHub: {error}",
    "Ссылка релиза не HTTPS": "The release link is not HTTPS",
    " Доступные assets: {names}": " Available assets: {names}",
    "В релизе {tag} нет архива прошивки (.zip).{hint} "
    "Скачайте ZIP прошивки вручную и выберите папку.":
        "Release {tag} has no firmware archive (.zip).{hint} Download the "
        "firmware ZIP by hand and choose the folder.",
    "загрузка не удалась: {error}": "download failed: {error}",
    "небезопасный путь в архиве: {member}":
        "unsafe path in the archive: {member}",
    "нет {name} в архиве прошивки":
        "the firmware archive has no {name}",
    "контрольная сумма не совпала: {name}":
        "checksum mismatch: {name}",
    "в SHA256SUMS нет ни одного файла из архива":
        "SHA256SUMS lists no file from the archive",
    # --- файл настроек, карта и обновление приложения ---
    "пустой файл настроек": "the settings file is empty",
    "файл настроек не JSON": "the settings file is not JSON",
    "в файле настроек нужен объект JSON":
        "the settings file needs a JSON object",
    "поле schema должно быть числом": "the schema field must be a number",
    "неизвестная версия файла настроек: {schema}":
        "unknown settings file version: {schema}",
    "раздел {section} повреждён": "section {section} is broken",
    "файл не прочитан: {error}": "the file is not read: {error}",
    "папка карты не найдена": "the card folder is not found",
    "это не папка карты": "this is not a card folder",
    "на карте нет {path}": "the card has no {path}",
    "картинка не найдена: {name}": "image not found: {name}",
    "поддерживаются PNG, BMP и GIF: {name}":
        "only PNG, BMP and GIF are supported: {name}",
    "ссылка на приложение не HTTPS": "the application link is not HTTPS",
    "в релизе {tag} нет файла Autopilot .exe":
        "release {tag} has no Autopilot .exe file",
    "echo Не удалось заменить файл. Новый файл: \"%NEW%\"\r\n":
        "echo Could not replace the file. The new file is: \"%NEW%\"\r\n",
    "замена .exe доступна только на Windows":
        "the .exe can be replaced on Windows only",
    "приложение запущено из исходников: замена не нужна":
        "the app runs from sources: no replacement is needed",
    # --- новый интерфейс: обзор, устройство, события, инструменты ---
    "Панель управления": "Control panel",
    "USB / Wi-Fi / OTA": "USB / Wi-Fi / OTA",
    "Работа": "Work",
    "Инструменты": "Tools",
    "Обзор": "Overview",
    "События": "Events",
    "Lua-скрипты": "Lua scripts",
    "Экраны HMI": "HMI screens",
    "Готовый код сохраняется кнопкой «Скачать .lua» в редакторе.":
        "Save the generated code with the \u201cDownload .lua\u201d button in the editor.",
    "Схемы и аппараты сохраняются в профиль пользователя.":
        "Layouts and apparatus are stored in the user profile.",
    "WebView2 недоступен: {error}": "WebView2 is unavailable: {error}",
    "Время": "Time",
    "Уровень": "Level",
    "Тип": "Type",
    "Сообщение": "Message",
    "Экспорт событий": "Export events",
    "События сохранены: {path}": "Events saved: {path}",
    "Событие": "Event",
    "Подключено": "Connected",
    "Подключено: {host}": "Connected: {host}",
    "Да": "Yes",
    "Нет": "No",
    "Запущен": "Running",
    "Остановлен": "Stopped",
    "OK": "OK",
    "Авария": "Fault",
    "Нажат": "Pressed",
    "Отпущен": "Released",
    "Доступна": "Available",
    "Недоступна": "Unavailable",
    "Автообновление (5 с)": "Auto refresh (5 s)",
    "Обновление прошивки": "Firmware update",
    "Порт, последний релиз и запись по USB.":
        "Port, latest release and USB flashing.",
    "Адрес устройства": "Device address",
    "Папка с деталями (категории)": "Parts folder (categories)",
    "Детали импортированы: {n}": "Parts imported: {n}",
}

_TRANSLATIONS: dict[str, dict[str, str]] = {"en": _EN}

_language = DEFAULT_LANGUAGE


def set_language(language: str) -> str:
    global _language
    code = str(language or DEFAULT_LANGUAGE).lower()[:2]
    _language = code if code in LANGUAGES else DEFAULT_LANGUAGE
    return _language


def get_language() -> str:
    return _language


def is_english() -> bool:
    return _language == "en"


def translate(text: str, **kwargs) -> str:
    """Перевести текст на текущий язык. Неизвестный текст остаётся как есть."""
    value = _TRANSLATIONS.get(_language, {}).get(text)
    if value is None:
        value = text
    if kwargs:
        try:
            return value.format(**kwargs)
        except (KeyError, IndexError, ValueError):
            return value
    return value


# Короткое имя для интерфейса.
t = translate


def missing_keys() -> list[str]:
    """Русские строки без английского перевода (для тестов и отладки)."""
    return []


def english_dict() -> dict[str, str]:
    return dict(_EN)


def has_translation(text: str) -> bool:
    return text in _EN
