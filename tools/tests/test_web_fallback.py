"""Регрессия: fallback «/*» на HTTP/HTTPS должен использовать wildcard-matcher."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


class WebFallbackTest(unittest.TestCase):
    def test_http_server_uses_wildcard_uri_match(self):
        src = (ROOT / "main/web/web_server.c").read_text(encoding="utf-8")
        self.assertIn("cfg.uri_match_fn = httpd_uri_match_wildcard;", src)
        # Fallback-маршрут должен оставаться зарегистрированным.
        self.assertIn('.uri="/*"', src)

    def test_https_server_uses_wildcard_uri_match(self):
        src = (ROOT / "main/web/https_server.c").read_text(encoding="utf-8")
        self.assertIn(
            "cfg.httpd.uri_match_fn      = httpd_uri_match_wildcard;", src
        )

    def test_request_header_limit_fits_browser_headers(self):
        defaults = (ROOT / "sdkconfig.defaults").read_text(encoding="utf-8")
        line = next(
            (l for l in defaults.splitlines()
             if l.startswith("CONFIG_HTTPD_MAX_REQ_HDR_LEN=")),
            "",
        )
        self.assertTrue(line, "CONFIG_HTTPD_MAX_REQ_HDR_LEN не задан")
        self.assertGreaterEqual(int(line.split("=", 1)[1]), 2048)


if __name__ == "__main__":
    unittest.main()
