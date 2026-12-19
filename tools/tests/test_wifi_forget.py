# -*- coding: utf-8 -*-
"""Сброс Wi-Fi из веб-интерфейса: защита и наличие кнопки."""

import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


class WifiForgetTest(unittest.TestCase):
    def setUp(self):
        self.api = (ROOT / "main/web/web_api.c").read_text(encoding="utf-8")
        self.app = (ROOT / "littlefs/js/app.js").read_text(encoding="utf-8")

    def handler(self):
        start = self.api.index("static esp_err_t h_wifi_forget(")
        return self.api[start:self.api.index("static esp_err_t h_wifi(httpd_req_t", start)]

    def test_route_registered_with_key_policy(self):
        self.assertIn('.uri="/api/wifi/forget", .method=HTTP_POST, .handler=h_wifi_forget', self.api)
        policy = (ROOT / "main/web/route_policy_table.inc").read_text(encoding="utf-8")
        self.assertIn('"/api/wifi/forget", HTTP_POST, "h_wifi_forget", ROUTE_POLICY_KEY', policy)

    def test_handler_requires_key_and_refuses_while_running(self):
        body = self.handler()
        self.assertIn("api_check_auth(r) != ESP_OK", body)
        self.assertIn("state_get()->is_running", body)
        self.assertIn("ota_guard_check() != ESP_OK", body)

    def test_response_sent_before_reset(self):
        body = self.handler()
        self.assertLess(body.index("send_json("), body.index("wifi_prov_reset()"))

    def test_app_has_forget_button_and_handler(self):
        self.assertIn('id="wifi-forget"', self.app)
        self.assertIn("postJson('/api/wifi/forget'", self.app)
        self.assertRegex(self.app, r"confirm\(")

    def test_key_dialog_points_to_usb_key_read(self):
        self.assertIn("«Найти плату»", self.app)


if __name__ == "__main__":
    unittest.main()
