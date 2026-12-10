"""Точка входа конфигуратора Automatika для сборки в .exe (PyInstaller)."""

import json
import os
import sys
import tempfile
import urllib.request
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))


def _self_test() -> int:
    """Проверка упакованных ресурсов и локальных серверов без окна."""
    from tools.configurator import embed

    result = {"ok": False, "webview": embed.webview_error() or "ok", "parts": {}}
    try:
        lua_dir = embed.app_root() / "tools" / "lua_block_editor"
        server, url = embed.start_static_server(lua_dir)
        with urllib.request.urlopen(url, timeout=10) as resp:
            result["parts"]["lua"] = resp.status
        server.shutdown()
    except Exception as exc:  # noqa: BLE001
        result["parts"]["lua"] = "error: %s" % exc

    try:
        server, url = embed.start_designer_server()
        with urllib.request.urlopen(url, timeout=20) as resp:
            result["parts"]["designer"] = resp.status
        with urllib.request.urlopen(url + "app.js", timeout=10) as resp:
            result["parts"]["designer_js"] = resp.status
        server.shutdown()
    except Exception as exc:  # noqa: BLE001
        result["parts"]["designer"] = "error: %s" % exc

    result["ok"] = all(v == 200 for v in result["parts"].values())
    target = Path(os.environ.get("AUTOMATIKA_SMOKE_OUT",
                                 Path(tempfile.gettempdir()) / "automatika_smoke.json"))
    target.write_text(json.dumps(result, ensure_ascii=False, indent=1), encoding="utf-8")
    return 0 if result["ok"] else 1


if __name__ == "__main__":
    if "--self-test" in sys.argv:
        raise SystemExit(_self_test())
    from tools.configurator.gui import run  # noqa: E402

    raise SystemExit(run())
