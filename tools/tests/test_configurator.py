from __future__ import annotations

import http.server
import json
import tempfile
import threading
import unittest
from pathlib import Path

from tools.configurator import core, storage, store


class _OtaHandler(http.server.BaseHTTPRequestHandler):
    body = b""
    running = 0
    health_version = "V1.0.1"
    health_calls = 0

    def _json(self, payload, status=200):
        data = json.dumps(payload).encode()
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):  # noqa: N802
        if self.path.startswith("/api/state"):
            return self._json({"running": _OtaHandler.running})
        if self.path.startswith("/api/health"):
            _OtaHandler.health_calls += 1
            version = _OtaHandler.health_version
            if _OtaHandler.health_calls > 1:
                version = "V0.8.1"
            return self._json({"version": version})
        if self.path.startswith("/api/storage/status"):
            return self._json({
                "storage_owner": "hmi_tf",
                "storage_migrated_to_hmi": True,
                "capabilities": {
                    "hmi_tf_owner": True,
                    "hmi_data_service": "available",
                    "hmi_data_service_transport": "wifi",
                    "bulk_transfer": "available",
                },
                "data_service": {
                    "status": "available", "reason": "", "transport": "wifi",
                    "base_url": "http://hmi:8080",
                    "auth": {"type": "bearer", "required": True},
                },
            })
        return self._json({"error": "not found"}, 404)

    def do_POST(self):  # noqa: N802
        length = int(self.headers.get("Content-Length", "0"))
        _OtaHandler.body = self.rfile.read(length)
        return self._json({"status": "ok", "reboot": True})

    def log_message(self, *_args):
        pass


class TestConfigurator(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0),
                                                     _OtaHandler)
        cls.port = cls.server.server_address[1]
        cls.thread = threading.Thread(target=cls.server.serve_forever,
                                      daemon=True)
        cls.thread.start()
        cls.host = f"127.0.0.1:{cls.port}"

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()
        cls.thread.join(timeout=5)

    def setUp(self):
        _OtaHandler.body = b""
        _OtaHandler.running = 0
        _OtaHandler.health_calls = 0
        _OtaHandler.health_version = "V1.0.1"

    def test_upload_streams_and_reports_progress(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "fw.bin"
            path.write_bytes(b"A" * (256 * 1024))
            progress = []
            client = core.DeviceClient(self.host)

            result = client.upload_firmware(
                path, progress=lambda sent, total: progress.append((sent, total)))

            self.assertEqual(result.size, path.stat().st_size)
            self.assertEqual(_OtaHandler.body, path.read_bytes())
            self.assertEqual(result.status, 200)
            self.assertEqual(progress[-1][0], progress[-1][1])
            self.assertEqual(progress[-1][1], path.stat().st_size)

    def test_upload_refuses_running_process(self):
        _OtaHandler.running = 1
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "fw.bin"
            path.write_bytes(b"x")
            client = core.DeviceClient(self.host)
            with self.assertRaises(core.DeviceError):
                client.upload_firmware(path)

    def test_upload_cancel(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "fw.bin"
            path.write_bytes(b"B" * (512 * 1024))
            cancel = threading.Event()

            def progress(_sent, _total):
                cancel.set()

            client = core.DeviceClient(self.host)
            with self.assertRaises(core.UploadCancelled):
                client.upload_firmware(path, progress=progress, cancel=cancel)

    def test_upload_size_limit(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "fw.bin"
            with path.open("wb") as handle:
                handle.seek(core.MAX_OTA_BYTES)
                handle.write(b"x")
            client = core.DeviceClient(self.host)
            with self.assertRaises(core.DeviceError):
                client.upload_firmware(path, require_idle=False)

    def test_wait_for_reboot(self):
        client = core.DeviceClient(self.host)
        health = client.wait_for_reboot("V1.0.1", timeout=3,
                                        interval=0.01)
        self.assertNotEqual(health["version"], "V1.0.1")

    def test_storage_status_capabilities(self):
        client = core.DeviceClient(self.host)
        info = storage.parse_storage_status(client.storage_status())
        self.assertTrue(info["migrated"])
        self.assertTrue(info["bulk_available"])
        self.assertEqual(info["transport"], "wifi")
        self.assertTrue(info["auth"]["required"])
        self.assertIn("HMI TF", storage.storage_summary(info))

        degraded = storage.parse_storage_status({
            "storage_migrated_to_hmi": True,
            "capabilities": {"bulk_transfer": "unavailable"},
            "data_service": {"status": "unavailable", "reason": "not_configured"},
        })
        self.assertFalse(degraded["bulk_available"])
        self.assertIn("not_configured", storage.storage_summary(degraded))

        stale = storage.parse_storage_status({
            "storage_owner": "controller_local",
            "storage_migrated_to_hmi": False,
        })
        summary = storage.storage_summary(stale)
        self.assertNotIn("Локальные SD/БД контроллера", summary)
        self.assertIn("controller_local · ожидается HMI TF", summary)

    def test_lua_and_hmi_editors_are_registered_in_navigation(self):
        source = (Path(__file__).resolve().parents[1] /
                  "configurator" / "gui.py").read_text(encoding="utf-8")

        meta_start = source.index("PAGE_META = {")
        meta_end = source.index("\\n    }", meta_start)
        meta = source[meta_start:meta_end]
        self.assertIn('"lua":', meta)
        self.assertIn('"designer":', meta)

        sidebar_start = source.index("def _build_sidebar(")
        sidebar_end = source.index("def _build_topbar(", sidebar_start)
        sidebar = source[sidebar_start:sidebar_end]
        self.assertIn('("lua", "Lua-скрипты", "code")', sidebar)
        self.assertIn('("designer", "Экраны HMI", "monitor")', sidebar)

        pages_start = source.index("def _build_pages(")
        pages_end = source.index("def show_page(", pages_start)
        pages = source[pages_start:pages_end]
        self.assertIn('("lua", self._build_lua_page)', pages)
        self.assertIn('("designer", self._build_designer_page)', pages)

    def test_editor_pages_lazy_start_their_local_servers(self):
        source = (Path(__file__).resolve().parents[1] /
                  "configurator" / "gui.py").read_text(encoding="utf-8")

        show_start = source.index("def show_page(")
        show_end = source.index("# ------------------------------------------------------------------", show_start)
        show = source[show_start:show_end]
        self.assertIn('if name in ("lua", "designer"):', show)
        self.assertIn("self._open_tool_page(name)", show)

        open_start = source.index("def _open_tool_page(")
        open_end = source.index("@staticmethod", open_start)
        opener = source[open_start:open_end]
        self.assertIn("embed.start_static_server(directory)", opener)
        self.assertIn("embed.start_designer_server()", opener)
        self.assertIn("self.lua_panel.open(self._lua_url)", opener)
        self.assertIn("self.designer_panel.open(self._designer_url)", opener)

    def test_embedded_editor_error_is_rendered_in_its_own_page(self):
        source = (Path(__file__).resolve().parents[1] /
                  "configurator" / "gui.py").read_text(encoding="utf-8")
        builder_start = source.index("def _build_tool_page(")
        builder_end = source.index("def _tool_error(", builder_start)
        builder = source[builder_start:builder_end]
        self.assertIn("self._tool_frames[name] = page", builder)

        error_start = source.index("def _tool_error(")
        error_end = source.index("def _build_lua_page(", error_start)
        error = source[error_start:error_end]
        self.assertIn("self._tool_frames.get(name)", error)
        self.assertIn("WebView2", error)

    def test_store_roundtrip(self):
        with tempfile.TemporaryDirectory() as tmp:
            old_dir, old_path = store.CONFIG_DIR, store.CONFIG_PATH
            store.CONFIG_DIR = Path(tmp)
            store.CONFIG_PATH = Path(tmp) / "configurator.json"
            try:
                store.remember("192.168.1.10")
                data = store.load()
                self.assertEqual(data["last"]["host"], "192.168.1.10")
                self.assertNotIn("api_key", data["devices"][0])
            finally:
                store.CONFIG_DIR, store.CONFIG_PATH = old_dir, old_path


if __name__ == "__main__":
    unittest.main()
