"""Регрессия: резерв внутренней RAM под SoftAP + provisioning."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]


def read(rel):
    return (ROOT / rel).read_text(encoding="utf-8")


class RamBudgetTest(unittest.TestCase):
    def test_wifi_buffers_are_compact(self):
        defaults = read("sdkconfig.defaults")
        expected = {
            "CONFIG_ESP_WIFI_STATIC_RX_BUFFER_NUM": "4",
            "CONFIG_ESP_WIFI_DYNAMIC_RX_BUFFER_NUM": "8",
            "CONFIG_ESP_WIFI_STATIC_TX_BUFFER_NUM": "4",
            "CONFIG_ESP_WIFI_CACHE_TX_BUFFER_NUM": "16",
            "CONFIG_ESP_WIFI_RX_BA_WIN": "4",
            "CONFIG_ESP_WIFI_TX_BA_WIN": "4",
            "CONFIG_ESP_WIFI_RX_MGMT_BUF_NUM_DEF": "3",
        }
        for key, value in expected.items():
            self.assertRegex(defaults, rf"(?m)^{key}={value}$", key)

    def test_background_task_stacks_use_psram(self):
        main = read("main/main.c")
        self.assertIn("xTaskCreatePinnedToCoreWithCaps", main)
        self.assertIn("MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT", main)
        for name in (
            "anomaly_task", "autolearn_task", "pid_autotune_task",
            "ws_telemetry_task", "remote_task", "mqtt_task",
            "telegram_task", "telegram_bot_task",
        ):
            self.assertRegex(main, rf"SPAWN_PSRAM\({name}\b", name)

        lua = read("main/script/lua_engine.c")
        self.assertRegex(
            lua,
            r"xTaskCreatePinnedToCoreWithCaps\(\s*lua_engine_task",
        )
        self.assertRegex(lua, r"xTaskCreatePinnedToCore\(lua_engine_task")

        mdns = read("main/net/mdns_service.c")
        psram = mdns.index("xTaskCreatePinnedToCoreWithCaps(")
        internal = mdns.index("xTaskCreatePinnedToCore(\n        mdns_task") \
            if "xTaskCreatePinnedToCore(\n        mdns_task" in mdns else -1
        if internal < 0:
            internal = mdns.find("xTaskCreatePinnedToCore(", psram + 1)
        # После PSRAM-вызова должен идти откат во внутреннюю RAM.
        self.assertGreater(internal, psram)

    def test_large_static_buffers_live_in_psram(self):
        expected = {
            "main/core/alerts.c": "alert_t s_buf",
            "main/core/trust_dashboard.c": "entry_t g_entries",
            "main/web/rate_limit.c": "client_bucket_t s_clients",
            "main/core/health.c": "char out[1280]",
            "main/core/recipes_db.c": "char md[1536]",
            "main/hal/hal_1wire.c": "float noise_buf",
            "main/net/wifi_prov.c": "wifi_ap_record_t aps[SCAN_MAX_APS]",
        }
        for rel, decl in expected.items():
            src = read(rel)
            self.assertIn("core/mem_attr.h", src, rel)
            self.assertRegex(
                src,
                rf"LARGE_BSS_ATTR\s+{re.escape(decl)}",
                rel,
            )


if __name__ == "__main__":
    unittest.main()
