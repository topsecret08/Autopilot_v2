"""Regression checks for the controller/PWA live telemetry contract."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


class LiveTelemetryContract(unittest.TestCase):
    def test_websocket_normalizes_missing_level_before_json(self):
        source = (ROOT / "main/web/ws_telemetry.c").read_text(encoding="utf-8")
        self.assertIn("finite_or(level_get_percent(), -1.0f)", source)
        self.assertIn(r'\"lv\":%.0f', source)
        self.assertIn("finite_or(hw_temp_read_fast(HW_TEMP_CUBE), -127.0f)", source)

    def test_websocket_carries_dashboard_state(self):
        source = (ROOT / "main/web/ws_telemetry.c").read_text(encoding="utf-8")
        for field in (r'\"paused\":%d', r'\"mode\":\"%s\"',
                      r'\"pressure\":%.2f', r'\"heads\":%.0f',
                      r'\"overflow_latched\":%d',
                      r'\"boost_active\":%d', r'\"finish_active\":%d'):
            self.assertIn(field, source)

    def test_rest_state_is_only_a_fallback_and_not_repolled_for_params(self):
        source = (ROOT / "littlefs/js/app.js").read_text(encoding="utf-8")
        self.assertIn("function hasFreshTelemetry()", source)
        self.assertIn("statePollBusy ||", source)
        self.assertIn(
            "hasFreshTelemetry() && Date.now() - lastFullStateAt < FULL_STATE_RECONCILE_MS",
            source,
        )
        self.assertNotIn("setInterval(loadParamDefs", source)
        self.assertIn("setInterval(pollState, 4000)", source)

    def test_websocket_exports_cache_only_sensor_arrays(self):
        websocket = (ROOT / "main/web/ws_telemetry.c").read_text(encoding="utf-8")
        ntc = (ROOT / "main/hal/ntc.c").read_text(encoding="utf-8")
        self.assertIn('"ds18b20", 8, false', websocket)
        self.assertIn('"ntc", 8, true', websocket)
        self.assertIn("hal_1wire_read_fast(i)", websocket)
        self.assertIn("ntc_read_cached(i, &value)", websocket)
        self.assertNotIn("ntc_read_c(i)", websocket)
        self.assertNotIn("ntc_mutex(", cached)
        self.assertIn("xSemaphoreTake(mutex, 0)", cached)
        cached = ntc.split("bool ntc_read_cached", 1)[1].split(
            "bool ntc_channel_ok", 1
        )[0]
        self.assertNotIn("hal_ads_voltage", cached)
        self.assertNotIn("ntc_read(", cached)

    def test_temperature_precision_in_web_and_ntc_diagnostics(self):
        app = (ROOT / "littlefs/js/app.js").read_text(encoding="utf-8")
        settings = (ROOT / "littlefs/js/device-settings.js").read_text(encoding="utf-8")
        api = (ROOT / "main/web/web_api.c").read_text(encoding="utf-8")
        self.assertIn("value.toFixed(2)", app)
        self.assertIn("Number(raw).toFixed(3)", settings)
        self.assertIn('"%s%.3f"', api)

    def test_api_json_is_not_cached(self):
        source = (ROOT / "main/web/web_api.c").read_text(encoding="utf-8")
        self.assertIn('"Cache-Control", "no-store, no-cache, must-revalidate"', source)

    def test_rest_state_sanitizes_inactive_mpc_nan(self):
        source = (ROOT / "main/web/web_api.c").read_text(encoding="utf-8")
        self.assertIn("json_finite(s->mpc_predicted_c, -1.0f)", source)
        self.assertIn("json_finite(s->cube_temp, -127.0f)", source)
        self.assertIn("json_finite(s->scale_weight_g, -1.0f)", source)

    def test_start_rejects_duplicate_process_start(self):
        source = (ROOT / "main/web/web_api.c").read_text(encoding="utf-8")
        guard = source.index("if (current.is_running)")
        mode_restart = source.index("mode_set(m);")
        self.assertLess(guard, mode_restart)
        self.assertIn("already_running", source[guard:mode_restart])


if __name__ == "__main__":
    unittest.main()
