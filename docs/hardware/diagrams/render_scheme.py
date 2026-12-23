"""Render the full Autopilot connection scheme (connection_scheme.png).

Pins, addresses and defaults come from ../../main/config.h (V2.3.7).
The picture is a practical module-level wiring scheme: GPIO, I2C devices,
power/safety and CAN/HMI. It does not replace module datasheets.

Usage (Pillow is required; DejaVuSans is bundled with matplotlib):

    python3 -m pip install pillow
    python3 docs/hardware/diagrams/render_scheme.py
"""
from __future__ import annotations

from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

OUT_DIR = Path(__file__).resolve().parent
REPO_ROOT = OUT_DIR.parents[2]

FONT_FILES = {
    False: ["DejaVuSans.ttf", "segoeui.ttf", "arial.ttf"],
    True: ["DejaVuSans-Bold.ttf", "segoeuib.ttf", "arialbd.ttf"],
}
FONT_DIRS = [
    "/usr/share/fonts/truetype/dejavu",
    "/usr/share/fonts/dejavu",
    "/usr/local/share/fonts/truetype/dejavu",
    str(Path.home() / ".fonts"),
    r"C:\Windows\Fonts",
]

# --------------------------------------------------------------- palette ---
BG = "#EDF3F7"
PANEL = "#FFFFFF"
PANEL_BORDER = "#D3E0E9"
INK = "#0B1F2A"
MUTED = "#5A7180"
GRID = "#E3ECF2"
NAVY = "#124A6E"
TEAL = "#0F6E63"
TEAL_DARK = "#0A5149"
ORANGE = "#B9631A"
ORANGE_DARK = "#9A5B16"
BLUE = "#1565C0"
PURPLE = "#5B3F9E"
GREEN = "#1F6F43"
DANGER = "#9B2C2C"
V33 = "#C0392B"
V5 = "#D97706"
WHITE = "#FFFFFF"

_FONT_CACHE: dict[tuple[bool, int], ImageFont.FreeTypeFont] = {}


def _font_path(bold: bool) -> str:
    for folder in FONT_DIRS:
        for name in FONT_FILES[bold]:
            candidate = Path(folder) / name
            if candidate.is_file():
                return str(candidate)
    try:  # matplotlib ships DejaVuSans with Cyrillic coverage
        import matplotlib  # type: ignore

        base = Path(matplotlib.get_data_path()) / "fonts" / "ttf"
        for name in FONT_FILES[bold]:
            candidate = base / name
            if candidate.is_file():
                return str(candidate)
    except Exception:
        pass
    repo_font = (
        REPO_ROOT
        / "firmware_hmi_project/managed_components/lvgl__lvgl/scripts"
        / "built_in_font/DejaVuSans.ttf"
    )
    if repo_font.is_file():
        return str(repo_font)
    raise SystemExit("DejaVuSans.ttf not found; install a font with Cyrillic glyphs")


def font(bold: bool, size: int) -> ImageFont.FreeTypeFont:
    key = (bold, size)
    if key not in _FONT_CACHE:
        _FONT_CACHE[key] = ImageFont.truetype(_font_path(bold), size)
    return _FONT_CACHE[key]


def tw(d: ImageDraw.ImageDraw, s: str, fnt: ImageFont.FreeTypeFont) -> float:
    return d.textlength(s, font=fnt)


def fit(d: ImageDraw.ImageDraw, s: str, fnt: ImageFont.FreeTypeFont,
        max_width: float, where: str) -> None:
    if tw(d, s, fnt) > max_width:
        raise ValueError(
            f"{where}: '{s}' is {tw(d, s, fnt):.0f}px, max {max_width:.0f}px"
        )


def text(d: ImageDraw.ImageDraw, xy: tuple[float, float], s: str,
         fnt: ImageFont.FreeTypeFont, fill: str = INK,
         max_width: float | None = None, where: str = "") -> None:
    if max_width is not None:
        fit(d, s, fnt, max_width, where or s)
    d.text(xy, s, font=fnt, fill=fill)


def panel(d: ImageDraw.ImageDraw, x: int, y: int, w: int, h: int,
          title: str, subtitle: str | None = None) -> None:
    d.rounded_rectangle((x, y, x + w, y + h), radius=24, fill=PANEL,
                        outline=PANEL_BORDER, width=2)
    d.rounded_rectangle((x + 18, y + 20, x + 30, y + 60), radius=5,
                        fill=NAVY)
    text(d, (x + 44, y + 18), title, font(True, 27), INK,
         max_width=w - 90, where=f"panel {title}")
    if subtitle:
        text(d, (x + 44, y + 54), subtitle, font(False, 15), MUTED,
             max_width=w - 80, where=f"panel {title} subtitle")
    d.line((x + 26, y + 88, x + w - 26, y + 88), fill=GRID, width=2)


def small_chip(d: ImageDraw.ImageDraw, x: int, y: int, w: int, h: int,
               label: str, fill: str, fg: str = WHITE,
               size: int = 15) -> None:
    d.rounded_rectangle((x, y, x + w, y + h), radius=8, fill=fill)
    f = font(True, size)
    text(d, (x + (w - tw(d, label, f)) / 2, y + (h - size) / 2 - 2),
         label, f, fg, max_width=w - 10, where=f"chip {label}")


def card(d: ImageDraw.ImageDraw, x: int, y: int, w: int, h: int,
         title: str, badge: str | None = None, supply: str | None = None,
         tone: str = TEAL, body: list[str] | None = None) -> None:
    body = body or []
    d.rounded_rectangle((x + 3, y + 4, x + w + 3, y + h + 4), radius=13,
                        fill="#DCE7EE")
    d.rounded_rectangle((x, y, x + w, y + h), radius=13, fill=WHITE,
                        outline=INK, width=2)
    hh = 44
    d.rounded_rectangle((x, y, x + w, y + hh), radius=13, fill=tone)
    d.rectangle((x, y + hh - 14, x + w, y + hh), fill=tone)
    cx = x + 14
    if badge:
        bw = max(60, int(tw(d, badge, font(True, 15)) + 18))
        small_chip(d, cx, y + 9, bw, 26, badge, TEAL_DARK if tone == TEAL else tone,
                   size=15)
        cx += bw + 10
    if supply:
        sw = max(58, int(tw(d, supply, font(True, 14)) + 16))
        small_chip(d, x + w - sw - 12, y + 9, sw, 26, supply,
                   V5 if supply.startswith("5") else V33, size=14)
    text(d, (cx, y + 9), title, font(True, 19), WHITE,
         max_width=x + w - (60 if supply else 14) - cx,
         where=f"card {title}")
    for i, line in enumerate(body):
        text(d, (x + 16, y + 54 + i * 26), line, font(False, 15), INK,
             max_width=w - 32, where=f"card {title} body {i}")
    d.rounded_rectangle((x, y, x + w, y + h), radius=13,
                        outline=INK, width=2)


def arrow(d: ImageDraw.ImageDraw, points: list[tuple[int, int]], color: str,
          width: int = 4) -> None:
    d.line(points, fill=color, width=width, joint="curve")
    (x0, y0), (x1, y1) = points[-2], points[-1]
    import math

    ang = math.atan2(y1 - y0, x1 - x0)
    size = 11
    p1 = (x1 - size * math.cos(ang - 0.5), y1 - size * math.sin(ang - 0.5))
    p2 = (x1 - size * math.cos(ang + 0.5), y1 - size * math.sin(ang + 0.5))
    d.polygon([(x1, y1), p1, p2], fill=color)


# ------------------------------------------------------------- main render ---
def render() -> Path:
    W, H = 3000, 2100
    img = Image.new("RGB", (W, H), BG)
    d = ImageDraw.Draw(img)

    # ---- header
    text(d, (60, 30), "Autopilot — схема подключения", font(True, 42), INK)
    text(d, (62, 88),
         "Контроллер ESP32-S3 DevKitC-1 N16R8 · headless · внешняя HMI-панель по CAN · "
         "источник: main/config.h, VERSION.json",
         font(False, 19), MUTED)
    d.rounded_rectangle((2704, 38, 2940, 100), radius=14, fill=NAVY)
    text(d, (2740, 49), "V2.3.7", font(True, 27), WHITE)
    d.line((60, 136, 2940, 136), fill="#C9D9E4", width=2)

    # =================================================== 1. controller GPIO
    px, py, pw, ph = 60, 160, 860, 1820
    panel(d, px, py, pw, ph, "1. Контроллер: GPIO и подключения",
          "ESP32-S3 DevKitC-1 · логика 3.3 В")

    kind_color = {
        "in": TEAL, "out": ORANGE, "bidir": BLUE,
        "can": PURPLE, "stop": DANGER, "opt": MUTED,
    }
    rows = [
        ("in", "GPIO1", "Датчик пролива (резерв)",
         "PIN_SPILL_SENSOR; основной путь — ADS1115 #1, A2"),
        ("bidir", "GPIO4", "DS18B20 ×2 (куб + колонна)",
         "1-Wire DQ; 4.7 кОм к 3.3 В; VDD 3.3 В"),
        ("in", "GPIO5", "HX711 · DOUT",
         "тензодатчик; VCC 5 В (E+ ≈ 4.3 В), GND общий"),
        ("out", "GPIO6", "HX711 · SCK",
         "тензодатчик; линию экранировать"),
        ("stop", "GPIO7", "E-STOP: NC-кнопка → GND",
         "pull-up; 100 нФ; 1 = авария или обрыв провода"),
        ("bidir", "GPIO8", "I2C · SDA",
         "к шине I2C (блок 2); 400 кГц; подтяжка к 3.3 В"),
        ("bidir", "GPIO9", "I2C · SCL",
         "к шине I2C (блок 2); 400 кГц; подтяжка к 3.3 В"),
        ("opt", "GPIO10–13", "SPI-SD контроллера (опция)",
         "CS 10 · MOSI 11 · CLK 12 · MISO 13; по умолчанию выкл."),
        ("out", "GPIO14", "SSR нагрева · PWM 1 кГц",
         "REG_SSR_GPIO; через драйвер/оптрон; альтернатива — MCP4725"),
        ("out", "GPIO15", "A4988 · STEP",
         "NEMA17: дозатор отбора / подача в NBK"),
        ("out", "GPIO16", "A4988 · ENABLE (active low)",
         "логика 3.3 В; VM 12–24 В — отдельно"),
        ("can", "GPIO17", "CAN TX (TWAI)",
         "внешний TJA1051/SN65HVD230 · TXD; 500 кбит/с"),
        ("can", "GPIO18", "CAN RX (TWAI)",
         "внешний TJA1051/SN65HVD230 · RXD; 500 кбит/с"),
        ("out", "GPIO38", "LSA-TH3P40Y · PWM 2 кГц",
         "через PWM→0–5/0–10 В; питание преобразователя отдельное"),
        ("out", "GPIO39", "A4988 · DIR",
         "TAKEOFF / NBK_FEED; менять только на простое"),
        ("in", "GPIO40", "Поплавок уровня → GND",
         "active-low; гистерезис 2 %"),
        ("out", "GPIO41", "Соленоид · PWM 25 Гц",
         "MOSFET-модуль; диод/снаббер; питание отдельно"),
        ("out", "GPIO42", "Зуммер 5 В",
         "через NPN-транзистор; 5 В на GPIO не подавать"),
        ("out", "GPIO47", "Fail-safe реле (NO-контакт)",
         "heartbeat; обесточено = разомкнуто, нагрев запрещён"),
        ("out", "GPIO48", "Внешний WDT · DONE",
         "импульс подтверждения; эталон — INDEPENDENT_WATCHDOG.md"),
    ]
    row_y0, row_h = 264, 76
    for i, (kind, pin, dev, note) in enumerate(rows):
        y = row_y0 + i * row_h
        if i % 2 == 1:
            d.rounded_rectangle((px + 20, y - 2, px + pw - 20, y + row_h - 6),
                                radius=8, fill="#F7FAFC")
        color = kind_color[kind]
        # pin chip
        d.rounded_rectangle((px + 34, y + 5, px + 146, y + 57), radius=10,
                            fill="#102A3A")
        f = font(True, 17)
        text(d, (px + 90 - tw(d, pin, f) / 2, y + 16), pin, f, WHITE,
             max_width=112, where=f"pin {pin}")
        # stub + dot
        d.line((px + 146, y + 31, px + 166, y + 31), fill=color, width=4)
        d.ellipse((px + 162, y + 25, px + 174, y + 37), fill=color,
                  outline=WHITE, width=2)
        text(d, (px + 186, y + 5), dev, font(True, 18), INK,
             max_width=pw - 220, where=f"row {pin} dev")
        text(d, (px + 186, y + 30), note, font(False, 14), MUTED,
             max_width=pw - 220, where=f"row {pin} note")

    # footer notes inside controller panel
    ny = row_y0 + len(rows) * row_h + 14
    d.line((px + 26, ny, px + pw - 26, ny), fill=GRID, width=2)
    legend_y = ny + 16
    lx = px + 36
    for key, label in [("in", "вход"), ("out", "выход"), ("bidir", "двунаправленный"),
                       ("can", "CAN"), ("stop", "аварийный вход")]:
        d.ellipse((lx, legend_y + 4, lx + 15, legend_y + 19), fill=kind_color[key])
        text(d, (lx + 22, legend_y), label, font(False, 15), INK)
        lx += 28 + int(tw(d, label, font(False, 15))) + 24
    notes = [
        "Источник истины: main/config.h. Не занимать: GPIO0/3/45/46 — strapping;",
        "GPIO19/20 — USB; GPIO26–37 — flash/PSRAM; GPIO43/44 — UART0. GPIO22–25 отсутствуют.",
        "GPIO10–13 свободны при выключенном SD контроллера (по умолчанию). GPIO21 свободен.",
        "Питание логики 3.3 В; 5 В на GPIO не подавать. Перед сборкой сверить с datasheet модуля.",
    ]
    for i, line in enumerate(notes):
        text(d, (px + 36, legend_y + 42 + i * 24), line, font(False, 14),
             DANGER if i == 3 else MUTED, max_width=pw - 72,
             where=f"controller note {i}")

    # =================================================== 2. I2C bus
    ix, iy, iw, ih = 950, 160, 1990, 948
    panel(d, ix, iy, iw, ih, "2. Шина I2C — 12 устройств",
          "SDA = GPIO8 · SCL = GPIO9 · 400 кГц · подтяжки 4.7 кОм к 3.3 В одним комплектом")

    bus_y = iy + 102
    d.rounded_rectangle((ix + 28, bus_y, ix + iw - 28, bus_y + 44), radius=10,
                        fill="#EAF2F8", outline="#CFE0EC", width=2)
    bus_text = ("Общая шина: SDA/SCL параллельно всем модулям, GND общий. "
                "VCC 3.3 В, кроме Grove SSR (5 В). SDA/SCL не подтягивать к 5 В.")
    text(d, (ix + 46, bus_y + 11), bus_text, font(False, 16), INK,
         max_width=iw - 92, where="i2c bus note")

    modules = [
        ("Grove 4-ch SSR", "0x11", "5 В",
         ["Реле: 0 охлаждение · 1 вода",
          "2 мешалка · 3 резерв",
          "Питание 5 В; I2C-сторона — через level shifter",
          "GND общий с ESP32"]),
        ("I2C-stepper (опция)", "0x20", "3.3 В",
         ["Оси: 0 дозатор · 1 мешалка",
          "VM 12–24 В отдельно, GND общий",
          "Протокол: docs/hardware/I2C_STEPPER.md",
          "Адрес задаётся в NVS (по умолчанию 0x20)"]),
        ("MCP23017", "0x21", "3.3 В",
         ["GPA0–7 → 8 SSR: головы/тело/хвосты,",
          "мешалка, охлаждение, флегма, 3ф ТЭН, резерв",
          "GPB0–1 ← XKC-Y25-V (делитель 10к/22к + RC)",
          "GPB2 ← геркон флегмы (сухой контакт на GND)"]),
        ("PCA9685", "0x40", "3.3 В",
         ["0 HEADS · 1 BODY · 2 TAILS · 3 REFLUX",
          "Серво/драйвер клапанов; V+ отдельно",
          "GND общий с контроллером",
          "Частота ШИМ задаётся прошивкой"]),
        ("ADS1115 #1", "0x48", "3.3 В",
         ["A0 давление 4–20 мА · A1 вакуум",
          "A2 пролив · A3 пары (MQ-3)",
          "ADDR → GND; питание 3.3 В",
          "Входы аналоговые, не выше 3.3 В"]),
        ("ADS1115 #2", "0x49", "3.3 В",
         ["A0 ← PT-506 4–20 мА: шунт 165 Ом 0.1 %",
          "A1–A3 ← ZMPT101B фазы L1/L2/L3",
          "ADDR → VDD (0x49); входы ≤ 3.3 В",
          "Обрыв PT-506: ток < ~2 мА"]),
        ("ADS1115 #3", "0x4A", "3.3 В",
         ["NTC 0–3: 3.3 В — R 10к — AINx — NTC — GND",
          "NTC 10к, B25/85 = 3950; PGA ±4.096 В",
          "Питание 3.3 В; входы ≤ 3.3 В",
          "Калибровка: /api/ntc/calib"]),
        ("ADS1115 #4", "0x4B", "3.3 В",
         ["NTC 4–7: тот же делитель 10к / 10к",
          "Всего 8 каналов NTC",
          "Питание 3.3 В; входы ≤ 3.3 В",
          "Роли: куб, колонна, рубашка, бак, TSA"]),
        ("MCP4725", "0x60", "3.3 В",
         ["AOUT 0–3.3 В → вход SSR нагрева",
          "Аналоговый режим (reg_type=0)",
          "Альтернатива: PWM GPIO14 (1 кГц)",
          "Не подавать выход на GPIO ESP32"]),
        ("DS3231 RTC", "0x68", "3.3 В",
         ["Часы реального времени + CR2032",
          "Метки времени журнала и OTA",
          "SDA/SCL 3.3 В; подтяжки на модуле",
          "Проверить отсутствие дубля подтяжек"]),
        ("XGZP6897D", "0x6D", "3.3 В",
         ["Давление куба / обнаружение захлёба",
          "Порог 30 кПа — калибруется",
          "Опрос 200 мс; при сбоях шина 100 кГц",
          "Диапазон уточнить по варианту датчика"]),
        ("BMP280", "0x77", "3.3 В",
         ["Барометр: поправка точки кипения",
          "Давление и температура",
          "Адрес 0x76 при SDO=0 → поправить config.h",
          "Питание 3.3 В"]),
    ]

    cols, gap_x, gap_y = 3, 18, 12
    card_w = (iw - 56 - gap_x * (cols - 1)) // cols - 1
    card_h = 174
    x0, y0 = ix + 28, bus_y + 60
    for idx, (title, badge, supply, body) in enumerate(modules):
        col, row = idx % cols, idx // cols
        cx = x0 + col * (card_w + gap_x)
        cy = y0 + row * (card_h + gap_y)
        card(d, cx, cy, card_w, card_h, title, badge, supply, TEAL, body)

    # =================================================== 3. power & safety
    wx, wy, ww, wh = 950, 1128, 1020, 852
    panel(d, wx, wy, ww, wh, "3. Питание и безопасность",
          "220 В — только через защиту и механический E-STOP")

    # top power chain
    by = wy + 106
    blocks = [
        (wx + 28, 158, "220 В AC", ["L / N / PE", "50 Гц"], ORANGE_DARK),
        (wx + 252, 200, "Ввод и фильтр", ["УЗО 30 мА · F1 5 А", "RV1 275 В · EMI-фильтр"], ORANGE_DARK),
        (wx + 508, 188, "E-STOP", ["механический", "разрыв фазы"], DANGER),
        (wx + 748, 232, "Нагрузка", ["ТЭН через SSR-40DA", "или LSA-TH3P40Y"], ORANGE_DARK),
    ]
    for bx, bw, title, lines, color in blocks:
        d.rounded_rectangle((bx, by, bx + bw, by + 92), radius=12, fill=color)
        text(d, (bx + 14, by + 10), title, font(True, 18), WHITE,
             max_width=bw - 28, where=f"power {title}")
        for j, line in enumerate(lines):
            text(d, (bx + 14, by + 40 + j * 22), line, font(False, 14),
                 "#F4F7FA", max_width=bw - 28, where=f"power {title} {j}")
    for (bx, bw, *_), (nx, *_rest) in zip(blocks, blocks[1:]):
        arrow(d, [(bx + bw + 4, by + 46), (nx - 6, by + 46)], MUTED, width=4)

    # PSU branch: E-STOP -> 5V PSU -> 3.3V LDO
    psu_y = by + 128
    d.line((wx + 602, by + 92, wx + 602, psu_y - 14), fill=MUTED, width=4)
    d.line((wx + 602, psu_y - 14, wx + 248, psu_y - 14), fill=MUTED, width=4)
    d.line((wx + 248, psu_y - 14, wx + 248, psu_y - 2), fill=MUTED, width=4)
    d.polygon([(wx + 248, psu_y - 2), (wx + 241, psu_y - 15), (wx + 255, psu_y - 15)], fill=MUTED)

    d.rounded_rectangle((wx + 40, psu_y, wx + 410, psu_y + 82), radius=12,
                        fill="#FFF4E6", outline=ORANGE, width=3)
    text(d, (wx + 58, psu_y + 12), "БП 5 В ≥ 3 А", font(True, 20), ORANGE_DARK,
         max_width=334, where="psu")
    text(d, (wx + 58, psu_y + 45), "отдельная линия после E-STOP", font(False, 15), INK,
         max_width=334, where="psu note")
    arrow(d, [(wx + 416, psu_y + 41), (wx + 496, psu_y + 41)], ORANGE_DARK, width=4)
    d.rounded_rectangle((wx + 502, psu_y, wx + 960, psu_y + 82), radius=12,
                        fill="#EAF2FA", outline=NAVY, width=3)
    text(d, (wx + 520, psu_y + 12), "AMS1117 / DC-DC → 3.3 В", font(True, 20), NAVY,
         max_width=422, where="ldo")
    text(d, (wx + 520, psu_y + 45), "LDO от 5 В; ток с запасом ≥ 1 А", font(False, 15), INK,
         max_width=422, where="ldo note")

    # 5V and 3.3V consumers
    cy = psu_y + 106
    for title, lines, color, fill, border in [
        ("Потребители 5 В",
         ["Grove SSR (I2C) · HX711 · катушки реле · клапаны · соленоид · зуммер",
          "силовая и сигнальная земля — в одной точке"],
         ORANGE_DARK, "#FFF8F0", "#F0D7BA"),
        ("Потребители 3.3 В",
         ["ESP32-S3 · I2C-модули (кроме Grove SSR) · DS18B20 · делители XKC · MCP23017",
          "XKC-Y25-V и зуммер — только через делитель/транзистор"],
         NAVY, "#F2F8FC", "#CDE0EE"),
    ]:
        d.rounded_rectangle((wx + 40, cy, wx + 960, cy + 74), radius=12,
                            fill=fill, outline=border, width=2)
        d.rectangle((wx + 40, cy + 10, wx + 47, cy + 64), fill=color)
        text(d, (wx + 62, cy + 8), title, font(True, 18), color,
             max_width=880, where=title)
        for j, line in enumerate(lines):
            text(d, (wx + 62, cy + 34 + j * 20), line, font(False, 14), INK,
                 max_width=880, where=f"{title} {j}")
        cy += 86

    # safety / notes
    sy = cy + 2
    d.line((wx + 26, sy, wx + ww - 26, sy), fill=GRID, width=2)
    text(d, (wx + 40, sy + 12), "Безопасность и сборка", font(True, 19), DANGER)
    safety_lines = [
        "• E-STOP: NC-кнопка → GPIO7 (pull-up, 100 нФ). Это только сигнал; механический разрыв фазы обязателен.",
        "• Fail-safe реле: GPIO47 + внешний WDT (DONE GPIO48) → катушка NO-реле в цепи нагрева; обесточено = разомкнуто.",
        "• GND — одна точка соединения; силовая и сигнальная земля разделены. Все I2C-модули, кроме Grove SSR, — 3.3 В.",
        "• Первый запуск — без силовой части: подать 5 В, проверить i2c scan, затем подключать модули по одному.",
        "• SSR-40DA — только на радиаторе с термопастой; для AC SSR использовать zero-cross или согласованный драйвер.",
        "• XKC-Y25-V (выход 5 В): делитель 10к/22к + RC 100 нФ. Зуммер 5 В: через NPN. 5 В на GPIO не подавать.",
        "• Внешний watchdog — эталон из INDEPENDENT_WATCHDOG.md; перед включением нужна стендовая проверка.",
    ]
    for i, line in enumerate(safety_lines):
        text(d, (wx + 40, sy + 44 + i * 27), line, font(False, 14),
             INK if i < 6 else MUTED, max_width=ww - 80,
             where=f"safety note {i}")

    # =================================================== 4. HMI / CAN
    hx, hy, hw, hh = 1995, 1128, 945, 852
    panel(d, hx, hy, hw, hh, "4. HMI-панель: CAN и TF-карта",
          "Waveshare ESP32-S3-Touch-LCD-7 · 500 кбит/с")

    top_y = hy + 108
    bw1, bw2, bw3 = 218, 238, 300
    gx1, gx2 = 42, 42
    bx1 = hx + 26
    bx2 = bx1 + bw1 + gx1
    bx3 = bx2 + bw2 + gx2
    # controller
    d.rounded_rectangle((bx1, top_y, bx1 + bw1, top_y + 116), radius=12,
                        fill=NAVY)
    text(d, (bx1 + 12, top_y + 10), "Контроллер", font(True, 18), WHITE,
         max_width=bw1 - 24, where="hmi ctrl")
    for j, line in enumerate(["ESP32-S3", "TWAI TX = GPIO17", "TWAI RX = GPIO18",
                              "GND общий с CAN"]):
        text(d, (bx1 + 12, top_y + 40 + j * 19), line, font(False, 13),
             "#EAF2FA", max_width=bw1 - 24, where=f"hmi ctrl {j}")
    # transceiver
    d.rounded_rectangle((bx2, top_y, bx2 + bw2, top_y + 116), radius=12,
                        fill=BLUE)
    text(d, (bx2 + 12, top_y + 10), "CAN-трансивер", font(True, 18), WHITE,
         max_width=bw2 - 24, where="hmi can")
    for j, line in enumerate(["TJA1051 / SN65HVD230", "внешний модуль",
                              "CANH / CANL, витая пара", "120 Ом с двух концов"]):
        text(d, (bx2 + 12, top_y + 40 + j * 19), line, font(False, 13),
             "#EAF2FA", max_width=bw2 - 24, where=f"hmi can {j}")
    # HMI panel
    d.rounded_rectangle((bx3, top_y, bx3 + bw3, top_y + 116), radius=12,
                        fill=GREEN)
    text(d, (bx3 + 12, top_y + 10), "HMI-панель", font(True, 18), WHITE,
         max_width=bw3 - 24, where="hmi panel")
    for j, line in enumerate(["Waveshare ESP32-S3-Touch-LCD-7",
                              "LVGL 800×480 · TJA1051 onboard",
                              "GPIO19 = TXD · GPIO20 = RXD",
                              "Wi-Fi: HMI data service"]):
        text(d, (bx3 + 12, top_y + 40 + j * 19), line, font(False, 13),
             "#EAF2FA", max_width=bw3 - 24, where=f"hmi panel {j}")
    # arrows + labels
    arrow(d, [(bx1 + bw1 + 4, top_y + 58), (bx2 - 6, top_y + 58)], MUTED, width=4)
    arrow(d, [(bx2 + bw2 + 4, top_y + 58), (bx3 - 6, top_y + 58)], MUTED, width=4)
    d.text((bx1 + bw1 + 2, top_y - 26), "TWAI", font=font(False, 12), fill=MUTED)
    d.text((bx2 + bw2 + 1, top_y - 26), "CANH/CANL", font=font(False, 12), fill=MUTED)

    # TF card block
    tf_y = top_y + 148
    d.rounded_rectangle((hx + 26, tf_y, hx + hw - 26, tf_y + 96), radius=12,
                        fill="#EAF6EF", outline="#BCDCC9", width=2)
    d.line((bx3 + bw3 // 2, top_y + 116, bx3 + bw3 // 2, tf_y), fill=GREEN, width=3)
    text(d, (hx + 44, tf_y + 10), "TF-карта на стороне HMI (не контроллера)",
         font(True, 18), GREEN, max_width=hw - 88, where="tf title")
    text(d, (hx + 44, tf_y + 38),
         "SPI: MOSI = GPIO11 · SCK = GPIO12 · MISO = GPIO13 · CS = CH422G EXIO4 (active low)",
         font(False, 14), INK, max_width=hw - 88, where="tf line1")
    text(d, (hx + 44, tf_y + 62),
         "help / lessons / tests / recipes / logs; на контроллере GPIO11–13 свободны при выключенном SD",
         font(False, 14), INK, max_width=hw - 88, where="tf line2")

    # Wi-Fi block
    wf_y = tf_y + 112
    d.rounded_rectangle((hx + 26, wf_y, hx + hw - 26, wf_y + 96), radius=12,
                        fill="#F2F6FA", outline="#D3E0E9", width=2)
    text(d, (hx + 44, wf_y + 10), "Wi-Fi: интерфейсы и настройка",
         font(True, 18), NAVY, max_width=hw - 88, where="wifi title")
    text(d, (hx + 44, wf_y + 38),
         "PWA (телефон/ПК), Android, Windows-конфигуратор; HMI data service по HTTP",
         font(False, 14), INK, max_width=hw - 88, where="wifi line1")
    text(d, (hx + 44, wf_y + 62),
         "HTTP :80 по умолчанию; HTTPS :443 — для установки PWA. AP настройки HMI: Autopilot-HMI-Setup (10 мин)",
         font(False, 14), INK, max_width=hw - 88, where="wifi line2")

    # HMI notes
    ny = wf_y + 116
    d.line((hx + 26, ny, hx + hw - 26, ny), fill=GRID, width=2)
    text(d, (hx + 40, ny + 12), "При подключении проверить", font(True, 18), INK,
         max_width=hw - 80, where="hmi notes title")
    hmi_notes = [
        "• CAN: витая пара CANH/CANL, 120 Ом на каждом конце шины, GND общий.",
        "• На панели GPIO15/16 — UART: не занимать (на контроллере 15/16 — STEP/EN A4988).",
        "• GPIO19/20 контроллера — USB; на HMI-панели они заняты CAN (TWAI).",
        "• TF-карта: CS только через CH422G EXIO4; не назначать CS на GPIO контроллера.",
        "• Если SD контроллера включён (CONFIG_CONTROLLER_SD_ENABLE=y), GPIO10–13 заняты.",
        "• Подробнее: docs/hardware/CONNECTIONS_ALL.md и docs/hardware/pinout.md.",
    ]
    for i, line in enumerate(hmi_notes):
        text(d, (hx + 40, ny + 46 + i * 28), line, font(False, 14), INK,
             max_width=hw - 80, where=f"hmi note {i}")

    # ---- footer legend / disclaimer
    fy = 1998
    d.line((60, fy - 10, 2940, fy - 10), fill="#C9D9E4", width=2)
    legend_items = [
        ("вход", TEAL), ("выход", ORANGE), ("двунаправленный", BLUE),
        ("CAN", PURPLE), ("аварийный вход", DANGER),
    ]
    lx = 60
    for label, color in legend_items:
        d.rounded_rectangle((lx, fy + 14, lx + 18, fy + 32), radius=4, fill=color)
        text(d, (lx + 26, fy + 12), label, font(False, 15), INK)
        lx += 26 + int(tw(d, label, font(False, 15))) + 24
    text(d, (1040, fy + 12),
         "Логическая схема соединений по main/config.h; не заменяет datasheet модулей и электрическую схему питания.",
         font(False, 15), MUTED)
    text(d, (2220, fy + 12),
         "Autopilot V2.3.7 · 22.12.2026",
         font(False, 15), MUTED)

    out = OUT_DIR / "connection_scheme.png"
    img.save(out, "PNG", optimize=True)
    return out


if __name__ == "__main__":
    path = render()
    print(f"wrote {path} ({path.stat().st_size // 1024} KiB)")
