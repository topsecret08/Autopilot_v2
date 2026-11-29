"""Render PNG wiring diagrams used by ../CONNECTIONS_ALL.md.

Usage:
    py -3.14 render.py

Requires Pillow. Fonts are loaded from C:\\Windows\\Fonts when available,
with a DejaVuSans fallback. The script writes both PNGs next to itself,
so it can be run from any working directory.
"""
from __future__ import annotations

from math import atan2, cos, sin
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

OUT_DIR = Path(__file__).resolve().parent

FONT_TITLE = [r"C:\Windows\Fonts\segoeuib.ttf", "DejaVuSans-Bold.ttf"]
FONT_BODY = [r"C:\Windows\Fonts\segoeui.ttf", "DejaVuSans.ttf"]


def font(candidates: list[str], size: int) -> ImageFont.FreeTypeFont:
    for path in candidates:
        try:
            return ImageFont.truetype(path, size)
        except OSError:
            continue
    return ImageFont.load_default()  # type: ignore[return-value]


ft_title = font(FONT_TITLE, 28)
ft_h1 = font(FONT_TITLE, 40)
ft_box = font(FONT_TITLE, 24)
ft_body = font(FONT_BODY, 20)
ft_small = font(FONT_BODY, 19)

INK = "#0B1F2A"
MUTED = "#5A7180"
WHITE = "#FFFFFF"
ARROW = "#31566B"

COLORS = {
    "ctrl": "#124A6E",
    "sensor": "#0F6E63",
    "i2c": "#4A3F86",
    "act": "#9A5B16",
    "hmi": "#1F6F43",
    "client": "#4A5B66",
    "bus": "#6B7F8C",
    "danger": "#9B2C2C",
}


def box(d: ImageDraw.ImageDraw, x: int, y: int, w: int, h: int, title: str,
        lines: list[str], color: str) -> None:
    """Box with a title and up to N body lines. Layout is checked explicitly."""
    need = 42 + len(lines) * 24 + 6
    if need > h:
        raise ValueError(f"box '{title}': need {need}px, got h={h}")
    for text in [title, *lines]:
        fnt = ft_box if text == title else ft_body
        if d.textlength(text, font=fnt) + 32 > w:
            raise ValueError(f"box '{title}': line '{text}' is wider than {w}px")
    d.rounded_rectangle((x, y, x + w, y + h), radius=16, fill=color,
                        outline=INK, width=3)
    d.text((x + 16, y + 10), title, font=ft_box, fill=WHITE)
    for i, line in enumerate(lines):
        d.text((x + 16, y + 42 + i * 24), line, font=ft_body, fill=WHITE)


def _dashed_line(d: ImageDraw.ImageDraw, a: tuple[int, int],
                 b: tuple[int, int], color: str, width: int) -> None:
    dx, dy = b[0] - a[0], b[1] - a[1]
    length = (dx * dx + dy * dy) ** 0.5
    if length == 0:
        return
    ux, uy = dx / length, dy / length
    pos = 0.0
    while pos < length:
        end = min(pos + 16, length)
        d.line((a[0] + ux * pos, a[1] + uy * pos,
                a[0] + ux * end, a[1] + uy * end), fill=color, width=width)
        pos += 26


def arrow(d: ImageDraw.ImageDraw, pts: list[tuple[int, int]],
          color: str = ARROW, width: int = 4, label: str | None = None,
          label_dy: int = -22, dashed: bool = False) -> None:
    for a, b in zip(pts, pts[1:]):
        if dashed:
            _dashed_line(d, a, b, color, width)
        else:
            d.line((a, b), fill=color, width=width, joint="curve")
    (x1, y1), (x2, y2) = pts[-2], pts[-1]
    ang = atan2(y2 - y1, x2 - x1)
    size = 15
    p1 = (x2 - size * cos(ang - 0.55), y2 - size * sin(ang - 0.55))
    p2 = (x2 - size * cos(ang + 0.55), y2 - size * sin(ang + 0.55))
    d.polygon([(x2, y2), p1, p2], fill=color)
    if label:
        mx = (x1 + x2) // 2
        my = (y1 + y2) // 2 + label_dy
        d.text((mx, my), label, font=ft_small, fill=MUTED)


def band(d: ImageDraw.ImageDraw, x1: int, y1: int, x2: int, y2: int,
         title: str) -> None:
    d.rounded_rectangle((x1, y1, x2, y2), radius=24,
                        fill="#F4F7F9", outline="#D3DEE5", width=2)
    d.text((x1 + 24, y1 + 14), title, font=ft_title, fill=INK)


def legend(d: ImageDraw.ImageDraw, x1: int, y1: int, x2: int, y2: int,
           items: list[tuple[str, str]]) -> None:
    d.rounded_rectangle((x1, y1, x2, y2), radius=20,
                        fill="#F4F7F9", outline="#D3DEE5", width=2)
    d.text((x1 + 24, y1 + 8), "Обозначения", font=ft_box, fill=INK)
    sx = x1 + 24
    for label, color in items:
        d.rounded_rectangle((sx, y1 + 54, sx + 30, y1 + 80), radius=6,
                            fill=color, outline=INK, width=1)
        d.text((sx + 40, y1 + 54), label, font=ft_small, fill=INK)
        sx += 40 + int(d.textlength(label, font=ft_small)) + 44
    d.text((x1 + 24, y1 + 100),
           "Сплошная линия — подключение, пунктир — альтернатива. "
           "Подписи у линий — шина или вывод ESP32-S3.",
           font=ft_small, fill=MUTED)


def make_signals() -> None:
    W, H = 3240, 2010
    img = Image.new("RGB", (W, H), WHITE)
    d = ImageDraw.Draw(img)

    d.text((60, 30), "Automatika — схема подключения всех модулей",
           font=ft_h1, fill=INK)
    d.text((60, 84),
           "Сигналы и модули. Источник истины: main/config.h, sdkconfig.",
           font=ft_body, fill=MUTED)

    # --- 1. Датчики ---
    band(d, 40, 130, 3200, 640, "1. Датчики")
    box(d, 70, 195, 430, 380, "ESP32-S3 (U1)", [
        "headless: HMI по CAN",
        "GPIO 8/9 — I2C",
        "GPIO 4 — 1-Wire",
        "GPIO 5/6 — HX711",
        "GPIO 7 — E-STOP",
        "GPIO 40 — уровень",
    ], COLORS["ctrl"])

    direct = [
        (700, 190, "DS18B20 x2", ["GPIO4, подтяжка 4.7 кОм", "куб + колонна"]),
        (700, 305, "HX711", ["DOUT GPIO5", "SCK GPIO6"]),
        (700, 420, "E-STOP NC", ["GPIO7, pull-up", "активный high"]),
        (700, 535, "Поплавок уровня", ["GPIO40, active low", "гистерезис 2 %"]),
    ]
    for x, y, t, lines in direct:
        box(d, x, y, 500, 100, t, lines, COLORS["sensor"])

    i2c_sens = [
        (1360, 190, "ADS1115 #1 0x48",
         ["A0 давление 4–20 мА", "A1 вакуум, A2 пролив", "A3 пары MQ-3"]),
        (1360, 330, "ADS1115 #2 0x49",
         ["A0 PT-506 через 165 Ом", "A1–A3 ZMPT101B"]),
        (1360, 470, "BMP280 0x77 / XGZP 0x6D",
         ["поправка кипения", "давление куба / захлёб"]),
    ]
    for x, y, t, lines in i2c_sens:
        box(d, x, y, 560, 124, t, lines, COLORS["i2c"])

    box(d, 2650, 190, 490, 110, "DS3231 0x68", [
        "RTC + CR2032",
        "время/дата журнала",
    ], COLORS["i2c"])

    for i, (_, y, _, _) in enumerate(direct):
        arrow(d, [(500, 250 + i * 80), (620, 250 + i * 80),
                  (620, y + 46), (692, y + 46)],
              label="GPIO" if i == 0 else None)

    for i, (_, y, _, _) in enumerate(i2c_sens):
        arrow(d, [(500, 430 + i * 10), (1240, 430 + i * 10),
                  (1240, y + 55), (1352, y + 55)],
              color=COLORS["bus"], label="I2C SDA/SCL" if i == 0 else None)

    box(d, 2040, 330, 560, 178, "MCP23017 0x21 — входы", [
        "GPB0 XKC-Y25-V диоптр",
        "GPB1 XKC-Y25-V overflow",
        "GPB2 геркон флегмы",
        "делитель 10к/22к + RC",
    ], COLORS["i2c"])
    box(d, 2650, 330, 490, 178, "Уровень 5 В", [
        "XKC-Y25-V ×2",
        "10к/22к + RC → 3.3 В",
        "не напрямую в GPIO",
    ], COLORS["sensor"])
    arrow(d, [(2650, 419), (2032, 419)], color=COLORS["bus"], label="GPB0/1")
    arrow(d, [(500, 580), (1980, 580), (1980, 520), (2032, 520)],
          color=COLORS["bus"])

    # --- 2. I2C-модули и актуаторы ---
    band(d, 40, 665, 3200, 1285, "2. I2C-модули и актуаторы")
    box(d, 70, 735, 430, 470, "ESP32-S3 (U1)", [
        "I2C: GPIO8 SDA / GPIO9 SCL",
        "PWM GPIO14 — нагрев",
        "PWM GPIO38 — LSA",
        "GPIO15/16/39 — шаговик",
        "GPIO41 — соленоид",
        "GPIO42 — зуммер",
        "GPIO47 — safety relay",
        "GPIO48 — внешний WDT",
    ], COLORS["ctrl"])

    modules = [
        (700, 720, "MCP23017 0x21",
         ["GPA0–7 — 8 SSR", "GPB0–2 — входы уровня"]),
        (700, 860, "PCA9685 0x40",
         ["0 HEADS, 1 BODY", "2 TAILS, 3 REFLUX"]),
        (700, 1000, "Grove SSR 0x11",
         ["0 охлаждение, 1 вода", "2 мешалка, 3 резерв"]),
        (700, 1140, "MCP4725 0x60",
         ["0–3.3 В на вход нагрева", "альтернатива GPIO14"]),
    ]
    for x, y, t, lines in modules:
        box(d, x, y, 520, 120, t, lines, COLORS["i2c"])

    act1 = [
        (1400, 720, "8-канальный SSR",
         ["головы/тело/хвосты", "мешалка/охлаждение", "флегма/3ф ТЭН/резерв"]),
        (1400, 860, "Клапаны + серво",
         ["HEADS/BODY/TAILS", "дефлегматор"]),
        (1400, 1000, "Реле/насосы",
         ["охлаждение, вода", "мешалка"]),
        (1400, 1140, "Нагрев 220 В",
         ["SSR-40DA или SSVR", "через DAC/PWM14"]),
    ]
    for x, y, t, lines in act1:
        box(d, x, y, 560, 120, t, lines, COLORS["act"])

    act2 = [
        (2080, 720, "LSA-TH3P40Y",
         ["GPIO38 PWM 2 кГц", "PWM → 0–5/0–10 В"]),
        (2080, 860, "A4988 + NEMA17",
         ["STEP 15 / EN 16 / DIR 39", "опция: I2C-stepper 0x20"]),
        (2080, 1000, "Соленоид / зуммер",
         ["GPIO41 PWM 25 Гц", "GPIO42 через транзистор"]),
        (2080, 1140, "Безопасность",
         ["GPIO47 safety relay", "GPIO48 WDT DONE"]),
    ]
    for x, y, t, lines in act2:
        box(d, x, y, 560, 120, t, lines, COLORS["act"])

    for i, (_, y, _, _) in enumerate(modules):
        arrow(d, [(500, 800 + i * 35), (620, 800 + i * 35),
                  (620, y + 60), (692, y + 60)],
              color=COLORS["bus"], label="I2C" if i == 0 else None)
    for (_, ym, _, _), (_, ya, _, _) in zip(modules, act1):
        arrow(d, [(1220, ym + 60), (1392, ya + 60)])
    for i, (_, ya, _, _) in enumerate(act2):
        arrow(d, [(500, 940 + i * 35), (2050, 940 + i * 35),
                  (2050, ya + 60), (2072, ya + 60)],
              label="GPIO" if i == 0 else None)
    arrow(d, [(1220, 920), (2040, 920), (2040, 940), (2072, 940)],
          color=COLORS["i2c"], dashed=True, label="опция", label_dy=-18)

    # --- 3. CAN, HMI, клиенты ---
    band(d, 40, 1310, 3200, 1840, "3. CAN, HMI и клиенты")
    box(d, 70, 1400, 430, 300, "ESP32-S3 (U1)", [
        "CAN TX GPIO17",
        "CAN RX GPIO18",
        "500 кбит/с",
        "Wi-Fi HTTP API / MQTT",
    ], COLORS["ctrl"])
    box(d, 700, 1390, 520, 210, "CAN-трансивер", [
        "контроллер: внешний TJA1051",
        "CANH / CANL, витая пара",
        "120 Ом на каждом конце",
    ], COLORS["bus"])
    box(d, 1400, 1370, 560, 320, "HMI-панель", [
        "Waveshare ESP32-S3-Touch-LCD-7",
        "LVGL 800×480",
        "GPIO19 TXD / GPIO20 RXD",
        "onboard TJA1051",
        "Wi-Fi: HMI data service",
        "AP: Automatika-HMI-Setup",
    ], COLORS["hmi"])
    box(d, 2060, 1370, 540, 320, "HMI TF-карта", [
        "MOSI GPIO11, SCK GPIO12",
        "MISO GPIO13 (только HMI!)",
        "CS = CH422G EXIO4",
        "help/lessons/tests/recipes/logs",
    ], COLORS["hmi"])
    box(d, 2700, 1370, 440, 320, "Клиенты", [
        "телефон / ПК",
        "PWA, Android",
        "Windows-конфигуратор",
    ], COLORS["client"])

    arrow(d, [(500, 1470), (692, 1470)], label="CAN")
    arrow(d, [(1220, 1490), (1392, 1490)], label="CANH/CANL")
    arrow(d, [(1960, 1510), (2052, 1510)])
    arrow(d, [(500, 1620), (2660, 1620), (2660, 1680), (2692, 1680)],
          color=COLORS["bus"], label="Wi-Fi HTTP API")
    arrow(d, [(2600, 1650), (2692, 1650)],
          color=COLORS["bus"], label="GET /api/hmi-storage")

    legend(d, 40, 1860, 3200, 1990, [
        ("ESP32 / логика", COLORS["ctrl"]),
        ("датчик", COLORS["sensor"]),
        ("I2C-модуль", COLORS["i2c"]),
        ("актуатор", COLORS["act"]),
        ("HMI / хранилище", COLORS["hmi"]),
        ("клиент", COLORS["client"]),
        ("шина", COLORS["bus"]),
    ])

    img.save(OUT_DIR / "connections_all.png", "PNG")
    print("connections_all.png")


def make_power() -> None:
    W, H = 2500, 1380
    img = Image.new("RGB", (W, H), WHITE)
    d = ImageDraw.Draw(img)
    d.text((60, 30), "Automatika — питание и безопасность",
           font=ft_h1, fill=INK)
    d.text((60, 84), "Эталонная логика. Механический E-STOP обязателен.",
           font=ft_body, fill=MUTED)

    band(d, 40, 130, 2460, 560, "1. Силовая цепь")
    steps = [
        (60, 210, 280, "220 В AC", ["вход"]),
        (390, 210, 280, "УЗО 30 мА", ["защита человека"]),
        (720, 210, 280, "Предохранитель", ["5 A"]),
        (1050, 210, 280, "Варистор", ["275 В AC"]),
        (1380, 210, 280, "EMI-фильтр", ["250 В 6 A"]),
        (1710, 210, 300, "E-STOP", ["механический разрыв фазы"]),
        (2060, 210, 360, "Нагрузка", ["нагрев + БП 5 В"]),
    ]
    for x, y, w, t, lines in steps:
        color = COLORS["danger"] if t == "E-STOP" else COLORS["act"]
        if t == "УЗО 30 мА":
            color = COLORS["danger"]
        box(d, x, y, w, 130, t, lines, color)
    for a, b in zip(steps, steps[1:]):
        arrow(d, [(a[0] + a[2], 275), (b[0] - 6, 275)],
              color=COLORS["danger"], width=3)

    box(d, 70, 390, 620, 130, "БП 5 В",
        ["импульсный, отдельная линия"], COLORS["act"])
    box(d, 830, 390, 620, 130, "3.3 В",
        ["AMS1117 / DC-DC", "ESP32, датчики, I2C"], COLORS["ctrl"])
    box(d, 1590, 390, 810, 130, "5/12 В актуаторы",
        ["клапаны, реле, насосы, вентиляторы"], COLORS["act"])
    arrow(d, [(2240, 340), (2240, 365), (380, 365), (380, 382)])
    arrow(d, [(690, 455), (822, 455)])
    arrow(d, [(2240, 340), (2240, 365), (1990, 365), (1990, 382)])

    band(d, 40, 590, 2460, 1210, "2. Разрешение нагрева и аппаратная защита")
    box(d, 70, 680, 520, 150, "GPIO7",
        ["сигнал E-STOP в прошивку", "не заменяет механику"], COLORS["ctrl"])
    box(d, 70, 880, 520, 150, "GPIO47",
        ["разрешение safety-реле", "heartbeat от safety_gate"], COLORS["ctrl"])
    box(d, 70, 1080, 520, 100, "GPIO48",
        ["DONE watchdog, каждые 100 мс"], COLORS["ctrl"])

    box(d, 760, 880, 520, 150, "Внешний WDT",
        ["TPL5010 / аналог", "RSTn = 0 при таймауте"], COLORS["danger"])
    box(d, 1380, 880, 400, 150, "И",
        ["GPIO47 = 1", "И RSTn = 1"], COLORS["bus"])
    box(d, 1900, 880, 500, 150, "Катушка реле",
        ["питание только при", "обоих условиях"], COLORS["act"])

    arrow(d, [(590, 955), (1372, 955)], label="разрешение")
    arrow(d, [(1280, 955), (1372, 955)])
    arrow(d, [(1780, 955), (1892, 955)])
    arrow(d, [(1280, 1130), (980, 1130), (980, 1030)],
          color=COLORS["danger"], label="RSTn = 0 → снять питание")

    d.text((70, 1225),
           "При зависании МК или таймауте watchdog катушка обесточивается.",
           font=ft_body, fill=MUTED)

    legend(d, 40, 1260, 2460, 1360, [
        ("силовая цепь", COLORS["act"]),
        ("безопасность", COLORS["danger"]),
        ("логика МК", COLORS["ctrl"]),
        ("шина / условие", COLORS["bus"]),
    ])

    img.save(OUT_DIR / "power_safety.png", "PNG")
    print("power_safety.png")


if __name__ == "__main__":
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    make_signals()
    make_power()
