# Мини-readme: UI панели HMI

Актуальные правила интерфейса и сборки — в [`docs/design/HMI_INTERFACE_RULES.md`](../../../docs/design/HMI_INTERFACE_RULES.md)
и [`firmware_hmi/README.md`](../../../firmware_hmi/README.md).

| Файл | Назначение |
|---|---|
| `ui_gen_content.c` | Рендер всех 126 экранов дерева: дашборд, графики, параметры, оборудование, настройки, сеть, тест выходов |
| `ui_generated.c/.h` | Таблицы дерева и диспетчер (генерируются, не редактировать вручную) |
| `ui_futuristic.c/.h` | Шапка, панели, карточки, кнопки, шрифты, edit popup |
| `ui_custom_layout.c/.h` | Пользовательские схемы с TF-карты |
| `ui_gestures.c/.h`, `ui_nav.c/.h` | Жесты и история навигации |
| `ui_layout.h`, `ui_metrics.h`, `design_tokens.h` | Сетка 800×480, палитра/токены, размеры |
| `ui_docs.c/.h` | Справка и калькуляторы |
| `fonts/cyr_*.c` | Кириллические шрифты `cyr_12…cyr_32` |

Прошивка использует `ui_gen_content.c` + `ui_generated.c`; старые
`ui_screen_*.c` в сборку не входят и оставлены как история макетов.
