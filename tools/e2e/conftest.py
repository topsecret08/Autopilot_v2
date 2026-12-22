"""PWA end-to-end fixture: static LittleFS + mocked device API.

Тесты не требуют платы: HTTP-сервер отдаёт реальные файлы `littlefs/`,
а все `/api/*` перехватываются Playwright и отвечают детерминированным JSON.
"""

from __future__ import annotations

import http.server
import json
import threading
from pathlib import Path

import pytest
from playwright.sync_api import sync_playwright

ROOT = Path(__file__).resolve().parents[2]
WEB_DIR = ROOT / "littlefs"

DEFAULT_STATE = {
    "type": 1,
    "stage": 4,
    "cube": 78.5,
    "col": 55.2,
    "power": 42.0,
    "power_auto": 42.0,
    "power_manual": 0,
    "heads": 120,
    "body": 640,
    "tails": 0,
    "pressure": 0.0,
    "vacuum": 0,
    "running": 1,
    "paused": 0,
    "elapsed": 600,
    "safety": 1,
    "estop": 0,
    "overflow_latched": 0,
    "estop_healthy": 1,
    "service": 0,
    "level_required_fault": 0,
    "slope0": 0.1,
    "rising0": 1,
    "mode": "distill",
    "ctrl_mode": 0,
    "out_dev": 0,
    "regulator": 0,
    "regulator_name": "none",
    "regulator_ready": 1,
    "regulator_gpio": -1,
    "pwm_freq_hz": 0,
    "pwm_resolution": 0,
    "pwm_inverted": 0,
    "analog_range": 0,
    "analog_min_pct": 0,
    "analog_max_pct": 100,
    "ssvr_power_sqrt": 0,
    "regulator_error": "",
}

DEFAULT_PARAMS = [
    {"id": "t_fix", "label": "T фиксации", "unit": "°C", "value": 78.5,
     "min": 0, "max": 150, "step": 0.01, "decimals": 2,
     "editable": 1, "editable_running": 1},
    {"id": "hysteresis", "label": "Гистерезис", "unit": "°C", "value": 1.25,
     "min": 0, "max": 20, "step": 0.01, "decimals": 2,
     "editable": 1, "editable_running": 1},
    {"id": "reflux", "label": "Флегмовое число", "unit": ":1", "value": 2.3,
     "min": 0, "max": 10, "step": 0.1, "decimals": 1,
     "editable": 1, "editable_running": 1},
    {"id": "decrement", "label": "Декремент", "unit": "%", "value": 12,
     "min": 0, "max": 100, "step": 1, "decimals": 0,
     "editable": 1, "editable_running": 1},
]

DEFAULT_STORAGE_STATUS = {
    "storage_owner": "hmi_tf",
    "storage_migrated_to_hmi": True,
    "controller_sd_ready": False,
    "controller_db_ready": False,
    "controller_verify_db_ready": False,
    "source_of_truth": "hmi_tf",
    "capabilities": {
        "controller_local_sd": False,
        "controller_db": False,
        "controller_verify_db": False,
        "hmi_tf_owner": True,
        "hmi_can_control": True,
        "hmi_data_service": "available",
        "hmi_data_service_transport": "wifi",
        "bulk_transfer": "available",
    },
    "data_service": {
        "owner": "hmi_tf",
        "transport": "wifi",
        "status": "available",
        "reason": "",
        "base_url": "http://192.168.1.51:8080",
        "auth": {"type": "none", "required": False},
        "hmi_capabilities": {
            "probed": True,
            "version": 2,
            "status": "available",
            "hmi_sd_ready": True,
            "file_read": True,
            "file_write": False,
            "manifest": True,
            "logs": True,
            "db_export": True,
            "db_backup": False,
            "bulk_transfer": True,
            "bulk_import": False,
            "write_enabled": False,
            "free_kb": 3145728,
            "total_kb": 31373312,
            "truncated": False,
            "probed_at_ms": 1,
            "age_ms": 1200,
        },
        "version": 1,
    },
}


class _Handler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=str(WEB_DIR), **kwargs)

    def do_GET(self):  # noqa: N802 (stdlib API)
        path = self.path.split("?", 1)[0]
        target = WEB_DIR / path.lstrip("/")
        if path not in ("/", "") and not target.exists():
            self.path = "/index.html"  # SPA fallback
        return super().do_GET()

    def log_message(self, *_args):
        pass


@pytest.fixture(scope="session")
def base_url():
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), _Handler)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    try:
        yield f"http://127.0.0.1:{server.server_address[1]}"
    finally:
        server.shutdown()
        thread.join(timeout=5)


@pytest.fixture()
def browser():
    with sync_playwright() as p:
        b = p.chromium.launch()
        try:
            yield b
        finally:
            b.close()


@pytest.fixture()
def context(browser):
    ctx = browser.new_context()
    try:
        yield ctx
    finally:
        ctx.close()


@pytest.fixture()
def api_requests():
    return []


@pytest.fixture()
def make_page(browser, base_url, api_requests):
    """Создаёт страницу с перехваченным API.

    `overrides` позволяет подменить отдельные поля `/api/state`,
    `storage_status` — ответ `/api/storage/status`.
    """

    contexts = []

    def factory(state_overrides=None, storage_status=None,
                wifi_state="connected", api_offline=False):
        """Создаёт страницу.

        `api_offline=True` имитирует недоступность контроллера: `/api/state`
        отвечает 503, как при потере Wi-Fi.
        """
        state = dict(DEFAULT_STATE)
        if state_overrides:
            state.update(state_overrides)
        storage = dict(DEFAULT_STORAGE_STATUS)
        if storage_status:
            storage.update(storage_status)

        context = browser.new_context(service_workers="block")
        page = context.new_page()
        page.add_init_script("""
            (() => {
              class MockWebSocket {
                static CONNECTING = 0;
                static OPEN = 1;
                static CLOSING = 2;
                static CLOSED = 3;
                constructor(url) {
                  this.url = url;
                  this.readyState = MockWebSocket.CONNECTING;
                  window.__autopilotMockWs = this;
                  Promise.resolve().then(() => {
                    if (this.readyState !== MockWebSocket.CONNECTING) return;
                    this.readyState = MockWebSocket.OPEN;
                    if (typeof this.onopen === "function") this.onopen({ type: "open" });
                  });
                }
                send(data) { this.lastSent = data; }
                close() {
                  this.readyState = MockWebSocket.CLOSED;
                  if (typeof this.onclose === "function") this.onclose({ type: "close" });
                }
              }
              window.WebSocket = MockWebSocket;
            })();
        """)

        def handle(route, request):
            path = request.url.split("://", 1)[1].split("/", 1)[1]
            path = "/" + path.split("?", 1)[0]
            api_requests.append(
                {
                    "path": path,
                    "method": request.method,
                    "headers": request.headers,
                    "body": request.post_data,
                }
            )

            if api_offline and path == "/api/state":
                route.fulfill(status=503, content_type="application/json",
                              body="{\"error\":\"offline\"}")
                return

            payload = {}
            if path == "/api/state":
                payload = state
            elif path == "/api/health":
                payload = {
                    "level": "ok",
                    "version": "V1.0.1",
                    "free_heap": 140000,
                    "uptime_s": 600,
                }
            elif path == "/api/storage/status":
                payload = storage
            elif path == "/api/wifi/status":
                connected = wifi_state == "connected"
                payload = {
                    "state": wifi_state,
                    "connected": connected,
                    "ip": "192.168.1.50" if connected else "",
                    "ssid": "Old-Net" if connected else "",
                    "ap_ssid": "Autopilot-Setup", "version": "V1.0.1",
                }
            elif path == "/api/wifi/scan" and request.method == "POST":
                payload = {"status": "ok", "scanning": True}
            elif path == "/api/wifi/scan":
                payload = {
                    "scanning": False, "count": 2,
                    "networks": [
                        {"ssid": "Home-2.4", "rssi": -55,
                         "channel": 6, "auth": 3},
                        {"ssid": "Guest", "rssi": -78,
                         "channel": 1, "auth": 0},
                    ],
                }
            elif path == "/api/wifi":
                payload = {"status": "ok", "applied": True,
                           "reboot_required": False, "state": "connecting"}
            elif path == "/api/param":
                payload = {"running": 0, "params": DEFAULT_PARAMS}
            elif path == "/api/profiles":
                payload = []
            elif path == "/api/events":
                payload = []
            elif path == "/api/selection/state":
                payload = {"mode": 0, "algorithm": 0, "stage": 0, "countdown": 0}
            elif path == "/api/i18n":
                payload = {"lang": "ru"}
            elif path == "/api/hardware":
                payload = {
                    "onewire_count": 4,
                    "temp": {"cube": 0, "column": 1, "jacket": 2, "tank": 3},
                    "temp_backup": {"cube": -1, "column": -1, "jacket": -1,
                                    "tank": -1, "tsa": -1},
                    "temp_ntc": {"cube": -1, "column": -1, "jacket": -1,
                                 "tank": -1, "tsa": -1},
                    "temp_ntc_backup": {"cube": -1, "column": -1, "jacket": -1,
                                        "tank": -1, "tsa": -1},
                    "temp_src": {"cube": 1, "column": 1, "jacket": 1,
                                 "tank": 1, "tsa": 1},
                    "ntc_devices": 2,
                    "ntc_online": 1,
                    "temp_redundancy": {
                        "cube": {"active": "primary", "active_source": "none",
                                 "active_index": -1, "bias": 0, "bias_valid": False}
                    },
                    "devices": {"pressure": 1, "vacuum": 0, "flow": 1,
                                "level": 0, "scale": 0, "reflux": 1,
                                "cooling": 1, "water_valve": 1,
                                "vacuum_pump": 0, "stirrer": 1,
                                "doser": 1, "valves": 1},
                    "modes": [
                        {"id": "distill", "ready": 1, "reason": ""},
                        {"id": "rectify", "ready": 1, "reason": ""},
                        {"id": "vacuum", "ready": 0, "reason": "нужен датчик вакуума"},
                    ],
                }
            elif path == "/api/ntc":
                payload = {
                    "channels": 8, "devices": 2, "r25": 10000, "beta": 3950,
                    "present": [1, 0, 0, 0, 0, 0, 0, 0],
                    "c": [24.5, None, None, None, None, None, None, None],
                }
            elif path == "/api/preflight":
                payload = {
                    "ok": True, "ready": True,
                    "checks": {
                        "cube_sensor": True, "column_sensor": True,
                        "scale": True, "zmpt": True, "estop_clear": True,
                        "sd": False, "sd_migrated_to_hmi": True,
                        "running": bool(state["running"]),
                    },
                    "storage": {
                        "owner": "hmi_tf", "migrated_to_hmi": True,
                        "controller_local_sd": False,
                        "reason": "storage_migrated_to_hmi",
                    },
                    "warnings": 0,
                }
            elif path == "/api/history/processes":
                payload = [
                    {"id": 1, "started_ms": 1733000000000,
                     "duration_sec": 7200, "heads_ml": 120,
                     "body_ml": 640, "tails_ml": 80, "rating": 4,
                     "recipe_id": "sugar"},
                    {"id": 2, "started_ms": 1733100000000,
                     "duration_sec": 6900, "heads_ml": 110,
                     "body_ml": 700, "tails_ml": 60, "rating": 5,
                     "recipe_id": "sugar"},
                ]
            elif path == "/api/run/report":
                payload = {"quality": 82, "loss_pct": 2.5,
                           "recommendations": []}
            elif path == "/api/alerts":
                payload = []
            elif path in ("/api/calib/scale/tare", "/api/calib/scale/start"):
                payload = {"ok": True}
            elif path == "/api/calib/scale/points":
                payload = {"points": []}
            elif path in ("/api/calib/scale/points/add",
                          "/api/calib/scale/points/clear",
                          "/api/calib/scale/points/apply"):
                payload = {"ok": True}
            elif path == "/api/overflow/reset":
                payload = {"overflow_latched": False}
            elif path in ("/api/start", "/api/stop", "/api/pause", "/api/safety",
                          "/api/power", "/api/control", "/api/beer"):
                payload = {"ok": True}

            route.fulfill(
                status=200,
                content_type="application/json",
                body=json.dumps(payload),
            )

        page.route("**/api/**", handle)
        contexts.append(context)
        return page

    try:
        yield factory
    finally:
        for context in contexts:
            context.close()
