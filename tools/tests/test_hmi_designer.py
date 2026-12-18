# -*- coding: utf-8 -*-
"""Host-тесты локального конструктора HMI (serve.py + schema.py)."""

import base64
import io
import json
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import unittest
import urllib.error
import urllib.request
import zipfile
import zlib
from pathlib import Path

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS / "hmi_designer"))

import schema  # noqa: E402
import serve  # noqa: E402


def png_bytes(w=2, h=2):
    raw = b"".join(b"\x00" + b"\xff\x00\x00" * w for _ in range(h))

    def chunk(kind, data):
        body = struct.pack(">I", len(data)) + kind + data
        return body + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    return (serve.PNG_SIG +
            chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def layout(name="demo", layers=None):    return {
        "version": 2,
        "name": name,
        "canvas": {"w": 800, "h": 480, "bg": "#0B1118"},
        "layers": layers if layers is not None else [
            {"id": "s1", "type": "sensor", "sensor": "tc", "format": "%.1f °C",
             "x": 10, "y": 10, "w": 120, "h": 40, "font": 24},
        ],
    }


class SchemaTests(unittest.TestCase):
    def test_javascript_syntax(self):
        node = shutil.which("node")
        if not node:
            self.skipTest("node не установлен")
        subprocess.run([node, "--check", str(TOOLS / "hmi_designer" / "app.js")],
                       check=True, timeout=30)

    def test_upgrade_v1(self):
        old = {"version": 1, "canvas": {"w": 800, "h": 480},
               "layers": [{"id": "a", "type": "sensor", "sensor": "tc",
                           "format": "%.1f", "x": 1, "y": 2, "w": 30, "h": 30}]}
        new, changed = schema.upgrade_layout(old)
        self.assertTrue(changed)
        self.assertEqual(new["version"], 2)
        self.assertFalse(new["canvas"]["safe"])
        self.assertEqual(new["layers"][0]["text_opacity"], 100)
        self.assertEqual(old["version"], 1)  # исходник не мутируется

    def test_valid_layout(self):
        self.assertEqual(schema.errors_only(schema.validate_layout(layout())), [])

    def test_unknown_sensor_and_duplicate_id(self):
        bad = layout(layers=[
            {"id": "x", "type": "sensor", "sensor": "nope", "x": 0, "y": 0, "w": 10, "h": 10},
            {"id": "x", "type": "text", "text": "hi", "x": 0, "y": 0, "w": 10, "h": 10},
        ])
        codes = {i["code"] for i in schema.errors_only(schema.validate_layout(bad))}
        self.assertIn("sensor", codes)
        self.assertIn("id.dup", codes)

    def test_bad_asset_and_action(self):
        bad = layout(layers=[
            {"id": "i", "type": "image", "asset": "../evil.png", "x": 0, "y": 0, "w": 10, "h": 10},
            {"id": "b", "type": "button", "action": "nuke", "x": 0, "y": 0, "w": 10, "h": 10},
        ])
        codes = {i["code"] for i in schema.errors_only(schema.validate_layout(bad))}
        self.assertIn("asset", codes)
        self.assertIn("action", codes)

    def test_chart_series(self):
        good = layout(layers=[{
            "id": "c1", "type": "chart", "min": 0, "max": 150,
            "points": 60, "show_stages": True,
            "series": [
                {"sensor": "tc", "color": "#22D3EE", "label": "T куба"},
                {"sensor": "m", "color": "#F59E0B", "label": "Пар"},
            ],
            "x": 10, "y": 10, "w": 300, "h": 120,
        }])
        self.assertEqual(schema.errors_only(schema.validate_layout(good)), [])
        bad = layout(layers=[{
            "id": "c1", "type": "chart",
            "series": [{"sensor": "tc"}] * 5,
            "x": 10, "y": 10, "w": 300, "h": 120,
        }])
        codes = {i["code"] for i in schema.errors_only(schema.validate_layout(bad))}
        self.assertIn("series", codes)


class ServerTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = Path(tempfile.mkdtemp(prefix="hmi_designer_"))
        serve.LAYOUTS = cls.tmp / "layouts"
        serve.BACKUPS = cls.tmp / "backups"
        serve.APPARATUS = cls.tmp / "apparatus"
        serve.LIBRARY = cls.tmp / "library"
        serve.LAYOUTS.mkdir(parents=True)
        serve.APPARATUS.mkdir(parents=True)
        (serve.LIBRARY / "thumbs").mkdir(parents=True)
        (serve.LIBRARY / "parts" / "cat01").mkdir(parents=True)
        png = png_bytes()
        (serve.LIBRARY / "parts" / "cat01" / "part.png").write_bytes(png)
        (serve.LIBRARY / "thumbs" / "cat01__part.png").write_bytes(png)
        (serve.LIBRARY / "index.json").write_text(json.dumps({
            "version": 1,
            "categories": [{"id": "cat01", "name": "Тест", "count": 1}],
            "parts": [{"id": "cat01/part", "cat": "cat01",
                       "file": "parts/cat01/part.png",
                       "thumb": "thumbs/cat01__part.png",
                       "w": 2, "h": 2, "label": "Тест · 1"}],
        }, ensure_ascii=False), encoding="utf-8")
        cls.httpd = serve.create_server(0)
        cls.port = cls.httpd.server_address[1]
        cls.base = "http://127.0.0.1:%d" % cls.port
        cls.thread = threading.Thread(target=cls.httpd.serve_forever, daemon=True)
        cls.thread.start()

    @classmethod
    def tearDownClass(cls):
        cls.httpd.shutdown()
        cls.httpd.server_close()
        cls.thread.join(timeout=5)
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def req(self, path, body=None, ctype="application/json", origin=None, method=None):
        data = None
        if body is not None:
            data = json.dumps(body).encode("utf-8")
        r = urllib.request.Request(self.base + path, data=data, method=method)
        if data is not None:
            r.add_header("Content-Type", ctype)
        if origin:
            r.add_header("Origin", origin)
        try:
            with urllib.request.urlopen(r, timeout=10) as resp:
                raw = resp.read()
                if resp.headers.get("Content-Type", "").startswith("application/json"):
                    return resp.status, json.loads(raw)
                return resp.status, raw
        except urllib.error.HTTPError as e:
            raw = e.read()
            try:
                return e.code, json.loads(raw)
            except Exception:
                return e.code, raw

    def test_01_safe_child(self):
        with self.assertRaises(ValueError):
            serve.safe_child(serve.LAYOUTS, "../x")
        with self.assertRaises(ValueError):
            serve.safe_child(serve.LAYOUTS, "..\\x")
        self.assertEqual(serve.safe_child(serve.LAYOUTS, "ok").name, "ok")

    def test_02_save_load_and_backup(self):
        code, j = self.req("/api/save", {"name": "demo", "layout": layout(),
                                         "assets": []})
        self.assertEqual(code, 200, j)
        self.assertTrue(j["ok"])
        code, j = self.req("/api/layout?name=demo", method="GET")
        self.assertEqual(code, 200)
        self.assertEqual(j["layout"]["layers"][0]["id"], "s1")
        # второй save делает бэкап предыдущего
        code, _ = self.req("/api/save", {"name": "demo", "layout": layout(),
                                         "assets": []})
        self.assertEqual(code, 200)
        backups = list((serve.BACKUPS / "demo").glob("*.json"))
        self.assertGreaterEqual(len(backups), 1)

    def test_03_validation_rejected(self):
        bad = layout(layers=[{"id": "x", "type": "sensor", "sensor": "nope",
                              "x": 0, "y": 0, "w": 10, "h": 10}])
        code, j = self.req("/api/save", {"name": "bad", "layout": bad, "assets": []})
        self.assertEqual(code, 400)
        self.assertTrue(any(i["level"] == "error" for i in j["issues"]))
        code, j = self.req("/api/validate", {"layout": bad})
        self.assertEqual(code, 200)
        self.assertTrue(any(i["level"] == "error" for i in j["issues"]))

    def test_04_traversal(self):
        for name in ("..%2F..%2Fetc", "A%5CB", "%2e%2e"):
            code, _ = self.req("/api/layout?name=" + name, method="GET")
            self.assertEqual(code, 400, name)

    def test_05_csrf(self):
        code, _ = self.req("/api/save", {"name": "demo"}, ctype="text/plain")
        self.assertEqual(code, 415)
        code, _ = self.req("/api/save", {"name": "demo"},
                           origin="https://evil.example")
        self.assertEqual(code, 403)
        code, _ = self.req("/api/save", {"name": "demo"},
                           origin="http://127.0.0.1:%d" % self.port)
        self.assertNotEqual(code, 403)

    def test_06_index_merge(self):
        code, j = self.req("/api/save_index", {"modes": {"0": "demo"}})
        self.assertEqual(code, 200)
        self.assertIn("0", j["modes"])
        code, j = self.req("/api/save_index", {"modes": {"1": "demo"}})
        self.assertEqual(code, 200)
        self.assertIn("0", j["modes"])
        self.assertIn("1", j["modes"])
        code, j = self.req("/api/index", method="GET")
        self.assertEqual(code, 200)
        self.assertEqual(j["modes"].get("0"), "demo")

    def test_07_zip_roundtrip(self):
        self.req("/api/save", {"name": "zipme", "layout": layout("zipme"), "assets": []})
        code, raw = self.req("/api/zip?names=zipme", method="GET")
        self.assertEqual(code, 200)
        self.assertTrue(raw.startswith(b"PK"))
        code, j = self.req("/api/import_zip", {"b64": base64.b64encode(raw).decode()})
        self.assertEqual(code, 200, j)
        self.assertIn("zipme", j["imported"])

    def test_08_zip_rejects_traversal(self):
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, "w") as z:
            z.writestr("../evil/layout.json", "{}")
        code, j = self.req("/api/import_zip", {"b64": base64.b64encode(buf.getvalue()).decode()})
        self.assertEqual(code, 400)

    def test_09_export_missing_drive(self):
        code, j = self.req("/api/export_all", {"modes": {"0": "demo"}, "drive": "Q"})
        self.assertEqual(code, 400)
        self.assertIn("не найден", j["error"])

    def test_10_assets_roundtrip(self):
        png = png_bytes()
        lay = layout("withpic", layers=[
            {"id": "i1", "type": "image", "asset": "assets/pic.png",
             "x": 0, "y": 0, "w": 40, "h": 40},
        ])
        code, j = self.req("/api/save", {
            "name": "withpic", "layout": lay,
            "assets": [{"path": "assets/pic.png",
                        "b64": base64.b64encode(png).decode()}],
        })
        self.assertEqual(code, 200, j)
        code, j = self.req("/api/layout?name=withpic", method="GET")
        self.assertEqual(code, 200)
        self.assertEqual(len(j["assets"]), 1)
        self.assertEqual(base64.b64decode(j["assets"][0]["b64"]), png)
        code, raw = self.req("/api/zip?names=withpic", method="GET")
        self.assertEqual(code, 200)
        with zipfile.ZipFile(io.BytesIO(raw)) as z:
            self.assertIn("withpic/assets/pic.png", z.namelist())

    def test_11_parts_library(self):
        code, j = self.req("/api/parts", method="GET")
        self.assertEqual(code, 200)
        self.assertTrue(j["installed"])
        self.assertEqual(len(j["parts"]), 1)
        code, raw = self.req("/api/part?id=cat01%2Fpart&thumb=1", method="GET")
        self.assertEqual(code, 200)
        self.assertTrue(raw.startswith(serve.PNG_SIG))
        code, _ = self.req("/api/part?id=../evil", method="GET")
        self.assertEqual(code, 404)

    def test_12_apparatus_crud(self):
        doc = {
            "version": 1, "name": "demo_app",
            "canvas": {"w": 800, "h": 480, "bg": "transparent"},
            "parts": [{"id": "p1", "partId": "cat01/part",
                       "x": 10, "y": 20, "w": 100, "h": 100,
                       "rot": 0, "opacity": 100, "label": "Тест"}],
            "pipes": [],
        }
        code, j = self.req("/api/apparatus/save", {"name": "demo_app", "doc": doc})
        self.assertEqual(code, 200, j)
        code, j = self.req("/api/apparatus?name=demo_app", method="GET")
        self.assertEqual(code, 200)
        self.assertEqual(j["doc"]["parts"][0]["id"], "p1")
        code, j = self.req("/api/apparatus", method="GET")
        self.assertEqual(code, 200)
        self.assertEqual(j["items"][0]["name"], "demo_app")
        code, j = self.req("/api/apparatus/delete", {"name": "demo_app"})
        self.assertEqual(code, 200)
        code, _ = self.req("/api/apparatus?name=demo_app", method="GET")
        self.assertEqual(code, 404)

    def test_13_apparatus_rejects_bad_doc(self):
        code, j = self.req("/api/apparatus/save", {
            "name": "bad_app", "doc": {"parts": "nope"},
        })
        self.assertEqual(code, 400)
        self.assertTrue(j.get("issues"))


class LayoutNameLimitTest(unittest.TestCase):
    """Имя схемы должно открываться на панели (прошивка: 31 символ)."""

    def test_names_fit_panel_limit(self):
        js = (TOOLS / "hmi_designer" / "app.js").read_text(encoding="utf-8")
        fw = (TOOLS.parent / "firmware_hmi_project/main/ui/ui_custom_layout.c").read_text(encoding="utf-8")
        self.assertIn("31, name);", fw)
        self.assertIn("const PROJECT_MAX = 23;", js)
        keys = re.findall(r"key: '([a-z]+)'", js)
        longest = max(len(k) for k in keys)
        self.assertLessEqual(23 + 1 + longest, 31)
        self.assertIsNotNone(serve.NAME_RE.fullmatch("a" * 31))
        self.assertIsNone(serve.NAME_RE.fullmatch("a" * 32))


if __name__ == "__main__":
    unittest.main()
