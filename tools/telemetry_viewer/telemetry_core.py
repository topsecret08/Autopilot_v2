"""Data conversion and CSV analysis for the Autopilot desktop telemetry viewer.

This module intentionally uses only the Python standard library so its CSV
handling can be tested without Qt or a running controller.
"""
from __future__ import annotations

import csv
import datetime as dt
import math
from pathlib import Path
from typing import Any

CHANNELS = 8

SCALAR_FIELDS = (
    "tc", "ts", "p", "p_auto", "p_manual", "m", "sa", "es", "lv", "r",
    "stg", "paused", "mode", "pressure", "vacuum", "heads", "body", "tails",
    "jacket", "tank", "elapsed", "estop_healthy", "level_required_fault",
    "actions_blocked", "overflow_latched", "scale_g", "scale_ml",
    "scale_flow", "fl", "eq", "vg", "nf", "vo", "ph", "qs",
    "boost_active", "cool_guard", "finish_active", "finish_left_s",
    "boost_power", "boost_stop_cube", "boost_stop_col", "mb_abv",
    "abv_est_valid",
)

ARRAY_COLUMNS = {
    "ds18b20": tuple(f"ds18b20_{i}" for i in range(1, CHANNELS + 1)),
    "ntc": tuple(f"ntc_{i}" for i in range(1, CHANNELS + 1)),
}

CSV_FIELDS = (
    "timestamp_utc",
    "timestamp_epoch",
    *SCALAR_FIELDS,
    *ARRAY_COLUMNS["ds18b20"],
    *ARRAY_COLUMNS["ntc"],
)

# key: (Russian label, physical unit)
SIGNAL_INFO: dict[str, tuple[str, str]] = {
    "tc": ("Температура куба", "°C"),
    "ts": ("Температура колонны", "°C"),
    "jacket": ("Температура рубашки", "°C"),
    "tank": ("Температура бака", "°C"),
    "p": ("Фактическая мощность", "%"),
    "p_auto": ("Автоматическая мощность", "%"),
    "boost_power": ("Мощность разгона", "%"),
    "pressure": ("Давление", "bar"),
    "vacuum": ("Вакуум", "mbar"),
    "lv": ("Уровень", "%"),
    "m": ("Скорость отбора", "мл/мин"),
    "scale_g": ("Вес", "г"),
    "scale_ml": ("Объём по весам", "мл"),
    "scale_flow": ("Расход по весам", "мл/мин"),
    "heads": ("Отобрано голов", "мл"),
    "body": ("Отобрано тела", "мл"),
    "tails": ("Отобрано хвостов", "мл"),
    "mb_abv": ("Расчётная крепость", "% об."),
    "qs": ("Оценка качества", "балл"),
    "elapsed": ("Время процесса", "с"),
    "boost_stop_cube": ("Порог разгона по кубу", "°C"),
    "boost_stop_col": ("Порог разгона по колонне", "°C"),
}
for _i, _key in enumerate(ARRAY_COLUMNS["ds18b20"], 1):
    SIGNAL_INFO[_key] = (f"DS18B20 · канал {_i}", "°C")
for _i, _key in enumerate(ARRAY_COLUMNS["ntc"], 1):
    SIGNAL_INFO[_key] = (f"NTC · канал {_i}", "°C")

DEFAULT_SIGNALS = ("tc", "ts", "p", "pressure")
UNIT_ORDER = ("°C", "%", "bar", "mbar", "мл/мин", "г", "мл", "% об.", "балл", "с")


def _number(value: Any) -> float | None:
    if value is None or value == "":
        return None
    if isinstance(value, bool):
        return float(value)
    try:
        result = float(value)
    except (TypeError, ValueError):
        return None
    return result if math.isfinite(result) else None


def flatten_frame(frame: dict[str, Any], epoch: float | None = None) -> dict[str, Any]:
    """Flatten one WebSocket telemetry frame into a stable CSV row."""
    if epoch is None:
        epoch = dt.datetime.now(dt.timezone.utc).timestamp()
    stamp = dt.datetime.fromtimestamp(epoch, dt.timezone.utc)
    row: dict[str, Any] = {
        "timestamp_utc": stamp.isoformat(timespec="milliseconds"),
        "timestamp_epoch": f"{epoch:.3f}",
    }

    for key in SCALAR_FIELDS:
        if key not in frame:
            row[key] = None
            continue
        value = frame[key]
        if isinstance(value, (str, bool)):
            row[key] = value
        else:
            row[key] = _number(value)

    for source, columns in ARRAY_COLUMNS.items():
        values = frame.get(source)
        if not isinstance(values, list):
            values = []
        for index, column in enumerate(columns):
            row[column] = _number(values[index]) if index < len(values) else None
    return row


def _parse_timestamp(row: dict[str, str], fallback_index: int) -> float:
    for key in ("timestamp_epoch", "timestamp", "ts", "t", "time"):
        raw = row.get(key)
        if raw is None or raw == "":
            continue
        try:
            value = float(raw)
            if value > 10_000_000_000:  # Unix milliseconds
                value /= 1000.0
            return value
        except (TypeError, ValueError):
            try:
                parsed = dt.datetime.fromisoformat(raw.replace("Z", "+00:00"))
                if parsed.tzinfo is None:
                    parsed = parsed.replace(tzinfo=dt.timezone.utc)
                return parsed.timestamp()
            except (TypeError, ValueError):
                pass
    return float(fallback_index)


def read_history_csv(path: str | Path) -> dict[str, Any]:
    """Load a telemetry CSV and return timestamps, numeric series and metadata."""
    source = Path(path)
    times: list[float] = []
    series: dict[str, list[float]] = {}
    rows_read = 0

    with source.open("r", encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream)
        if not reader.fieldnames:
            raise ValueError("В CSV нет строки заголовков.")
        fields = set(reader.fieldnames)
        keys = [key for key in SIGNAL_INFO if key in fields]
        if not keys:
            # Fallback for CSV files with a familiar set of telemetry columns
            # but headers in a different order or an older export.
            keys = [key for key in SIGNAL_INFO if key in fields]
        series = {key: [] for key in keys}

        for index, row in enumerate(reader):
            timestamp = _parse_timestamp(row, index)
            times.append(timestamp)
            rows_read += 1
            for key in keys:
                value = _number(row.get(key))
                series[key].append(float("nan") if value is None else value)

    return {
        "times": times,
        "series": series,
        "rows": rows_read,
        "path": str(source),
        "fields": list(series),
    }


def analyse_history(history: dict[str, Any]) -> list[str]:
    """Summarise coverage, gaps and conspicuous temperature jumps."""
    times: list[float] = history.get("times", [])
    series: dict[str, list[float]] = history.get("series", {})
    if not times:
        return ["В файле нет строк с данными."]

    gaps = [times[i] - times[i - 1] for i in range(1, len(times))
            if times[i] > times[i - 1]]
    large_gaps = [gap for gap in gaps if gap > 1.5]
    max_gap = max(gaps, default=0.0)
    duration = max(0.0, times[-1] - times[0])
    report = [
        f"Записей: {len(times):,}".replace(",", " "),
        f"Длительность: {duration / 3600:.2f} ч",
        f"Каналов с колонками в файле: {len(series)}",
        f"Интервалов длиннее 1,5 с: {len(large_gaps)}",
        f"Максимальный разрыв: {max_gap:.2f} с",
    ]

    for key, values in series.items():
        valid = [value for value in values if math.isfinite(value)]
        if not valid:
            report.append(f"{SIGNAL_INFO.get(key, (key, ''))[0]}: нет валидных значений")
            continue
        missing_pct = 100.0 * (len(values) - len(valid)) / max(1, len(values))
        if missing_pct > 0:
            report.append(
                f"{SIGNAL_INFO.get(key, (key, ''))[0]}: пропуски {missing_pct:.1f}%"
            )

    jumps: list[str] = []
    for key, values in series.items():
        if key not in ("tc", "ts", "jacket", "tank") and not key.startswith(("ds18b20_", "ntc_")):
            continue
        threshold = 4.0 if key == "ts" else 2.0
        for index in range(1, min(len(values), len(times))):
            previous, current = values[index - 1], values[index]
            delta_t = times[index] - times[index - 1]
            if (math.isfinite(previous) and math.isfinite(current) and
                    0 < delta_t <= 15 and abs(current - previous) > threshold):
                label = SIGNAL_INFO.get(key, (key, ""))[0]
                jumps.append(
                    f"{label}: скачок {current - previous:+.2f} °C "
                    f"за {delta_t:.1f} с (около строки {index + 2})"
                )
                if len(jumps) >= 20:
                    break
        if len(jumps) >= 20:
            break

    if jumps:
        report.append("Подозрительные температурные скачки:")
        report.extend(jumps)
    else:
        report.append("Скачков температуры по заданным порогам не обнаружено.")
    report.append(
        "Примечание: это проверка качества записи и резких скачков, "
        "а не заключение о неисправности датчика или ходе процесса."
    )
    return report
