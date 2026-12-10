<p align="center">
  <img src="../littlefs/icons/icon-192.png" width="96" height="96" alt="Autopilot">
</p>

# Документация «Autopilot»

Документация разделена на три уровня. Начинайте с того, который совпадает
с вашей ролью; каждый раздел самодостаточен.

| Уровень | Для кого | Что внутри |
|---|---|---|
| [Пользователь](user/QUICK_START.md) | Владелец аппарата | быстрый старт, PWA на телефон, FAQ, видео |
| [Сервис](service/SERVICE_MANUAL.md) | Монтажник, ремонтник | разборка, замена узлов, тесты, дерево поиска неисправностей |
| [Разработчик](developer/ARCHITECTURE.md) | Программист | архитектура, API, сборка, тесты |
| [Железо](hardware/CONNECTIONS_ALL.md) | Инженер-схемотехник | сводная схема всех модулей, распиновка, BOM, питание, CAN/TF |

## Быстрые ссылки

- [QUICK_START.md](user/QUICK_START.md) — от распаковки до первого запуска.
- [PWA_INSTALL.md](user/PWA_INSTALL.md) — установка веб-интерфейса как приложения.
- [FAQ.md](user/FAQ.md) — частые вопросы.
- [developer/OTA_SIGNING.md](developer/OTA_SIGNING.md) - подпись образа прошивки для OTA, ключи, первая прошивка по USB.
- [RELEASES.md](RELEASES.md) - какой коммит и какие артефакты входят в каждый релиз.
- [README_TECHNICAL.md](../README_TECHNICAL.md) — прежний технический обзор проекта (архитектура, API, BOM, CI, ограничения).
- [KNOWN_LIMITATIONS.md](KNOWN_LIMITATIONS.md) - что не включено в управление, что значит degraded.
- [TROUBLESHOOTING.md](service/TROUBLESHOOTING.md) — дерево диагностики.
- [API.md](developer/API.md) — реальные эндпоинты прошивки.
- [BUILD.md](developer/BUILD.md) — `idf.py build`, тесты, littlefs-образ.
- [HMI_INTERFACE_RULES.md](design/HMI_INTERFACE_RULES.md) — правила интерфейса
  HMI 800×480 и [наброски экранов](design/hmi_sketches.html).
- [LVGL9_MIGRATION.md](developer/LVGL9_MIGRATION.md) — проверенные версии
  LVGL/esp_lvgl_port и план перехода с LVGL 8.
- [CONNECTIONS_ALL.md](hardware/CONNECTIONS_ALL.md) — полная сводная схема подключения всех модулей.
- [MODULES_WIRING.md](hardware/MODULES_WIRING.md) — сборка из готовых модулей
  (Arduino-стиль): две схемы PNG и таблицы подключений.
- [wiring_diagram.svg](hardware/wiring_diagram.svg) — прежняя SVG-схема подключения.
- [bom.csv](hardware/bom.csv) — спецификация компонентов.
- [HMI_DATA_SERVICE_CONTRACT.md](developer/HMI_DATA_SERVICE_CONTRACT.md) — контракт HMI TF data service по Wi-Fi HTTP.
- [HMI_SD_VALIDATION.md](developer/HMI_SD_VALIDATION.md) — чеклист валидации миграции SD → HMI TF на железе.
- [PRODUCTION_MODULES.md](PRODUCTION_MODULES.md) — обзор production-модулей
  прошивки и отличий от исходного ТЗ.
- [MODES_FLOWCHARTS.md](developer/MODES_FLOWCHARTS.md) — подробные блок-схемы
  всех режимов процесса: дистилляция, ректификация, пивоварня, ПВК, НБК,
  вакуум, двойная перегонка и брожение.
- [INDEPENDENT_WATCHDOG.md](hardware/INDEPENDENT_WATCHDOG.md) — аппаратная
  защита нагрева от зависания МК (эталонная схема, испытания).
- [THIRD_PARTY_NOTICES.md](legal/THIRD_PARTY_NOTICES.md) — сторонние компоненты
  и их лицензии.
- [LEGAL_REVIEW.md](legal/LEGAL_REVIEW.md) — материалы для юридической проверки.
- [CODE_STRUCTURE.md](developer/CODE_STRUCTURE.md) — структура кода и план
  упорядочивания.
- Приложения: [APP.md](user/APP.md) (Windows), [AUTOPILOT_APP.md](user/AUTOPILOT_APP.md)
  (Android), [CONFIGURATOR.md](user/CONFIGURATOR.md) (конфигуратор).

> **Статус документации.** Схема и BOM описывают референсную сборку на
> модулях, которые поддержаны кодом. Видео-туториалы пока не записаны —
> см. [video_links.md](user/video_links.md), там перечислены темы и
> требования к записи, без фиктивных ссылок.
