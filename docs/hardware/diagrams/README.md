# Схемы подключения (PNG)

Сводная схема по актуальному `main/config.h` (V2.3.7):

- `connection_scheme.png` — GPIO, все 12 устройств на I2C (включая ADS1115 #3/#4 для NTC),
  питание и безопасность, CAN/HMI и TF-карта; собирает `render_scheme.py`.
  Встроена в [`../MODULES_WIRING.md`](../MODULES_WIRING.md).

Изображения, встроенные в [`../CONNECTIONS_ALL.md`](../CONNECTIONS_ALL.md):

- `connections_all.png` — датчики, I2C-модули, актуаторы, CAN/HMI, Wi-Fi и клиенты;
- `power_safety.png` — силовая цепь, E-STOP, safety relay и внешний watchdog.

Схемы сборки из готовых модулей (Arduino-стиль), встроенные в
[`../MODULES_WIRING.md`](../MODULES_WIRING.md), собирает `render_modules.py`:

- `modules_i2c.png` — ESP32-S3 DevKitC-1, шина I2C (5 В / 3.3 В / GND / SDA / SCL) и 9 I2C-модулей;
- `modules_io.png` — дискретные входы/выходы, 1-Wire, HX711, A4988, CAN и цепь питания.

Источник истины для подписей — `../../main/config.h` и `../../sdkconfig`. При изменении распиновки или замене модулей **обновляйте не только таблицы, но и PNG**, иначе схема и текст разойдутся.

## Как пересобрать

Нужны Python 3.x и Pillow:

```powershell
py -3.14 -m pip install pillow
py -3.14 render.py
py -3.14 render_modules.py
py -3.14 render_scheme.py
```

Скрипт ищет шрифты Segoe UI в `C:\Windows\Fonts` и при отсутствии использует DejaVuSans. PNG записываются в эту же папку. В `render.py` есть проверки: если подпись не помещается в прямоугольник, сборка падает с ошибкой — это защита от обрезанного текста.

## Легенда

Цвета прямоугольников и типы линий поясняются прямо на изображениях (нижняя полоса `Обозначения`). Сплошная линия — подключение, пунктир — опция/альтернатива.
