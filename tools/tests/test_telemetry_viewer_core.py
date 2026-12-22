"""Unit tests for the standalone telemetry viewer's CSV contract."""
import ast
import csv
import math
import sys
import tempfile
import unittest
from pathlib import Path

VIEWER_DIR = Path(__file__).resolve().parents[1] / "telemetry_viewer"
sys.path.insert(0, str(VIEWER_DIR))

from telemetry_core import (  # noqa: E402
    CSV_FIELDS,
    analyse_history,
    flatten_frame,
    read_history_csv,
)


class TelemetryViewerCoreTests(unittest.TestCase):
    def test_desktop_gui_source_parses_without_importing_gui_dependencies(self):
        source = (VIEWER_DIR / "telemetry_viewer.py").read_text(encoding="utf-8")
        ast.parse(source, filename="telemetry_viewer.py")

    def test_flatten_frame_keeps_sensor_channels_and_missing_values(self):
        row = flatten_frame({
            "tc": 78.125,
            "p": 42,
            "mode": "rectify",
            "ds18b20": [20.125, None],
            "ntc": [22.12345],
        }, epoch=1_800_000_000.0)

        self.assertEqual(row["tc"], 78.125)
        self.assertEqual(row["mode"], "rectify")
        self.assertEqual(row["ds18b20_1"], 20.125)
        self.assertIsNone(row["ds18b20_2"])
        self.assertEqual(row["ntc_1"], 22.12345)
        self.assertIsNone(row["ntc_8"])
        self.assertIn("timestamp_utc", row)

    def test_csv_round_trip_preserves_channel_columns(self):
        frame = flatten_frame({
            "tc": 79.25,
            "ts": 77.5,
            "p": 35.0,
            "ds18b20": [20.5, 21.5],
            "ntc": [23.456],
        }, epoch=1_800_000_000.0)
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "run.csv"
            with path.open("w", encoding="utf-8-sig", newline="") as stream:
                writer = csv.DictWriter(stream, fieldnames=CSV_FIELDS)
                writer.writeheader()
                writer.writerow(frame)

            history = read_history_csv(path)

        self.assertEqual(history["rows"], 1)
        self.assertAlmostEqual(history["series"]["tc"][0], 79.25)
        self.assertAlmostEqual(history["series"]["ds18b20_2"][0], 21.5)
        self.assertAlmostEqual(history["series"]["ntc_1"][0], 23.456)

    def test_temperature_ts_column_is_not_mistaken_for_timestamp(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "legacy.csv"
            with path.open("w", encoding="utf-8", newline="") as stream:
                writer = csv.DictWriter(stream, fieldnames=["tc", "ts", "p"])
                writer.writeheader()
                writer.writerow({"tc": 70.0, "ts": 66.0, "p": 20})
                writer.writerow({"tc": 71.0, "ts": 67.0, "p": 25})
            history = read_history_csv(path)

        self.assertEqual(history["times"], [0.0, 1.0])
        self.assertEqual(history["series"]["ts"], [66.0, 67.0])

    def test_analysis_reports_gaps_and_temperature_jumps(self):
        history = {
            "times": [100.0, 101.0, 105.0],
            "series": {
                "tc": [70.0, 70.5, 74.0],
                "ntc_1": [20.0, 20.1, float("nan")],
            },
        }
        report = "\n".join(analyse_history(history))
        self.assertIn("Интервалов длиннее 1,5 с: 1", report)
        self.assertIn("скачок", report)
        self.assertIn("NTC", report)

    def test_header_only_csv_is_valid_empty_history(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "empty.csv"
            with path.open("w", encoding="utf-8", newline="") as stream:
                writer = csv.DictWriter(stream, fieldnames=CSV_FIELDS)
                writer.writeheader()
            history = read_history_csv(path)
        self.assertEqual(history["rows"], 0)
        self.assertEqual(analyse_history(history), ["В файле нет строк с данными."])


if __name__ == "__main__":
    unittest.main()
