"""Регрессия: fallback «/*» на HTTP/HTTPS должен использовать wildcard-matcher."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]


class WebFallbackTest(unittest.TestCase):
    def test_setup_mode_serves_http_without_redirect(self):
        src = (ROOT / "main/web/web_server.c").read_text(encoding="utf-8")
        self.assertIn("static const httpd_uri_t s_static_uris[]", src)
        self.assertIn("static esp_err_t h_http_fallback(httpd_req_t *r)", src)
        fallback = src[src.index("static esp_err_t h_http_fallback"):]
        fallback = fallback[:fallback.index("\n}\n") + 3]
        self.assertIn("setup_mode_active()", fallback)
        self.assertIn("h_https_redirect(r)", fallback)
        self.assertIn("s_static_uris[i].handler(r)", fallback)
        self.assertIn('.handler = h_http_fallback', src)

    def test_captive_probes_redirect_to_setup_page(self):
        src = (ROOT / "main/web/web_server.c").read_text(encoding="utf-8")
        for probe in ("/generate_204", "/hotspot-detect.html", "/ncsi.txt"):
            self.assertIn(f'"{probe}"', src)
        self.assertIn('"302 Found"', src)
        self.assertIn('"Location", "http://192.168.4.1/"', src)

    def test_captive_dns_is_started_with_provisioning(self):
        prov = (ROOT / "main/net/wifi_prov.c").read_text(encoding="utf-8")
        self.assertIn('#include "net/captive_dns.h"', prov)
        self.assertIn("captive_dns_init();", prov)
        cmake = (ROOT / "main/CMakeLists.txt").read_text(encoding="utf-8")
        self.assertIn("net/captive_dns.c", cmake)
        self.assertIn("net/captive_dns_logic.c", cmake)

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

    def test_all_app_js_imports_embedded_and_registered(self):
        js_dir = ROOT / "littlefs/js"
        reachable = set()

        def scan(name):
            if name in reachable:
                return
            reachable.add(name)
            path = js_dir / name
            self.assertTrue(path.exists(), f"нет файла {name}")
            src = path.read_text(encoding="utf-8")
            for imp in re.findall(r"""(?:from|import)\s*['"](\./[^'"]+)['"]""", src):
                scan(imp[2:])

        scan("app.js")
        web_server = (ROOT / "main/web/web_server.c").read_text(encoding="utf-8")
        cmake = (ROOT / "main/CMakeLists.txt").read_text(encoding="utf-8")
        registered = set(re.findall(r'\.uri="/js/([^"]+)"', web_server))
        embedded = set(re.findall(r"\$\{WEB_DIR\}/js/([^\"\s]+)", cmake))
        self.assertEqual(sorted(reachable - registered), [])
        self.assertEqual(sorted(reachable - embedded), [])
        # И наоборот: всё встроенное должно иметь HTTP-обработчик.
        self.assertEqual(sorted(embedded - registered), [])

    def test_servers_support_parallel_connections_and_keepalive(self):
        http = (ROOT / "main/web/web_server.c").read_text(encoding="utf-8")
        https = (ROOT / "main/web/https_server.c").read_text(encoding="utf-8")
        self.assertIn("cfg.keep_alive_enable = true;", http)
        self.assertIn("cfg.httpd.keep_alive_enable   = true;", https)
        m = re.search(r"cfg\.httpd\.max_open_sockets\s*=\s*(\d+);", https)
        self.assertTrue(m)
        self.assertGreaterEqual(int(m.group(1)), 6)
        defaults = (ROOT / "sdkconfig.defaults").read_text(encoding="utf-8")
        m = re.search(r"(?m)^CONFIG_LWIP_MAX_SOCKETS=(\d+)$", defaults)
        self.assertTrue(m)
        self.assertGreaterEqual(int(m.group(1)), 20)
        m = re.search(r"cfg\.httpd\.stack_size\s*=\s*(\d+);", https)
        self.assertTrue(m)
        self.assertGreaterEqual(int(m.group(1)), 16384,
                                "TLS-рукопожатие mbedTLS переполняло 10 КБ стека")
        m = re.search(r"cfg\.stack_size\s*=\s*(\d+);", http)
        self.assertTrue(m)
        self.assertGreaterEqual(int(m.group(1)), 12288)


if __name__ == "__main__":
    unittest.main()
