from __future__ import annotations

import unittest

from tools.configurator.gui import App


class EventsParsingTest(unittest.TestCase):
    def setUp(self):
        self.app = object.__new__(App)

    def test_api_returns_bare_array(self):
        data = [
            {"ts_ms": 1000, "type": 0, "name": "EVENT_INFO", "msg": "boot"},
            {"ts_ms": 2000, "type": 2, "name": "EVENT_ERROR", "msg": "overheat"},
        ]
        rows = self.app._parse_events(data, uptime_ms=2000.0, now=1_000_000.0)
        self.assertEqual(len(rows), 2)
        self.assertEqual(rows[0]["level"], "ERROR")
        self.assertEqual(rows[0]["type"], "EVENT_ERROR")
        self.assertGreater(rows[0]["ts"], rows[1]["ts"])

    def test_dictionary_payload_and_dedup(self):
        item = {"ts_ms": 500, "type": 1, "name": "EVENT_WARNING", "msg": "sensor"}
        rows = self.app._parse_events({"events": [item, item]}, uptime_ms=0.0)
        self.assertEqual(len(rows), 1)
        self.assertEqual(rows[0]["level"], "WARN")

    def test_levels(self):
        self.assertEqual(self.app._event_level({"type": 0}), "INFO")
        self.assertEqual(self.app._event_level({"type": 1}), "WARN")
        self.assertEqual(self.app._event_level({"type": 2}), "ERROR")
        self.assertEqual(self.app._event_level({"type": 3}), "ERROR")
        self.assertEqual(self.app._event_level({"type": 4}), "INFO")

    def test_unexpected_payload(self):
        self.assertEqual(self.app._parse_events(None, 0.0), [])
        self.assertEqual(self.app._parse_events("bad", 0.0), [])

    def test_time_from_milliseconds(self):
        self.assertEqual(self.app._event_time({"ts_ms": 123456}), 123456.0)
        self.assertEqual(self.app._event_time({"timestamp": 123456789012}), 123456789.012)


if __name__ == "__main__":
    unittest.main()
