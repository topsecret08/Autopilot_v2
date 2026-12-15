"""Регрессия: поиск Wi-Fi сетей не разрывает STA-соединение."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


class WifiScanTest(unittest.TestCase):
    def test_background_scan_keeps_station(self):
        src = (ROOT / "main/net/wifi_prov.c").read_text(encoding="utf-8")
        start = src[src.index("esp_err_t wifi_prov_scan_start"):src.index("const char *wifi_prov_scan_json")]
        self.assertNotIn("esp_wifi_disconnect", start)
        self.assertNotIn("WIFI_SCAN_TYPE_PASSIVE", start)
        helper = src[src.index("static esp_err_t wifi_scan_begin"):src.index("esp_err_t wifi_prov_scan_start")]
        self.assertIn(".home_chan_dwell_time = 30", helper)
        self.assertIn(".scan_time.active.min = 50", helper)
        self.assertIn(".scan_time.active.max = 100", helper)
        self.assertIn("s_state == WIFI_STATE_CONNECTING", start)
        self.assertIn("s_scan_pending = true", start)
        task = src[src.index("void wifi_prov_task"):]
        self.assertIn("if (s_scan_pending && !s_scan_busy", task)
        self.assertIn("s_state != WIFI_STATE_CONNECTING", task)


if __name__ == "__main__":
    unittest.main()
