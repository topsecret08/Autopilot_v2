#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Р›РѕРєР°Р»СЊРЅС‹Р№ СЃРµСЂРІРµСЂ РєРѕРЅСЃС‚СЂСѓРєС‚РѕСЂР° СЌРєСЂР°РЅРѕРІ HMI.

    python tools/hmi_designer/serve.py [--port 8765] [--no-browser]

РћС‚РєСЂС‹РІР°РµС‚ http://127.0.0.1:8765/ Рё СѓРјРµРµС‚:
  GET  /api/layouts              вЂ” СЃРїРёСЃРѕРє СЃС…РµРј РІ sdcard_src/layouts/
  GET  /api/layout?name=<РёРјСЏ>    вЂ” layout.json + РєР°СЂС‚РёРЅРєРё (base64)
  POST /api/save                 вЂ” Р·Р°РїРёСЃР°С‚СЊ СЃС…РµРјСѓ Рё assets/ РІ sdcard_src/layouts/<РёРјСЏ>/
  POST /api/export               вЂ” СЃРєРѕРїРёСЂРѕРІР°С‚СЊ СЃС…РµРјСѓ РЅР° СЃРјРѕРЅС‚РёСЂРѕРІР°РЅРЅСѓСЋ SD (<РґРёСЃРє>:\\layouts\\<РёРјСЏ>)
"""

import argparse
import base64
import json
import os
import re
import shutil
import sys
import threading
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlparse, parse_qs

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
LAYOUTS = ROOT / "sdcard_src" / "layouts"

NAME_RE = re.compile(r"^[a-z0-9_-]{1,32}$")
ASSET_RE = re.compile(r"^assets/[A-Za-z0-9_-]{1,48}\.png$")
MAX_LAYOUT = 1 * 1024 * 1024
MAX_ASSET = 4 * 1024 * 1024
MAX_TOTAL = 32 * 1024 * 1024
PNG_SIG = b"\x89PNG\r\n\x1a\n"


def safe_child(base: Path, rel: str) -> Path:
    """Join one path component under `base` and prove it stays inside.

    CodeQL py/path-injection: HTTP input must never escape the layouts folder
    (or the destination layouts folder on export). os.path.basename removes
    separators/traversal; resolve()+parent check is the containment barrier.
    """
    base_r = base.resolve()
    leaf = os.path.basename(str(rel or ""))
    if not leaf or leaf in (".", ".."):
        raise ValueError("empty path")
    p = (base_r / leaf).resolve()
    if p.parent != base_r:
        raise ValueError("path escapes " + str(base_r))
    return p



def send(handler, code, obj):
    body = json.dumps(obj, ensure_ascii=False).encode("utf-8")
    handler.send_response(code)
    handler.send_header("Content-Type", "application/json; charset=utf-8")
    handler.send_header("Content-Length", str(len(body)))
    handler.end_headers()
    handler.wfile.write(body)


class Handler(BaseHTTPRequestHandler):
    server_version = "HMIDesigner/1.0"

    def log_message(self, fmt, *args):
        sys.stderr.write("  %s\n" % (fmt % args))

    # ---------- static ----------
    def do_GET(self):
        u = urlparse(self.path)
        if u.path in ("/", "/index.html"):
            return self.static("index.html", "text/html; charset=utf-8")
        if u.path == "/app.js":
            return self.static("app.js", "application/javascript; charset=utf-8")
        if u.path == "/style.css":
            return self.static("style.css", "text/css; charset=utf-8")
        if u.path == "/api/layouts":
            return self.api_layouts()
        if u.path == "/api/screens":
            return self.api_screens()
        if u.path == "/api/layout":
            return self.api_layout(parse_qs(u.query))
        send(self, 404, {"error": "not found"})

    def static(self, name, ctype):
        p = HERE / name
        if not p.is_file():
            send(self, 404, {"error": "missing " + name})
            return
        data = p.read_bytes()
        self.send_response(200)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    # ---------- api ----------
    def api_layouts(self):
        items = []
        if LAYOUTS.is_dir():
            for d in sorted(LAYOUTS.iterdir()):
                if d.is_dir() and (d / "layout.json").is_file():
                    items.append(d.name)
        send(self, 200, {"layouts": items})

    def api_screens(self):
        items = []
        p = ROOT / "firmware_hmi_project" / "main" / "ui" / "ui_generated.c"
        try:
            txt = p.read_text(encoding="utf-8")
            m = re.search(r's_titles\[\]\s*=\s*\{(.*?)\n\};', txt, re.S)
            if m:
                for title, idname in re.findall(
                        r'"((?:[^"\\]|\\.)*)"\s*,\s*/\*\s*([A-Za-z0-9_]+)\s*\*/',
                        m.group(1)):
                    items.append({"title": title.replace('\\"', '"'),
                                  "idname": idname})
        except Exception as e:
            return send(self, 500, {"error": "ui_generated.c: " + str(e)})
        send(self, 200, {"screens": items})

    def api_layout(self, q):
        name = (q.get("name") or [""])[0]
        if not NAME_RE.fullmatch(name):
            return send(self, 400, {"error": "bad name"})
        try:
            d = safe_child(LAYOUTS, name)
        except ValueError:
            return send(self, 400, {"error": "bad name"})
        lf = d / "layout.json"
        if not lf.is_file():
            return send(self, 404, {"error": "layout not found"})
        try:
            layout = json.loads(lf.read_text(encoding="utf-8"))
        except Exception as e:
            return send(self, 500, {"error": "layout.json: " + str(e)})
        assets = []
        ad = d / "assets"
        if ad.is_dir():
            for f in sorted(ad.glob("*.png")):
                assets.append({"name": f.name,
                               "b64": base64.b64encode(f.read_bytes()).decode("ascii")})
        send(self, 200, {"layout": layout, "assets": assets})

    def do_POST(self):
        u = urlparse(self.path)
        if u.path == "/api/save":
            return self.api_save()
        if u.path == "/api/export":
            return self.api_export()
        if u.path == "/api/delete":
            return self.api_delete()
        if u.path == "/api/save_index":
            return self.api_save_index()
        send(self, 404, {"error": "not found"})

    def read_json(self):
        n = int(self.headers.get("Content-Length") or 0)
        if n <= 0 or n > MAX_TOTAL + MAX_LAYOUT:
            raise ValueError("bad body size")
        return json.loads(self.rfile.read(n).decode("utf-8"))

    def api_save(self):
        try:
            body = self.read_json()
            name = str(body.get("name") or "")
            if not NAME_RE.fullmatch(name):
                return send(self, 400, {"error": "РёРјСЏ: Р»Р°С‚РёРЅРёС†Р°/С†РёС„СЂС‹/_/-, РґРѕ 32 СЃРёРјРІРѕР»РѕРІ"})
            layout = body.get("layout")
            if not isinstance(layout, dict):
                return send(self, 400, {"error": "layout must be an object"})

            raw = json.dumps(layout, ensure_ascii=False, indent=2).encode("utf-8")
            if len(raw) > MAX_LAYOUT:
                return send(self, 400, {"error": "layout.json Р±РѕР»СЊС€Рµ 1 РњР‘"})

            assets = body.get("assets") or []
            if not isinstance(assets, list):
                return send(self, 400, {"error": "assets must be a list"})

            total = 0
            decoded = []
            for a in assets:
                path = str(a.get("path") or "")
                if not ASSET_RE.fullmatch(path):
                    return send(self, 400, {"error": "asset path: assets/<РёРјСЏ>.png"})
                try:
                    data = base64.b64decode(a.get("b64") or "", validate=True)
                except Exception:
                    return send(self, 400, {"error": "asset base64: " + path})
                if not data.startswith(PNG_SIG):
                    return send(self, 400, {"error": "asset is not PNG: " + path})
                if len(data) > MAX_ASSET:
                    return send(self, 400, {"error": "asset > 4 РњР‘: " + path})
                total += len(data)
                if total > MAX_TOTAL:
                    return send(self, 400, {"error": "assets > 32 РњР‘"})
                decoded.append((path, data))

            d = safe_child(LAYOUTS, name)
            (d / "assets").mkdir(parents=True, exist_ok=True)
            (d / "layout.json").write_bytes(raw)
            for path, data in decoded:
                safe_child(d / "assets", path).write_bytes(data)
            # СѓРґР°Р»РёС‚СЊ РЅРµРёСЃРїРѕР»СЊР·СѓРµРјС‹Рµ png, С‡С‚РѕР±С‹ РїР°РїРєР° РЅРµ РїСѓС…Р»Р°
            keep = {Path(p).name for p, _ in decoded}
            for f in (d / "assets").glob("*.png"):
                if f.name not in keep:
                    f.unlink()
            send(self, 200, {"ok": True, "dir": str(d.relative_to(ROOT)).replace("\\", "/")})
        except ValueError as e:
            send(self, 400, {"error": str(e)})
        except Exception as e:
            send(self, 500, {"error": str(e)})

    def api_save_index(self):
        try:
            body = self.read_json()
            modes = body.get("modes") or {}
            clean = {}
            if isinstance(modes, dict):
                for k, v in modes.items():
                    ks = str(k)
                    name = str(v or "")
                    if ks.isdigit() and NAME_RE.fullmatch(name):
                        clean[ks] = name
            LAYOUTS.mkdir(parents=True, exist_ok=True)
            (LAYOUTS / "index.json").write_text(
                json.dumps({"version": 1, "modes": clean},
                           ensure_ascii=False, indent=2),
                encoding="utf-8")
            send(self, 200, {"ok": True, "modes": clean})
        except ValueError as e:
            send(self, 400, {"error": str(e)})
        except Exception as e:
            send(self, 500, {"error": str(e)})

    def api_delete(self):
        try:
            body = self.read_json()
            name = str(body.get("name") or "")
            if not NAME_RE.fullmatch(name):
                return send(self, 400, {"error": "bad name"})
            d = safe_child(LAYOUTS, name)
            if not d.is_dir():
                return send(self, 404, {"error": "layout not found"})
            shutil.rmtree(d)
            send(self, 200, {"ok": True})
        except ValueError as e:
            send(self, 400, {"error": str(e)})
        except Exception as e:
            send(self, 500, {"error": str(e)})

    def api_export(self):
        try:
            body = self.read_json()
            name = str(body.get("name") or "")
            drive = str(body.get("drive") or "").replace(":", "").strip().upper()
            if not NAME_RE.fullmatch(name):
                return send(self, 400, {"error": "bad name"})
            if not re.match(r"^[A-Z]$", drive):
                return send(self, 400, {"error": "Р±СѓРєРІР° РґРёСЃРєР°: AвЂ¦Z"})
            src = safe_child(LAYOUTS, name)
            if not (src / "layout.json").is_file():
                return send(self, 404, {"error": "СЃРЅР°С‡Р°Р»Р° СЃРѕС…СЂР°РЅРёС‚Рµ СЃС…РµРјСѓ"})
            dst_root = Path(drive + ":\\")
            if not dst_root.exists():
                return send(self, 400, {"error": "РґРёСЃРє " + drive + ": РЅРµ РЅР°Р№РґРµРЅ"})
            dst = safe_child(dst_root / "layouts", name)
            if dst.exists():
                shutil.rmtree(dst)
            shutil.copytree(src, dst)
            send(self, 200, {"ok": True, "path": str(dst)})
        except ValueError as e:
            send(self, 400, {"error": str(e)})
        except Exception as e:
            send(self, 500, {"error": str(e)})


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--no-browser", action="store_true")
    args = ap.parse_args()

    LAYOUTS.mkdir(parents=True, exist_ok=True)
    url = "http://127.0.0.1:%d/" % args.port
    httpd = ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    print("HMI designer: %s" % url)
    print("layouts:      %s" % LAYOUTS)
    if not args.no_browser:
        threading.Timer(0.6, lambda: webbrowser.open(url)).start()
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        print("\nstop")


if __name__ == "__main__":
    main()

