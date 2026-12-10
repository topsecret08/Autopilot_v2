# -*- coding: utf-8 -*-
"""Схема пользовательского экрана HMI: версии, миграции и проверка.

Модуль намеренно не зависит от веб-сервера: его используют serve.py и
host-тесты. Формат описан в docs/design/HMI_CUSTOM_LAYOUT.md.
"""

from __future__ import annotations

import copy
import re

SCHEMA_VERSION = 2

NAME_RE = re.compile(r"^[a-z0-9_-]{1,32}$")
ASSET_RE = re.compile(r"^assets/[A-Za-z0-9_-]{1,48}\.png$")

CANVAS_W = 800
CANVAS_H = 480

SENSORS = {
    "tc": ("T куба, °C", -20.0, 150.0),
    "ts": ("Уставка, °C", -20.0, 150.0),
    "m": ("Доп. температура, °C", -20.0, 150.0),
    "p": ("Мощность, %", 0.0, 100.0),
    "lv": ("Уровень, %", 0.0, 100.0),
    "stg": ("Стадия", 0.0, 11.0),
    "heads": ("Головы, мл", 0.0, 100000.0),
    "body": ("Тело, мл", 0.0, 100000.0),
    "tails": ("Хвосты, мл", 0.0, 100000.0),
    "flow": ("Поток, л/мин", 0.0, 100.0),
    "baro": ("Давление, мбар", 0.0, 2000.0),
    "pt506_bar": ("PT-506, бар", 0.0, 10.0),
    "elapsed": ("Наработка", 0.0, 10 ** 9),
    "frac": ("Фракция", 0.0, 3.0),
    "alarm_count": ("Аварии, шт", 0.0, 100.0),
}

STATUSES = {"link", "run", "pause", "estop", "alarm_count"}

FIELDS = {
    0: (0.0, 100.0),
    1: (0.0, 5000.0),
    2: (0.0, 150.0),
    3: (0.0, 150.0),
    4: (0.0, 30.0),
    5: (0.0, 7200.0),
    8: (0.0, 100000.0),
    9: (0.0, 150.0),
    10: (0.0, 1.0),
}

ACTIONS = {
    "start", "stop", "power", "setpoint", "mode", "screen",
    "actuator_test",
    "safety_reset", "overflow_reset", "boost_start", "boost_stop",
    "pid_autotune_start", "pid_autotune_stop", "reset_mode", "back",
}

# type -> обязательные поля (для предупреждений, не ошибок)
LAYER_TYPES = {
    "image", "sensor", "status", "button", "actuator", "text", "rect",
    "bar", "chart", "slider", "alarm", "input",
}

TEXT_ALIGN = {"left", "center", "right"}
VALIGN = {"top", "middle", "bottom"}
WRAP = {"clip", "wrap", "dots"}
SHAPES = {"rounded", "rect", "pill", "circle"}
FONT_SIZES = {12, 14, 16, 18, 20, 24, 28, 32}

MAX_LAYERS = 64
MAX_ASSETS = 32


def _issue(level, code, message, layer=None):
    item = {"level": level, "code": code, "message": message}
    if layer is not None:
        item["layer"] = layer
    return item


def upgrade_layout(layout):
    """Приводит старую схему к текущей версии. Возвращает (layout, changed)."""
    if not isinstance(layout, dict):
        return layout, False
    out = copy.deepcopy(layout)
    changed = False
    version = out.get("version")
    if not isinstance(version, int):
        version = 1
    if version < 2:
        canvas = out.setdefault("canvas", {})
        if isinstance(canvas, dict) and "safe" not in canvas:
            canvas["safe"] = False
            changed = True
        out["version"] = 2
        changed = True
    for layer in out.get("layers") or []:
        if not isinstance(layer, dict):
            continue
        if layer.get("type") == "sensor" and "text_opacity" not in layer:
            # версия 1 не знала прозрачности текста
            layer["text_opacity"] = 100
            changed = True
    return out, changed


def _num(v, default=None):
    if isinstance(v, bool):
        return default
    if isinstance(v, (int, float)):
        return float(v)
    return default


def _in_range(v, lo, hi):
    return _num(v) is not None and lo <= float(v) <= hi


def validate_layout(layout):
    """Возвращает список замечаний: level = error | warning."""
    issues = []
    if not isinstance(layout, dict):
        return [_issue("error", "layout", "layout.json должен быть объектом")]

    if layout.get("version") not in (1, 2):
        issues.append(_issue("warning", "version",
                             "неизвестная версия схемы: %r" % (layout.get("version"),)))
    canvas = layout.get("canvas")
    if not isinstance(canvas, dict):
        issues.append(_issue("error", "canvas", "нет объекта canvas"))
        canvas = {}
    cw, ch = _num(canvas.get("w")), _num(canvas.get("h"))
    if cw != CANVAS_W or ch != CANVAS_H:
        issues.append(_issue("warning", "canvas.size",
                             "холст %s×%s, панель ожидает %d×%d" %
                             (canvas.get("w"), canvas.get("h"), CANVAS_W, CANVAS_H)))

    layers = layout.get("layers")
    if not isinstance(layers, list):
        return issues + [_issue("error", "layers", "layers должен быть массивом")]
    if len(layers) > MAX_LAYERS:
        issues.append(_issue("error", "layers.count",
                             "слоёв %d, максимум %d (ограничение прошивки)" %
                             (len(layers), MAX_LAYERS)))

    seen = set()
    images = set()
    for i, layer in enumerate(layers):
        tag = "#%d" % (i + 1)
        if not isinstance(layer, dict):
            issues.append(_issue("error", "layer", "слой не объект", tag))
            continue
        lid = layer.get("id")
        if not isinstance(lid, str) or not re.match(r"^[A-Za-z0-9_-]{1,24}$", lid or ""):
            issues.append(_issue("error", "id", "id: буквы/цифры/_/-, до 24 символов", tag))
        elif lid in seen:
            issues.append(_issue("error", "id.dup", "повторяется id «%s»" % lid, tag))
        seen.add(lid)

        t = layer.get("type")
        if t not in LAYER_TYPES:
            issues.append(_issue("error", "type", "неизвестный тип слоя: %r" % (t,), tag))
            continue

        for key in ("x", "y", "w", "h"):
            if _num(layer.get(key)) is None:
                issues.append(_issue("error", key, "нет числа %s" % key, tag))
        w, h = _num(layer.get("w"), 0), _num(layer.get("h"), 0)
        if w is not None and w < 8:
            issues.append(_issue("warning", "size", "ширина меньше 8 px", tag))
        if h is not None and h < 8:
            issues.append(_issue("warning", "size", "высота меньше 8 px", tag))
        x, y = _num(layer.get("x"), 0), _num(layer.get("y"), 0)
        if x + w <= 0 or y + h <= 0 or x >= CANVAS_W or y >= CANVAS_H:
            issues.append(_issue("warning", "offscreen", "слой полностью за холстом", tag))
        if _num(layer.get("rot"), 0) and not _in_range(layer.get("rot"), -180, 180):
            issues.append(_issue("warning", "rot", "поворот вне −180…180", tag))
        if not _in_range(layer.get("opacity", 100), 0, 100):
            issues.append(_issue("warning", "opacity", "прозрачность вне 0…100", tag))

        font = layer.get("font")
        if font is not None and int(_num(font, 0)) not in FONT_SIZES:
            issues.append(_issue("warning", "font",
                                 "шрифт %s px не встроен, панель покажет ближайший" % font, tag))
        align = layer.get("align")
        if align is not None and align not in TEXT_ALIGN:
            issues.append(_issue("warning", "align", "выравнивание: left/center/right", tag))

        if t == "image":
            asset = layer.get("asset")
            if not isinstance(asset, str) or not ASSET_RE.match(asset):
                issues.append(_issue("error", "asset",
                                     "asset: assets/<имя>.png", tag))
            else:
                images.add(asset)
        elif t in ("sensor", "bar", "chart"):
            sid = layer.get("sensor")
            if t == "chart" and isinstance(layer.get("series"), list) and layer["series"]:
                series = layer["series"]
                if len(series) > 4:
                    issues.append(_issue("error", "series", "в графике максимум 4 серии", tag))
                for si, ser in enumerate(series):
                    if not isinstance(ser, dict) or ser.get("sensor") not in SENSORS:
                        issues.append(_issue("error", "series",
                                             "серия %d: неизвестный датчик" % (si + 1), tag))
            elif sid not in SENSORS:
                issues.append(_issue("error", "sensor", "неизвестный датчик: %r" % (sid,), tag))
            if t == "chart" and not _in_range(layer.get("points", 60), 10, 120):
                issues.append(_issue("warning", "points", "точек графика: 10…120", tag))
            if t in ("bar", "chart"):
                lo, hi = _num(layer.get("min")), _num(layer.get("max"))
                if lo is not None and hi is not None and hi <= lo:
                    issues.append(_issue("error", "range", "max должен быть больше min", tag))
            for key in ("warn_above", "alarm_above", "warn_below", "alarm_below"):
                if key in layer and _num(layer.get(key)) is None:
                    issues.append(_issue("error", key, "%s должен быть числом" % key, tag))
        elif t == "status":
            if layer.get("source") not in STATUSES:
                issues.append(_issue("error", "status",
                                     "источник: link/run/pause/estop/alarm_count", tag))
        elif t == "button":
            action = layer.get("action")
            if action not in ACTIONS:
                issues.append(_issue("error", "action",
                                     "неизвестное действие: %r" % (action,), tag))
            if action == "power" and not _in_range(layer.get("value", 0), 0, 100):
                issues.append(_issue("error", "value", "мощность 0…100 %", tag))
            if action == "setpoint":
                field = _num(layer.get("field"), -1)
                if field not in FIELDS:
                    issues.append(_issue("error", "field",
                                         "поле уставки: 0,1,2,3,4,5,8,9,10", tag))
                else:
                    lo, hi = FIELDS[int(field)]
                    if not _in_range(layer.get("value", 0), lo, hi):
                        issues.append(_issue("error", "value",
                                             "уставка вне %g…%g" % (lo, hi), tag))
            if action == "screen" and not str(layer.get("target") or "").strip():
                issues.append(_issue("error", "target", "не выбран экран назначения", tag))
            if action == "actuator_test" and not _in_range(layer.get("channel", 0), 0, 21):
                issues.append(_issue("error", "channel", "канал исполнителя 0…21", tag))
            if action in ("start", "stop") and layer.get("confirm") not in (True, False, None):
                issues.append(_issue("warning", "confirm", "confirm: true/false", tag))
        elif t == "actuator":
            if not _in_range(layer.get("channel", 0), 0, 7):
                issues.append(_issue("error", "channel", "канал исполнителя 0…7", tag))
        elif t == "slider":
            action = layer.get("action")
            if action not in ("power", "setpoint"):
                issues.append(_issue("error", "action",
                                     "слайдер: action = power | setpoint", tag))
            lo, hi = _num(layer.get("min"), 0), _num(layer.get("max"), 100)
            if lo is not None and hi is not None and hi <= lo:
                issues.append(_issue("error", "range", "max должен быть больше min", tag))
            if not _in_range(layer.get("value", 0), lo or 0, hi or 100):
                issues.append(_issue("warning", "value", "значение вне диапазона слайдера", tag))
        elif t == "input":
            action = layer.get("action")
            if action not in ("power", "setpoint"):
                issues.append(_issue("error", "action",
                                     "поле ввода: action = power | setpoint", tag))
        elif t == "text":
            if not str(layer.get("text") or "").strip():
                issues.append(_issue("warning", "text", "пустая подпись", tag))
            if layer.get("wrap") is not None and layer.get("wrap") not in WRAP:
                issues.append(_issue("warning", "wrap", "wrap: clip/wrap/dots", tag))
            if layer.get("valign") is not None and layer.get("valign") not in VALIGN:
                issues.append(_issue("warning", "valign", "valign: top/middle/bottom", tag))

        cond = layer.get("show_if")
        if cond is not None:
            if not isinstance(cond, dict):
                issues.append(_issue("error", "show_if", "show_if должен быть объектом", tag))
            else:
                kind = cond.get("kind")
                if kind == "status":
                    if cond.get("id") not in STATUSES:
                        issues.append(_issue("error", "show_if.id", "неизвестный статус", tag))
                elif kind == "sensor":
                    if cond.get("id") not in SENSORS:
                        issues.append(_issue("error", "show_if.id", "неизвестный датчик", tag))
                    if cond.get("op") not in (">", "<", ">=", "<="):
                        issues.append(_issue("error", "show_if.op", "op: > < >= <=", tag))
                    if _num(cond.get("value")) is None:
                        issues.append(_issue("error", "show_if.value", "нужно число", tag))
                else:
                    issues.append(_issue("error", "show_if.kind", "kind: status | sensor", tag))

    if len(images) > MAX_ASSETS:
        issues.append(_issue("error", "assets.count",
                             "картинок %d, максимум %d" % (len(images), MAX_ASSETS)))
    return issues


def errors_only(issues):
    return [i for i in issues if i["level"] == "error"]
