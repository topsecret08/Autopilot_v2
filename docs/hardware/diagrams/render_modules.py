"""Render the "ready-made modules" (Arduino-style) wiring diagrams.

Outputs, next to this script:

    modules_i2c.png  - ESP32-S3 DevKitC-1 + I2C bus rails + 9 I2C modules
    modules_io.png   - discrete IO / 1-Wire / stepper / CAN rows + power chain

Pins come from ../../main/config.h (V1.0.1). Requires Pillow:

    python3 -m pip install pillow
    python3 docs/hardware/diagrams/render_modules.py

Fonts: DejaVuSans (Cyrillic) from the usual Linux paths, Windows Fonts,
or the matplotlib bundled copy. Reference PNGs from ../MODULES_WIRING.md.
"""
from __future__ import annotations

from math import atan2, cos, sin
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

OUT_DIR = Path(__file__).resolve().parent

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
    except Exception:  # pragma: no cover - optional dependency
        pass
    raise SystemExit("DejaVuSans.ttf not found; install a font with Cyrillic glyphs")


_FC: dict[tuple[bool, int], ImageFont.FreeTypeFont] = {}


def font(bold: bool, size: int) -> ImageFont.FreeTypeFont:
    key = (bold, size)
    if key not in _FC:
        _FC[key] = ImageFont.truetype(_font_path(bold), size)
    return _FC[key]


# ---------------------------------------------------------------- palette ---
INK = "#0B1F2A"
MUTED = "#5A7180"
GRID = "#D5E1EA"
BOARD_BODY = "#F2F7FB"
HEAD = "#124A6E"
HEAD_MODULE = "#0F6E63"
HEAD_ACT = "#9A5B16"
WHITE = "#FFFFFF"

NET = {
    "5v": {"color": "#E67E22", "label": "5 В"},
    "3v3": {"color": "#C0392B", "label": "3.3 В"},
    "gnd": {"color": "#2C3E50", "label": "GND"},
    "sda": {"color": "#1565C0", "label": "SDA"},
    "scl": {"color": "#2E7D32", "label": "SCL"},
    "out": {"color": "#B9631A", "label": "выход"},
    "in": {"color": "#0F6E63", "label": "вход"},
    "can": {"color": "#5B3F9E", "label": "CAN"},
}


def tw(d: ImageDraw.ImageDraw, text: str, fnt: ImageFont.FreeTypeFont) -> float:
    return d.textlength(text, font=fnt)


def fits(d: ImageDraw.ImageDraw, text: str, fnt: ImageFont.FreeTypeFont,
         width: float, where: str) -> None:
    if tw(d, text, fnt) > width:
        raise ValueError(f"{where}: '{text}' ({tw(d, text, fnt):.0f}px) > {width:.0f}px")


def board(d, x, y, w, h, title, lines, head=HEAD, body=BOARD_BODY,
          title_size=21, body_size=15, body_x=12) -> None:
    """Module/board block: coloured header + light body with note lines.

    body_x leaves room for pin labels drawn on the left edge of the body.
    """
    d.rounded_rectangle((x, y, x + w, y + h), radius=12, fill=body,
                        outline=INK, width=2)
    d.rounded_rectangle((x, y, x + w, y + 36), radius=12, fill=head,
                        outline=INK, width=2)
    d.rectangle((x, y + 20, x + w, y + 36), fill=head)
    ft = font(True, title_size)
    fits(d, title, ft, w - 24, f"board '{title}'")
    d.text((x + 12, y + 6), title, font=ft, fill=WHITE)
    fb = font(False, body_size)
    for i, line in enumerate(lines):
        fits(d, line, fb, w - body_x - 12, f"board '{title}' line {i}")
        d.text((x + body_x, y + 44 + i * (body_size + 6)), line, font=fb, fill=INK)


def socket(d, x, y, color) -> None:
    d.ellipse((x - 6, y - 6, x + 6, y + 6), fill=WHITE, outline=color, width=3)


def junction(d, x, y, color) -> None:
    r = 6
    d.ellipse((x - r, y - r, x + r, y + r), fill=color, outline=WHITE, width=2)


def wire(d, points, color, width=4, head=False) -> None:
    d.line(points, fill=color, width=width, joint="curve")
    if head:
        (x0, y0), (x1, y1) = points[-2], points[-1]
        ang = atan2(y1 - y0, x1 - x0)
        size = 12
        p1 = (x1, y1)
        p2 = (x1 - size * cos(ang - 0.42), y1 - size * sin(ang - 0.42))
        p3 = (x1 - size * cos(ang + 0.42), y1 - size * sin(ang + 0.42))
        d.polygon([p1, p2, p3], fill=color)


def cross_gap(d, x: float, y: float, half: float = 4) -> None:
    """White gap so a horizontal wire visibly hops over a vertical rail."""
    d.rectangle((x - half, y - 4, x + half, y + 4), fill=WHITE)


def header(d, w, title, subtitle) -> None:
    d.text((60, 36), title, font=font(True, 34), fill=INK)
    d.text((60, 84), subtitle, font=font(False, 18), fill=MUTED)
    d.line((60, 118, w - 60, 118), fill=GRID, width=2)


def legend(d, x, y, items) -> None:
    cx = x
    for net, text in items:
        color = NET[net]["color"] if net in NET else net
        d.line((cx, y, cx + 34, y), fill=color, width=5)
        d.text((cx + 42, y - 11), text, font=font(False, 16), fill=INK)
        cx += 42 + tw(d, text, font(False, 16)) + 26


# --------------------------------------------------------------- diagram 1 ---
def render_i2c() -> Path:
    W, H = 1720, 2040
    img = Image.new("RGB", (W, H), WHITE)
    d = ImageDraw.Draw(img)

    header(d, W,
           "Automatika — подключение готовых модулей (Arduino-стиль)",
           "Часть 1: I2C-шина. ESP32-S3 DevKitC-1 N16R8, пины по main/config.h V1.0.1")
    legend(d, 60, 148, [
        ("5v", "5 В"), ("3v3", "3.3 В"), ("gnd", "GND"),
        ("sda", "SDA"), ("scl", "SCL"),
    ])
    d.text((1240, 137), "точка = соединение, без точки = без контакта",
           font=font(False, 16), fill=MUTED)

    # ---- controller board
    bx, by, bw, bh = 60, 200, 420, 1660
    d.rounded_rectangle((bx, by, bx + bw, by + bh), radius=14, fill=BOARD_BODY,
                        outline=INK, width=3)
    d.rounded_rectangle((bx, by, bx + bw, by + 44), radius=14, fill=HEAD,
                        outline=INK, width=3)
    d.rectangle((bx, by + 24, bx + bw, by + 44), fill=HEAD)
    d.text((bx + 14, by + 8), "ESP32-S3 DevKitC-1 (N16R8)", font=font(True, 21), fill=WHITE)

    notes = [
        "3.3 В логика, 5 В — вывод 5V (VBUS/БП).",
        "I2C: SDA = GPIO8, SCL = GPIO9, 400 кГц.",
        "Подтяжки 4.7 кОм к 3.3 В — один комплект",
        "на всю шину, не на каждом модуле.",
        "Питание от БП 5 В 3 А; USB — только",
        "для прошивки, не для силовых узлов.",
        "GPIO 26–37 заняты flash/PSRAM, 22–25 нет.",
    ]
    for i, line in enumerate(notes):
        fits(d, line, font(False, 16), bw - 28, "esp32 note")
        d.text((bx + 14, by + 62 + i * 26), line, font=font(False, 16), fill=INK)

    # ---- bus rails
    rails = {"5v": 560, "3v3": 606, "gnd": 652, "sda": 700, "scl": 746}
    rail_top, rail_bottom = 340, 1930
    for net, x in rails.items():
        color = NET[net]["color"]
        d.line((x, rail_top, x, rail_bottom), fill=color, width=6)
        label = NET[net]["label"]
        d.text((x - tw(d, label, font(True, 15)) / 2, rail_top - 26), label,
               font=font(True, 15), fill=color)

    # ---- controller pins -> rails
    esp_pins = [
        ("5v", 380, "5V"), ("3v3", 430, "3V3"), ("gnd", 480, "GND"),
        ("sda", 600, "GPIO8 → SDA"), ("scl", 660, "GPIO9 → SCL"),
    ]
    for net, y, text in esp_pins:
        color = NET[net]["color"]
        socket(d, bx + bw, y, color)
        d.text((bx + bw - tw(d, text, font(True, 15)) - 16, y - 22), text,
               font=font(True, 15), fill=color)
        d.line((bx + bw, y, rails[net], y), fill=color, width=4)
        junction(d, rails[net], y, color)

    # ---- I2C modules
    modules = [
        ("ADS1115 #1  ·  0x48", "3v3",
         ["A0 давление · A1 вакуум · A2 пролив · A3 пары (MQ-3)",
          "питание 3.3 В; ADDR → GND"]),
        ("ADS1115 #2  ·  0x49", "3v3",
         ["A0 ← PT-506 4–20 мА через шунт 165 Ом 0.1 % (0.66–3.3 В)",
          "A1–A3 ← ZMPT101B фазы L1/L2/L3"]),
        ("MCP23017  ·  0x21", "3v3",
         ["GPA0–GPA7 → входы 8-канального SSR-модуля (3.3 В логика)",
          "GPB0–GPB2 ← XKC-Y25-V (через делитель 10k/22k) и геркон"]),
        ("PCA9685  ·  0x40", "3v3",
         ["0 HEADS · 1 BODY · 2 TAILS · 3 дефлегматор (серво/MOSFET)",
          "V+ клапанов — отдельное питание 5/12 В, GND общий"]),
        ("MCP4725  ·  0x60", "3v3",
         ["AOUT 0–3.3 В → вход управления SSR нагрева (или PWM GPIO14)",
          "VCC 3.3 В; I2C 400 кГц"]),
        ("Grove 4-ch SSR  ·  0x11", "5v",
         ["реле 0 охлаждение · 1 вода · 2 мешалка · 3 резерв",
          "модуль питается 5 В, I2C-сторона — через его level shifter"]),
        ("DS3231 RTC  ·  0x68", "3v3",
         ["резервная батарея CR2032; метки времени в журнале и OTA",
          "SDA/SCL 3.3 В, подтяжки уже на модуле"]),
        ("BMP280  ·  0x77", "3v3",
         ["давление/температура для поправки точки кипения",
          "адрес 0x76 при низком уровне SDO — поправить I2C_ADDR_BMP280"]),
        ("XGZP6897D  ·  0x6D", "3v3",
         ["давление куба / обнаружение захлёба (порог 30 кПа, калибруется)",
          "опрос 200 мс; при нестабильности снизить шину до 100 кГц"]),
    ]

    mx, mw, mh, gap = 880, 780, 168, 14
    y = 330
    pin_offsets = [58, 90, 122, 154]
    pin_names = ["VCC", "GND", "SDA", "SCL"]
    for title, vcc, lines in modules:
        board(d, mx, y, mw, mh, title, lines, head=HEAD_MODULE, body=BOARD_BODY,
              body_x=78)
        nets = [vcc, "gnd", "sda", "scl"]
        for name, net, dy in zip(pin_names, nets, pin_offsets):
            color = NET[net]["color"]
            py = y + dy
            socket(d, mx, py, color)
            d.text((mx + 14, py - 11), name, font=font(True, 15), fill=color)
            for rail_net, rx in rails.items():
                if rail_net != net and rx < mx:
                    cross_gap(d, rx, py)
            d.line((mx, py, rails[net], py), fill=color, width=4)
            junction(d, rails[net], py, color)
        y += mh + gap

    d.text((60, H - 66),
           "Все I2C-модули — 3.3 В логика (кроме Grove SSR: питание 5 В, I2C через level shifter модуля). "
           "SDA/SCL не подтягивать к 5 В.",
           font=font(False, 17), fill=INK)
    d.text((60, H - 40),
           "Источник истины по пинам и адресам — main/config.h; перед сборкой сверить с datasheet модуля.",
           font=font(False, 17), fill=MUTED)

    out = OUT_DIR / "modules_i2c.png"
    img.save(out)
    return out


# --------------------------------------------------------------- diagram 2 ---
def render_io() -> Path:
    W = 1720
    rows = [
        ("out", "GPIO14", "SSR нагрева, PWM 1 кГц", "SSR-40DA · вход +", "радиатор обязателен; 0 % = выключено"),
        ("out", "GPIO15", "STEP", "A4988 · STEP", "NEMA17, дозатор отбора/NBK"),
        ("out", "GPIO16", "EN (active low)", "A4988 · ENABLE", "VDD 3.3 В, VM 12–24 В отдельно"),
        ("out", "GPIO39", "DIR", "A4988 · DIR", "TAKEOFF / NBK_FEED, меняется на простое"),
        ("out", "GPIO38", "LSA PWM 2 кГц", "PWM→0–5/0–10 В → LSA-TH3P40Y", "0 В = выключено; питание преобразователя отдельное"),
        ("out", "GPIO41", "Соленоид, PWM 25 Гц", "MOSFET-модуль → соленоид", "диод/снаббер, отдельное питание"),
        ("out", "GPIO47", "Safety relay", "Fail-safe реле (NC-контакт)", "heartbeat; размыкается при аварии"),
        ("out", "GPIO48", "Ext WDT DONE", "Внешний watchdog · DONE", "импульс подтверждения, эталон в INDEPENDENT_WATCHDOG.md"),
        ("out", "GPIO42", "Buzzer", "Зуммер 5 В через NPN-транзистор", "не strapping-пин; 5 В не на GPIO"),
        ("in", "GPIO4", "1-Wire DQ", "DS18B20 ×2 (куб + колонна)", "DQ + 4.7 кОм к 3.3 В; VDD 3.3 В"),
        ("in", "GPIO5", "HX711 DOUT", "HX711 · DOUT", "VCC 5 В (E+ ≈ 4.3 В), GND общий"),
        ("out", "GPIO6", "HX711 SCK", "HX711 · SCK", "тензодатчик, экранировать"),
        ("in", "GPIO7", "E-STOP", "Кнопка E-STOP (NC) → GND", "pull-up внутр.; 1 = авария или обрыв"),
        ("in", "GPIO40", "Поплавок уровня", "Поплавковый датчик → GND", "active-low, гистерезис 2 %"),
        ("out", "GPIO17", "CAN TX (TWAI)", "TJA1051 / SN65HVD230 · TXD", "500 кбит/с, 120 Ом на концах"),
        ("in", "GPIO18", "CAN RX (TWAI)", "TJA1051 · RXD → CANH/CANL", "вторая сторона — HMI-панель Waveshare 7\""),
    ]
    bh = 118
    H = 200 + len(rows) * 78 + 60 + 40 + bh + 30 + 4 * 30 + 56
    img = Image.new("RGB", (W, H), WHITE)
    d = ImageDraw.Draw(img)

    header(d, W,
           "Automatika — подключение готовых модулей (Arduino-стиль)",
           "Часть 2: дискретные входы/выходы, 1-Wire, шаговик, CAN и питание")
    legend(d, 60, 148, [
        ("out", "выход"), ("in", "вход"), ("can", "CAN"),
        ("5v", "5 В"), ("3v3", "3.3 В"), ("gnd", "GND"),
    ])

    y = 196
    chip_w = 220
    for kind, pin, func, module, note in rows:
        color = NET[kind]["color"]
        d.rounded_rectangle((60, y, 60 + chip_w, y + 54), radius=10, fill=INK)
        d.text((60 + chip_w / 2 - tw(d, pin, font(True, 21)) / 2, y + 14), pin,
               font=font(True, 21), fill=WHITE)

        d.text((60 + chip_w + 24, y - 2), func, font=font(False, 15), fill=MUTED)
        wire(d, [(60 + chip_w, y + 27), (620, y + 27)], color, head=True)
        d.polygon([(620, y + 27), (608, y + 21), (608, y + 33)], fill=color)

        d.rounded_rectangle((640, y, W - 60, y + 54), radius=10,
                            fill="#F4F8FB", outline=INK, width=2)
        d.text((656, y + 6), module, font=font(True, 18), fill=INK)
        d.text((656, y + 30), note, font=font(False, 14), fill=MUTED)
        y += 78

    # ---- power chain
    y += 30
    d.text((60, y), "Питание и безопасность", font=font(True, 24), fill=INK)
    y += 40
    blocks = [
        ("220 В AC", ["L / N / PE, 50 Гц"]),
        ("F1 + RV1 + EMI", ["5 A slow, варистор 275 В", "фильтр 250 В / 6 А"]),
        ("E-STOP", ["механический разрыв", "фазного провода"]),
        ("БП 5 В 3 А", ["ESP32, реле, клапаны"]),
    ]
    bx, bw, gap = 60, 340, 60
    for i, (title, lines) in enumerate(blocks):
        x = bx + i * (bw + gap)
        board(d, x, y, bw, bh, title, lines,
              head=HEAD_ACT if i in (2, 3) else HEAD, title_size=19, body_size=14)
        if i < len(blocks) - 1:
            ax0, ax1 = x + bw + 6, x + bw + gap - 6
            wire(d, [(ax0, y + bh / 2), (ax1, y + bh / 2)], MUTED, width=4, head=True)

    ty = y + bh + 24
    power_notes = [
        "5 В:  Grove SSR, HX711, катушки реле, клапаны, соленоид, зуммер.",
        "3.3 В: LDO/AMS1117 от 5 В → ESP32-S3, все I2C-модули, DS18B20, делители XKC.",
        "GND:  одна точка соединения; силовая и сигнальная земля разделены.",
        "220 В — только через автомат, предохранитель и E-STOP; GPIO7 — сигнал, не защита.",
    ]
    for i, line in enumerate(power_notes):
        d.text((60, ty + i * 30), line, font=font(False, 16),
               fill="#9B2C2C" if i == 3 else INK)

    d.text((60, H - 42),
           "Логика 3.3 В: 5 В сигналы (XKC-Y25-V, зуммер, реле) — только через делитель/транзистор. "
           "Источник истины — main/config.h.",
           font=font(False, 16), fill=MUTED)

    out = OUT_DIR / "modules_io.png"
    img.save(out)
    return out


if __name__ == "__main__":
    for path in (render_i2c(), render_io()):
        print(f"wrote {path} ({path.stat().st_size // 1024} KiB)")
