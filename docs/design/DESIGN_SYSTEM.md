# Autopilot Design System

Единый источник токенов: `design/tokens.json`. Платформенные файлы генерируются
командой `python tools/gen_design_tokens.py --write`; CI проверяет их актуальность
через `python tools/gen_design_tokens.py --check`.

## Принципы

- **Один набор токенов** для PWA, Windows-конфигуратора, Android и HMI.
- **Тёмная тема по умолчанию**. Светлая тема — отдельное расширение токенов, не замена.
- **Иконки**: Lucide outline, stroke 1.8, размеры 16/20/24.
- **Шрифт UI**: Inter (предпочтительно), fallback Segoe UI / Roboto / system-ui.
- **Шрифт mono**: JetBrains Mono / Cascadia Mono / Consolas.

## Токены

См. `design/tokens.json`. Ключевые группы:

| Группа | Назначение |
|---|---|
| `color.dark.*` | Цвета тёмной темы: фон, поверхности, текст, accent, semantic, focus |
| `typography.scale.*` | Display/Title/Heading/Body/Caption/Mono |
| `spacing.*` | 8pt-сетка: 4/8/12/16/20/24/32/40 |
| `radius.*` | sm=8, md=12, lg=16, xl=20, pill=999 |
| `state.*` | disabled/hover/pressed/focus |
| `layout.*` | max width, sidebar, padding, control height |

`typography.fontFamily.uiCssStack` задаёт проверенный system-first порядок только
для PWA: он сохраняет метрики текста на мобильных экранах и предотвращает
горизонтальный overflow. Остальные платформы используют `ui`/`mono`.

Генерируемые файлы:

| Платформа | Файл |
|---|---|
| PWA | `littlefs/css/tokens.generated.css` (импортируется из `tokens.css`) |
| Windows | `tools/configurator/generated_theme_tokens.py` (импортируется из `theme.py`) |
| Android | `android/app/src/main/java/com/autopilot/app/ui/ThemeTokens.kt` |
| HMI | `firmware_hmi_project/main/design_tokens.h` (подключается из `ui_metrics.h`) |

## Состояния компонентов

| Состояние | Поведение |
|---|---|
| Default | Базовые цвета поверхности/границы |
| Hover | `surfaceHover` или лёгкий overlay |
| Pressed | Более тёмный accent/surface |
| Focus | Видимое кольцо `focus` 2px, без потери контраста |
| Disabled | opacity 0.45, без hover/pressed |
| Error | `danger` border/text, `dangerSoft` background при необходимости |

## Платформенные правила

### Web PWA
- CSS custom properties в `littlefs/css/tokens.css` должны соответствовать `design/tokens.json`.
- Иконки: Lucide SVG inline или спрайт.

### Windows Configurator
- `tools/configurator/theme.py` использует те же цветовые токены.
- Tkinter ограничен: rounded corners/backdrop blur эмулируются Canvas-компонентами; при миграции на PySide6/Qt использовать QSS/QML с теми же токенами.
- Inter поставляется вместе с приложением или загружается из системы; fallback Segoe UI.

### Android
- Jetpack Compose `MaterialTheme`/`colorScheme` маппится из токенов.
- Lucide через vector assets/SVG import; названия экранов/полей синхронизировать с web.

### HMI (LVGL)
- Базовые общие роли берутся из `design_tokens.h`, но видимая тема панели
  задана в `firmware_hmi_project/main/ui/ui_metrics.h`: акцент `#52E1C2`,
  фон `#0B121C`/`#101D2B`, поверхности `#152231`/`#1B2E40`, панель
  `#19293A`/`#2A4053`, текст `#F5FAFF`/`#A5B9CC`, успех `#64E2AC`,
  предупреждение `#FFC857`, опасность `#FF6B60`, графики `#55DAC6`/`#81AEFF`.
  При изменении палитры HMI обновляйте `ui_metrics.h` и правила в
  [`HMI_INTERFACE_RULES.md`](HMI_INTERFACE_RULES.md).
- Сетка 800×480: шапка 52, нижняя навигация 44, отступ 12, gap 8; touch target
  ≥44 px. Шрифты `cyr_12…cyr_32`; размер текста меню переключается в
  «Настройка → Экран → Размер текста меню».
- Не переносить тяжёлые эффекты (blur/backdrop); активные состояния —
  цветом/рамкой. Записи NVS из UI — только через фоновую задачу `ui_state`.

## Ручной ввод параметров

- Шаг кнопок `−`/`+` всегда равен последнему разряду редактируемого значения: `step = 10^-decimals`.
- `decimals` задаётся в реестре `main/control/param_registry.*` и отдаётся API `/api/param`; UI не выводит шаг из строки форматирования.
- PWA, LCD контроллера и HMI LVGL используют одно и то же правило; для старых прошибок без `decimals` PWA сохраняет legacy `step` из API.
- Windows-конфигуратор и Android-редактор JSON показывают `−`/`+` рядом с числовым полем; сгенерированное меню вручную не редактируется.
- Формат значения сохраняется: `2.3 → 2.4`, `78.50 → 78.49`, `12 → 13`.

## Именование

- Экраны/страницы: `Quick`, `Device`, `Setup`, `Firmware`, `Params`, `Events`, `Monitor`.
- Поля API/конфига: использовать канонические имена из API, в UI показывать локализованный label.
- Статусы: `Connected/Disconnected`, `Running/Stopped`, `Error/Warning/OK`.
