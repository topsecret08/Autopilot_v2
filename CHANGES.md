# v2.3.8 — телеметрия и Telemetry Studio

Контроллер V2.3.8, HMI 2.3.8, протокол CAN HMI 2.3.8.

- **Телеметрия без нагрузки на ESP32:** WebSocket отдаёт кэшированные температуры DS18B20 и NTC; путь телеметрии не запускает новые измерения, не опрашивает I²C и не пишет во flash.
- **Telemetry Studio для Windows и Linux:** графики датчиков и мощности, выбор каналов, масштабирование, запись и анализ CSV на компьютере.
- **Самостоятельная Windows-сборка:** добавлен pipeline PyInstaller для portable EXE и контрольной суммы SHA-256.
- **Точность температур:** согласовано отображение двух знаков после запятой для температур и трёх знаков для диагностики NTC.
- **Документация и тесты:** добавлены проверки контракта телеметрии, CSV и PWA; обновлены инструкции для запуска и анализа данных.

См. подробный список в [CHANGELOG.md](CHANGELOG.md).

# v2.3.7 — без API-ключа, защита HMI и сброс Wi‑Fi

Контроллер V2.3.7, HMI 2.3.7, протокол CAN HMI 2.3.7.

- Удалён API-ключ: веб-интерфейс, REST API, Android, конфигуратор и CLI
  работают в локальной сети без X-API-Key.
- Защита API и HMI: CORS allowlist и проверка Host/Origin/Content-Type;
  setup AP панели `Autopilot-HMI-Setup` — WPA2 с паролем на экране и
  таймаутом 10 минут.
- Безопасность HMI-канала: OTA по CAN отключён (обновление контроллера
  только по Wi‑Fi), рецепты не запускают процесс без подтверждения START,
  уставки и профили не меняются во время работы.
- Сброс Wi‑Fi из веб-интерфейса (`POST /api/wifi/forget`) возвращает плату
  в режим `Autopilot-setup`.
- Конструктор экранов: имя схемы до 31 символа, как читает панель.

См. подробный список в [CHANGELOG.md](CHANGELOG.md).

# v2.3.6 — стабильный setup AP, быстрая PWA и резервный Wi‑Fi

Контроллер V2.3.6, HMI 2.3.6, протокол CAN HMI 2.3.6.

- SoftAP `Autopilot-Setup` стабильно поднимается после чистой прошивки:
  освобождена внутренняя RAM под `SoftAP + provisioning`.
- PWA быстрее загружается по HTTPS (keep-alive, больше сокетов), исправлены
  404 на `/`, лимит заголовков 4096 Б и пропущенные JS-модули.
- Поиск Wi‑Fi не рвёт STA-соединение; резервный Wi‑Fi AWH2 с `RESULT`,
  независимые CAN/Wi‑Fi, редактор адреса резерва и тест выходов 2…6.
- Исправления MCP23017/I²C, watchdog/health/OTA и новый LVGL-интерфейс HMI.

См. подробный список в [CHANGELOG.md](CHANGELOG.md).

# v2.3.5 — калибровка датчиков и чистка

Контроллер V2.3.5, HMI 2.3.5, протокол CAN HMI 2.3.5.

См. подробный список в [CHANGELOG.md](CHANGELOG.md).

# v2.3.4 — NTC на ADS1115

Контроллер V2.3.4, HMI 2.3.4, протокол CAN HMI 2.3.4.

См. подробный список в [CHANGELOG.md](CHANGELOG.md).

# v2.3.3 — маршруты с query, resume и закрытый setup AP

Контроллер V2.3.3, HMI 2.3.3, протокол CAN HMI 2.3.3.

См. подробный список в [CHANGELOG.md](CHANGELOG.md).

# v2.3.2 — стабильные роли 1-Wire и очистка AI

Контроллер V2.3.2, HMI 2.3.2, протокол CAN HMI 2.3.2.

См. подробный список в [CHANGELOG.md](CHANGELOG.md).

# v2.3.1 — аудит, headless-контроллер и CAN HMI

Контроллер V2.3.1, HMI 2.3.1, протокол CAN HMI 2.3.1.

См. подробный список в [CHANGELOG.md](CHANGELOG.md).

# v2.3.0 — конструктор экранов и аппарата

## Обновление после релиза

- **Windows-приложение: новый интерфейс и встроенные редакторы.** Меню
  сгруппировано, «Устройство» показывает карточки связи/процесса/безопасности
  и хранилища с автообновлением, «События» — таблицу с фильтрами и экспортом.
  Вкладка «Параметры» убрана. В окне приложения открываются конструктор
  Lua-скриптов и редактор экранов HMI.
- **Windows-приложение:** на странице «Сборка» доступна сборка
  HMI-панели (`firmware_hmi_project` → `hmi_panel.bin`) и открытие папки с
  готовым образом.

## Главное: HMI-редактор

- **Конструктор экранов режимов:** 8 вкладок, каждая схема отдельным файлом,
  `layouts/index.json` и NVS `ui/screen_<mode>`.
- **Как в Photoshop:** мультивыделение, папки слоёв со сворачиванием, поиск,
  `F2`, контекстные меню, история, направляющие из линеек, зум 50–300 %,
  `Ctrl+колесо` и `Space`-панорама, `Alt`-копия, выравнивание и «вписать».
- **Графики:** до 4 серий, свой цвет и подпись, метки стадий `stg`.
- **Данные:** пороги, условия показа, шкалы, графики, слайдеры, поля ввода,
  баннеры аварий; команды и уставки без кода.
- **Конструктор аппарата:** 174 прозрачные детали, 13 категорий, порты
  N/E/S/W, автоматические трубы, подсборки, вставка PNG или группой слоёв.
- **Публикация:** ZIP, публикация всех режимов на карту, автосохранение,
  бэкапы, `hmi_panel.bin` в релизе.

## Совместимость

Контроллер V2.3.0, HMI 2.3.0, протокол CAN HMI 2.3.0; минимальные версии —
из `VERSION.json`.

---

# v2.2.0 — завершающая итерация

## Правка: сетка меню, читаемые параметры и свайпы (UX)

- **Главное меню**: плитки переведены в сетку 4×2 (два ряда по 168 px)
  вместо четырёх рядов карточек по 70 px. Внутри плитки 70 px помещалось
  только 42 px под иконку+заголовок+подпись, поэтому текст обрезался и
  оставались одни иконки. Добавлен `ui_fut_tile()` (иконка сверху,
  заголовок и подпись под ней).
- **Параметры**: 11 строк по 32 px (519 px контента) не влезали в 480 px,
  из-за чего ряд кнопок уезжал вниз, а подписи читались с трудом. Теперь
  сетка 3×4 из ячеек по 70 px + ряд действий 56 px ровно укладывается в
  экран; значение меняется касанием ячейки в попапе `ui_fut_edit_value()`.
- **Шапка и подвал**: заголовок шапки ограничен `flex_grow` + `LONG_DOT`,
  длинные названия («Безопасность / E-STOP») больше не выдавливают правый
  блок за границу. В подвале — подсказка по жестам вместо энкодера.
- **Свайпы как в Android** (`ui/ui_gestures.c`, `ui/ui_nav.c`): свайп вправо
  от левой кромки — назад, влево от правой кромки — вперёд, сверху вниз —
  «шторка» с иконками быстрого доступа, снизу вверх — панель быстрых
  переходов. История назад/вперёд общая для меню и ручных экранов; жест
  гасит `CLICKED` через `lv_indev_wait_release()`, чтобы свайп не нажимал
  плитку под пальцем.
- **Справка и калькуляторы с SD** (`ui/ui_docs.c`): leaf-экраны справки и
  калькуляторов больше не рисуют заглушку «данные появятся после
  подключения телеметрии». Справка читает `/sdcard/help` (индекс статей +
  читалка с прокруткой), калькуляторы — `/sdcard/calc` (inputs/outputs/
  formula); формулы считаются безопасным арифметическим парсером
  (`+ - * /`, скобки, `table_lookup(t)`), без запуска кода с карты. Если
  карты или папки нет — явное сообщение об этом.
- `gen_ui.py` обновлён: диспетчер генерирует вызовы `ui_docs_help_create`/
  `ui_docs_calc_create`, навигация идёт через `ui_nav_show`.

Проверено: HMI собирается `idf.py build` (ESP-IDF v5.3.2), `tools/tests`
(92 passed), host-тест протокола `PROTO TEST OK`.

## Последняя правка: текст на экране (P19)

- **Причина отсутствия текста**: все шрифты `main/ui/fonts/cyr_XX.c` собраны
  в сжатом формате LVGL (`.bitmap_format = 1`). В `sdkconfig.defaults` был
  указан несуществующий символ `CONFIG_LV_FONT_COMPRESSED`, а реальная опция
  LVGL 8.4 называется `CONFIG_LV_USE_FONT_COMPRESSED`. Пока она выключена,
  `lv_font_get_bitmap_fmt_txt()` пишет warning и возвращает `NULL` для каждой
  литеры — поэтому иконки/плитки (это изображения) видны, а текста нет.
- **Исправление**: в `sdkconfig.defaults` добавлено
  `CONFIG_LV_USE_FONT_COMPRESSED=y`, устаревший символ убран.
  `CONFIG_LV_FONT_FMT_TXT_LARGE=y` оставлен (запас по размеру cmap), но
  причиной была именно сжатость шрифтов: диапазон `0x400–0x4FF` (256 глифов)
  помещается в `uint16_t range_length` и без этой опции.
  `CONFIG_LV_FONT_ANTIALIAS` не добавлялся — такого символа в LVGL 8.x нет,
  антиалиасинг задаётся bpp самого шрифта.

Проверено: HMI и контроллер собираются `idf.py build` (ESP-IDF v5.3.2),
в сгенерированном `sdkconfig` есть `CONFIG_LV_USE_FONT_COMPRESSED=y`;
host-тесты и `tools/tests` проходят.

## Предыдущая правка: сенсор GT911 (P18)

- **Сенсор GT911**: в `waveshare_rgb_lcd_port.c` поле `tp_io_config.scl_speed_hz`
  установлено в `0` (вместо удаления). Legacy I2C panel IO драйвер отвергает
  ненулевое/неинициализированное значение с `ESP_ERR_INVALID_ARG`; явный `0`
  совпадает с официальным примером Waveshare.
- Версия HMI поднята до `2.2.0`.

Проверено: HMI и контроллер собираются `idf.py build` (ESP-IDF v5.3.2),
host-тесты и `tools/tests` проходят.

## Предыдущая правка: сенсор и шрифты (P17)

- **Сенсор GT911**: в `waveshare_rgb_lcd_port.c` убрана строка
  `tp_io_config.scl_speed_hz = I2C_MASTER_FREQ_HZ;` — legacy I2C panel IO
  драйвер отвергает это поле (`ESP_ERR_INVALID_ARG`), из-за чего тач не
  инициализировался. После пересборки GT911 должен подняться.
- **Текст на экране**: в `sdkconfig.defaults` добавлены
  `CONFIG_LV_FONT_DEFAULT_MONTSERRAT_14=y` и `CONFIG_LV_FONT_FMT_TXT_LARGE=y` —
  дефолтный шрифт и большие таблицы cmap для 4-bpp шрифтов `cyr_XX`.
  `CONFIG_LV_FONT_ANTIALIAS` из исходного пакета в LVGL 8.3 отсутствует,
  поэтому не добавлялся (иначе только warning об неизвестном символе).
- Версия HMI поднята до `2.2.0`.

Проверено: HMI и контроллер собираются `idf.py build` (ESP-IDF v5.3.2),
host-тесты и `tools/tests` проходят.

## Предыдущая правка: исправления по аудиту инициализации (P1–P10)

Аудит `app_main` нашёл десять дефектов; здесь исправлены все, кроме
аппаратного энкодера (для него в проекте нет назначенных пинов — это
решение по железу, а не правка кода).

1. **P1 — переполнение стека HTTP-задачи.** `HTTPD_DEFAULT_CONFIG()` даёт
   ровно 4096 Б, а `h_db_export()` держал на стеке `cols[16][64]` (1024 Б),
   `line[1024]`, `val[512]`, `sql`/`pragma`/`query` — плюс 4 КБ построчного
   буфера. Теперь `line[4096]` — файловый `static`, а `cfg.stack_size = 8192`.
2. **P2 — `ESP_ERROR_CHECK` в путях I2C/тача.** `waveshare_rgb_lcd_exio_set_bits()`,
   `waveshare_rgb_lcd_backlight_on()` и сброс GT911 больше не вызывают
   `abort()`: ошибки возвращаются как `esp_err_t`. Инициализация тача стала
   необязательной — при сбое GT911 печатается предупреждение, `touch_handle`
   остаётся `NULL`, панель и UI поднимаются. `tp_io_config.scl_speed_hz`
   исправлен с `0` на `I2C_MASTER_FREQ_HZ` (400 кГц).
3. **P3 — Wi-Fi-резерв.** Добавлены `SO_RCVTIMEO`/`SO_SNDTIMEO` (1 с),
   `connect()` с таймаутом 3 с через `select()`, мьютекс вокруг `send()`
   (CAN/OTA и задача больше не перемешивают кадры), лог `errno` при отказе
   соединения, корректная остановка с ожиданием задачи (до 5 с), а не
   «забыли и ушли». `hmi_wifi_reserve_stop()` больше не оставляет вторую
   задачу при повторном `init()`.
4. **P3/P10 — дефолтный хост.** `192.168.4.1` — это собственный SoftAP панели,
   то есть клиент подключался к самому себе. Дефолт теперь пустой: резерв не
   стартует, пока адрес контроллера не задан в NVS (экран «Сеть»).
5. **P4 — CAN на GPIO19/20.** Пины вынесены под `#ifndef`, чтобы их можно
   было переопределить из сборки, и задокументировано, что 19/20 — это
   нативные USB D-/D+: при активном TWAI USB-Serial/JTAG (консоль и
   прошивка по USB) недоступны, нужен UART-порт.
6. **P5 — недостижимые экраны.** «Подготовка», «Диагностика», «Система»
   теперь открываются из экрана «Режимы» (их `*_update()` уже вызывались
   телеметрией, но попасть на экраны было нельзя).
7. **P6 — висячие указатели экранов.** Добавлены обработчики `LV_EVENT_DELETE`
   для главного меню, ректификации, «Подготовки», «Диагностики» и «Системы»:
   статики обнуляются, `ui_screen_menu_set_active()` и update-функции больше
   не пишут в удалённые объекты.
8. **P7 — утечка экранов.** `on_mode_click`, `on_back_click` и callback
   help/calculators создавали новый экран, не удаляя старый — каждый переход
   оставлял целое дерево в куче. Теперь старый экран удаляется через
   `lv_obj_del_async()` (как уже делал `main.c`).
9. **P8 — куча LVGL во внутренней RAM.** `CONFIG_LV_MEM_CUSTOM=y` означает
   `malloc()`, а без `CONFIG_SPIRAM_USE_MALLOC` крупные блоки шли во
   внутреннюю RAM и конкурировали с bounce-буфером панели. Включены
   `CONFIG_SPIRAM_USE_MALLOC`, `SPIRAM_MALLOC_ALWAYSINTERNAL=16384`,
   `SPIRAM_MALLOC_RESERVE_INTERNAL=32768`.
10. **P9 — мгновенный пуск.** Короткое нажатие на режим только открывает его
    экран; команда `{"cmd":"start"}` уходит по `LV_EVENT_LONG_PRESSED`
    (удержание), поэтому случайное касание больше не запускает процесс.
11. **P10 — SD без ретрая.** `hmi_storage_init()` пробует mount 3 раза с
    паузой 250 мс (на железе первый `sdmmc_card_init` давал `0x107` на
    ещё не поднявшейся карте). Тень CH422G теперь не «предполагается»:
    при первом обращении в чип пишется известное состояние `0x0A`.

Проверено: HMI и контроллер собираются `idf.py build` (ESP-IDF v5.3.2),
host-тесты (`host tests: OK`) и `tools/tests` проходят.

## Предыдущая правка: переполнение стека задачи Wi-Fi-резерва

Новый лог платы: панель, тач, CAN и HTTP-сервис поднимаются, а сразу после
`boot: wifi reserve -> 192.168.4.1:3333` прилетает

```
assert failed: xQueueGenericSend queue.c:937
Backtrace: sys_sem_signal <- lwip_netconn_do_gethostbyname <- tcpip_thread
```

Это не lwIP: он падает на уже испорченной куче. Причина арифметическая.
В `firmware_hmi_project/main/hmi_wifi_reserve.c` задача `hmi_wifi_res`
создавалась со стеком 4096 Б, а её локальные данные на стеке составляли
**4129 Б** ещё до первого вызова:

- `uint8_t buf[HMI_WIFI_RESERVE_RXBUF]` — 2047 + 6 + 16 = **2069 Б**;
- `wifi_hmi_parser_t parser` — `payload[2047]` + поля = **2060 Б**
  (`sizeof` проверен на хосте по `protocol/wifi_hmi/wifi_hmi_proto.h`).

Стек переполнялся при входе в задачу, затирая соседнюю кучу; `gethostbyname()`
для `192.168.4.1` идёт через семафор lwIP, и `xSemaphoreGive()` получал
испорченный дескриптор — отсюда assert в `queue.c:937`
(`pvItemToQueue == NULL && uxItemSize != 0`) и `abort()`.

Исправлено в `firmware_hmi_project/main/hmi_wifi_reserve.c`:

1. Приёмный буфер и парсер вынесены в файловые `static s_rx_buf` / `s_parser`
   (задача-клиент одна) — со стека ушли все 4129 Б.
2. Стек задачи увеличен 4096 → **8192 Б**: остаётся место на цепочку
   `recv()`/`send()` lwIP, callback и резолв имени.
3. Резолв адреса вынесен в `resolve_host()`: сначала
   `esp_netif_str_to_ip4()` (обычный случай — IP-литерал, DNS не задействован),
   и только для настоящего имени вызывается `gethostbyname()` с проверкой
   `h_addrtype`/`h_length`.

Что смотреть в новом логе: строка `boot: wifi reserve -> ...` больше не должна
обрываться assert'ом; если контроллер в сети, появится
`I hmi_wifi_reserve: connected to <host>:<port>`, иначе — тихие повторы
подключения раз в 2 с (это нормально, пока нет контроллера).

## Предыдущая правка: сверка с официальным репозиторием Waveshare

Сравнил наш board bring-up с `github.com/waveshareteam/ESP32-S3-Touch-LCD-7`
(`examples/ESP-IDF/08_lvgl_v8_demo`, `03_SD_Test`, `06/07_TWAI*` и карта платы
`BOARD_WAVESHARE_ESP32_S3_TOUCH_LCD_7.h` из Arduino-библиотеки). Пины RGB, тайминги,
16 МГц PCLK, RGB565, `pclk_active_neg`, выравнивания, I2C 8/9, последовательности
сброса GT911 `0x2C`/`0x2E` и подсветки `0x1E`, пины SD 11/12/13 и SPI2 — совпадали.
Исправлены реальные расхождения.

### 1. Стек задачи LVGL — в PSRAM (было: 16 КБ во внутренней RAM)

Официальный пример держит стек задачи LVGL в PSRAM:
`adapter_config.stack_in_psram = true`, `task_stack_size = 12 * 1024`. Именно
внутренней RAM не хватало и на задачу, и на DMA-bounce-буфер панели — отсюда оба
падения (`LVGL task create failed`, затем `no mem for bounce buffer`).

`firmware_hmi_project/main/main.c`:
- первым делом пробуется
  `xTaskCreatePinnedToCoreWithCaps(lvgl_task, "lvgl", 12*1024, NULL, 4, NULL, 1, MALLOC_CAP_SPIRAM)`;
- если PSRAM-стек не создался — прежний фолбэк 16/12/8 КБ во внутренней RAM,
  и в этом случае bounce-буфер автоматически уменьшается до 6 строк;
- лог: `lvgl task: 12288 B stack in PSRAM` / `... in internal RAM`.

`firmware_hmi_project/sdkconfig.defaults`:
- `CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY=y` (на ESP32-S3 значение по умолчанию
  `y`, теперь задано явно: без него `xPortcheckValidStackMem()` отвергает стек в PSRAM).

### 2. TF CS — EXIO0, а не EXIO4

Официальный `03_SD_Test` пишет в CH422G (0x38) значение `0x0A` — «pull down the CS
pin of the SD». Карта платы: EXIO1 = TP_RST, EXIO2 = подсветка, EXIO3 = LCD_RST,
значит CS = EXIO0.

`firmware_hmi_project/components/waveshare_rgb_lcd_port.h`:
- `WAVESHARE_EXIO_TF_CS` 0x10 → **0x01**, добавлены `WAVESHARE_EXIO_TP_RST 0x02`,
  `WAVESHARE_EXIO_LCD_BL 0x04`, `WAVESHARE_EXIO_LCD_RST 0x08`;
- `firmware_hmi_project/components/waveshare_rgb_lcd_port.c`: тень EXIO инициализируется
  `0x0A` (значение официальных примеров), сброс тача и подсветка сохраняют бит CS,
  а не «бит 4»;
- `hmi_storage.c/.h`: комментарии и лог про EXIO0.

Прежняя логика «снять CS при ошибке» не делала ничего: гасился EXIO4, а карта держалась
выбранной только потому, что предыдущие записи (`0x2C/0x2E/0x1E`) оставляли EXIO0 = 0.

### 3. Direct mode дисплея (официальный tear-avoid «Mode 3»)

`firmware_hmi_project/main/main.c`:
- вместо двух собственных буферов 800×480×2 в PSRAM берутся фреймбуферы самой панели:
  `esp_lcd_rgb_panel_get_frame_buffer(s_panel, 2, &fb0, &fb1)`;
- `disp_drv.direct_mode = 1`, `full_refresh = 1`;
- `esp_lcd_panel_draw_bitmap()` получает свой же фреймбуфер, драйвер его узнаёт и только
  переключает отображаемый буфер — полнокадрового `memcpy` больше нет;
- экономия ~1,5 МБ PSRAM (было ~3,0 МБ на дисплей, стало ~1,5 МБ) и десятков
  миллисекунд на кадр;
- `flush_ready` по-прежнему отдаётся сразу после `draw_bitmap` — так же делает
  `esp_lvgl_port` для RGB-панелей (переключение буфера происходит на VSYNC).

### 4. Bounce-буфер — снова 10 строк, как у Waveshare

`EXAMPLE_RGB_BOUNCE_LINES` возвращён к 10 (16 000 Б) — теперь внутренней RAM хватает,
потому что стек LVGL ушёл в PSRAM. Ограничение из официального заголовка
`size * N = width * height`, N чётное, соблюдено: 8000 × 48 = 384 000. Размер
передаётся в `waveshare_esp32_s3_rgb_lcd_init(num_fbs, bounce_lines, ...)`.

### 5. Убраны мёртвые символы конфига

`CONFIG_EXAMPLE_LVGL_PORT_TASK_CORE` и `CONFIG_EXAMPLE_LVGL_PORT_AVOID_TEAR_ENABLE`
удалены из `firmware_hmi_project/sdkconfig.defaults`: Kconfig с этими символами живёт
в официальном примере (`main/Kconfig.projbuild`), у нас его нет, и IDF их просто
игнорировал с предупреждением. Ядро 1 задаётся в коде.

### Ожидаемый лог после прошивки

```
I hmi_main: boot: before lvgl task: internal free=... largest=...
I hmi_main: lvgl task: 12288 B stack in PSRAM
I hmi_main: boot: before rgb lcd init: internal free=... largest=...
I lcd_port: RGB 800x480 fbs=2 bounce=10 lines (16000 B), internal free=... largest=...
I lcd_port: Initialize RGB LCD panel
...
I hmi_main: ui: LVGL draws into panel frame buffers 0x... / 0x...
I hmi_main: HMI ready: 800x480, ...
I hmi_main: ui: main screen created
I hmi_main: alive: heap=... psram=...
```

Если PSRAM-стек не создастся, в логе будет `PSRAM stack failed` и `bounce=6 lines` —
это штатный откат.

### Важно при сборке

`sdkconfig.defaults` применяется только при создании `sdkconfig`:

```
cd firmware_hmi_project
rm -f sdkconfig sdkconfig.old
idf.py build
```

## Предыдущая правка: `no mem for bounce buffer` (RGB-панель)

Новый лог платы: задача LVGL создаётся (`lvgl task: 16384 B stack`), но сразу после
этого падает инициализация панели:

```
I hmi_main: boot: before lvgl task: internal free=70299 largest=31744 psram free=6127104
I hmi_main: lvgl task: 16384 B stack
E lcd_panel.rgb: lcd_rgb_panel_alloc_frame_buffers(185): no mem for bounce buffer
E lcd_panel.rgb: esp_lcd_new_rgb_panel(353): alloc frame buffers failed
```

Причина в цифрах: `largest=31744` — замер **до** создания задачи LVGL. Стек 16 КБ + TCB
вырезаются из этого же непрерывного блока, остаётся ~15,4 КБ, а RGB-драйверу нужен
bounce-буфер `800 × 10 × 2 = 16 000` Б DMA-памяти во внутренней RAM. Не хватало
~600 байт, отсюда `ESP_ERR_NO_MEM` и `abort()`. Фреймбуферы не виноваты: они в PSRAM
(`fb_in_psram=1`, свободно 6,1 МБ).

Что изменено:

`firmware_hmi_project/components/waveshare_rgb_lcd_port.h`
- `EXAMPLE_RGB_BOUNCE_LINES` 10 → 6: bounce-буфер 9 600 Б вместо 16 000 Б, с запасом
  к остатку блока. Кадр по-прежнему отдаётся 80 DMA-чанками (прерывание ~каждые 300 мкс
  при PCLK 16 МГц) — на картинку не влияет.

`firmware_hmi_project/sdkconfig.defaults`
- `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP=y`: буферы Wi-Fi/LWIP выделяются в PSRAM первыми.
  Без этого AP+STA занимали ~120 КБ внутренней RAM (в логе до задачи LVGL свободно
  всего 70 КБ), а внутренняя RAM нужна DMA и стекам задач. В корневом проекте
  контроллера эта опция уже была, в HMI — нет.

`firmware_hmi_project/main/main.c`
- добавлен замер `boot: before rgb lcd init: internal free=... largest=...`
  непосредственно перед `waveshare_esp32_s3_rgb_lcd_init()`.

`firmware_hmi_project/components/waveshare_rgb_lcd_port.c`
- перед созданием панели печатается
  `RGB 800x480 fbs=2 bounce=6 lines (9600 B), internal free=... largest=...`,
  чтобы следующий отказ по памяти был виден без догадок.

### Важно при сборке

`sdkconfig.defaults` применяется только при создании `sdkconfig`. Чтобы новая опция
PSRAM попала в сборку, удалите старый `sdkconfig` (или `idf.py fullclean` + `rm sdkconfig`)
и соберите заново:

```
cd firmware_hmi_project
rm -f sdkconfig sdkconfig.old
idf.py build
```

Проверить, что опция применилась: `grep SPIRAM_TRY_ALLOCATE_WIFI_LWIP sdkconfig`
должен дать `=y`.

### Ожидаемый лог после прошивки

```
I hmi_main: boot: before lvgl task: internal free=... largest=...
I hmi_main: lvgl task: 16384 B stack
I hmi_main: boot: before rgb lcd init: internal free=... largest=...
I lcd_port: RGB 800x480 fbs=2 bounce=6 lines (9600 B), internal free=... largest=...
I lcd_port: Initialize RGB LCD panel
...
I hmi_main: HMI ready: 800x480, ...
I hmi_main: ui: create overlays
I hmi_main: ui: main screen created
I hmi_main: alive: heap=... psram=...
```

Если снова `no mem for bounce buffer` — в логе будет видно `largest` прямо перед
панелью: при `largest < 9600` дальше снижать `EXAMPLE_RGB_BOUNCE_LINES` до 2–3 либо
уменьшать `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL` (сейчас 16 КБ: мелкие аллокации
остаются во внутренней RAM).

## Предыдущая правка: `LVGL task create failed`
Лог платы подтвердил, что SD в порядке (`SD mounted at /sdcard`, `manifest refreshed`,
`HMI data store ready`), а панель не рисует по другой причине: после `CAN HMI ready`
шло `E hmi_main: LVGL task create failed`. К концу `app_main` (Wi-Fi + RGB-панель +
GT911 + объекты LVGL уже заняли внутреннюю RAM) 16 КБ непрерывной внутренней памяти
не выделялись, задача LVGL не создавалась, UI не строился — отсюда пустой экран и «висит».

`firmware_hmi_project/main/main.c`:
- задача LVGL создаётся сразу после мьютекса, до инициализации дисплея и LVGL-объектов,
  пока внутренняя куча целая;
- UI ждёт бинарный семафор `s_ui_ready`, который отдаётся в конце `app_main` (после
  панели, `lv_disp_drv_register`, индева и тика), поэтому порядок лога сохранён:
  `HMI ready` по-прежнему печатается до `ui: ...`;
- если 16 КБ не выделились, пробуются 12 КБ и 8 КБ — панель не останется без UI
  из-за одной неудачной попытки;
- добавлен лог памяти `internal free / largest / psram free` на шагах
  `boot: before lvgl task`, `ui: task start`, `boot: done`.

Что смотреть в новом логе: `boot: before lvgl task: internal free=... largest=...` —
`largest` должен быть заметно больше 16 КБ; если снова `lvgl task create failed`,
там будет видно, сколько реально осталось.

`firmware_hmi_project/sdkconfig.defaults` / корневой `sdkconfig.defaults`:
`CONFIG_FATFS_MAX_LFN=255` (длинные имена файлов на SD).

## Исправления после первого запуска
- HMI: первый экран создаётся в задаче LVGL (стек 16 КБ), а не в `app_main`; добавлены
  boot-логи и heartbeat `alive: heap/psram` каждые 5 с.
- SD/FATFS: включены длинные имена (`CONFIG_FATFS_LFN_HEAP`, `CONFIG_FATFS_MAX_LFN=255`) —
  иначе `manifest.json` и файлы рецептов падают с `FR_INVALID_NAME` (`errno=22`).
- HMI: `CONFIG_ESP_MAIN_TASK_STACK_SIZE=8192`.

## Ввод с тач-панели
- Числовые поля PID, «Параметров» и «Тонких настроек» открывают редактор
  `ui_fut_edit_value` с границами и шагом (клапаны 0…6553.5 с, проценты 0…100 и т.д.);
  значение применяется к экрану, отправка — кнопкой «ПРИМЕНИТЬ».
- Текстовые поля (имя профиля, путь рецепта) получили экранную клавиатуру:
  `ui_fut_keyboard()`/`ui_fut_keyboard_bind()`, клавиатура скрыта до фокуса.

## OTA
- `hmi_can_ota_file()` больше не грузит образ в RAM: чтение блоками по 1024 байта,
  CRC32 считается инкрементально (`hmi_crc32_feed`).
- `OTA_BEGIN`/`OTA_END` дублируются по Wi-Fi, если CAN не ответил.
- `OTA_STATUS` отдаёт признак ошибки; HMI хранит его (`hmi_can_get_ota_error`)
  и показывает на экране диагностики.

## Wi-Fi ACK
- HMI принимает ACK по Wi-Fi: rx-callback складывает 8-байтовые кадры в очередь,
  `hmi_wait_ack()`/`hmi_cmd_data()` проверяют и CAN, и Wi-Fi. Команды по резервному
  каналу теперь подтверждаются.

## Профили
- Активный слот подсвечивается зелёным по данным `PROFILE_LIST`.
- «ЗАГРУЗИТЬ» выполняет синхронную загрузку и показывает результат или ошибку.
- Имя до 32 символов сохраняется одной командой `profile_save` c `name`.

## Рецепты
- «ПРОВЕРИТЬ» читает файл и показывает размер и первую строку.
- Список до 32 файлов.

## Диагностика
- Добавлены: ошибка OTA, версия прошивки HMI, версия контроллера.
- Новая команда протокола `CAN_HMI_CMD_VERSION` (0x27), обработчик на контроллере,
  чтение в HMI; проверка макроса в host-тестах.

## Документация
- `files/v2.2_hmi_guide.md`: ввод значений, профили, рецепты, диагностика, автотюн, OTA.
- CHANGELOG дополнен пользовательским описанием.

## Проверки
- host-тесты: OK; PROTO TEST OK; версии согласованы.
- `idf.py build` и стенд не выполнялись: ESP-IDF и плат в окружении нет.

## Ограничения
- Сборка HMI/контроллера не проверена; возможны замечания компилятора LVGL/IDF.
- Список рецептов — только корень `/sdcard/recipes`, без подкаталогов.
- Прогресс автотюна — статусом, без графика.

## Правка: всё меню — проектное дерево, без заглушек

- **Единый рендер.** `ui/ui_gen_content.c` рисует все 216 экранов
  `ui_tree/menu_tree.json`: узлы — сетку своих детей, листья — рабочие экраны
  по семействам (`dash_`, `charts_`, `journal_`, `alarms_`, `report_`,
  `params_`, `equipment_`, `limits_`, `recipe_*`, `prep_`, `diag_`, `sys_`).
  Источники: CAN-телеметрия, файлы SD, настройки NVS/`mode_settings`, состояние
  и версии ESP-IDF. Экранов с текстом «данные появятся позже» больше нет.
- **Корень — четыре плитки**: РЕЖИМЫ / ПОДГОТОВКА / ДИАГНОСТИКА / СИСТЕМА,
  с числом подразделов. У остальных узлов в подвале кнопка НАЗАД.
- **Генератор.** `gen_ui.py` больше не создаёт скелеты и ручные экраны: всё,
  кроме справки/калькуляторов, идёт через `ui_gen_content_create()`; по
  умолчанию пишет в `firmware_hmi_project/main/ui` (`--out` переопределяет).
- **Контроль.** `tools/check_ui_coverage.py` падает, если у экрана дерева нет
  рендера. Кнопки без обработчиков (сброс аварий, обновление отчёта) подключены.
- **Быстрый доступ** (шторка/панель) ведёт в разделы проектного дерева.