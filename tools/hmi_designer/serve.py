#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Локальный сервер конструктора экранов HMI.

    python tools/hmi_designer/serve.py [--port 8765] [--no-browser]

Открывает http://127.0.0.1:8765/ и умеет:
  GET  /api/layouts              — список схем в sdcard_src/layouts/
  GET  /api/index                — index.json (режим → схема)
  GET  /api/layout?name=<имя>    — layout.json + картинки (base64)
  POST /api/save                 — записать схему и assets/ (атомарно, с бэкапом)
  POST /api/validate             — проверить схему без записи
  POST /api/export               — скопировать схему на SD
  POST /api/export_all           — скопировать все режимы + index.json на SD
  GET  /api/zip?names=a,b        — скачать схемы одним ZIP
  POST /api/import_zip           — импортировать ZIP (base64)
  POST /api/delete               — удалить схему (сначала бэкап)
  POST /api/save_index           — обновить index.json (слиянием)
  GET  /api/parts                — библиотека деталей аппарата
  GET  /api/part?id=&thumb=1     — PNG детали/миниатюра
  GET  /api/apparatus            — список аппаратов (или ?name=)
  POST /api/apparatus/save       — сохранить аппарат
  POST /api/apparatus/delete     — удалить аппарат
  POST /api/parts_import         — импортировать детали из --parts-source

Сервер слушает только 127.0.0.1, POST принимает только application/json и
локальный Origin — этого достаточно против CSRF из браузера.
"""

from __future__ import annotations

import argparse
import base64
import io
import json
import os
import re
import secrets
import shutil
import sys
import threading
import time
import webbrowser
import zipfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, quote, urlparse

import schema
try:
    import import_parts
except Exception:  # pragma: no cover - Pillow может отсутствовать
    import_parts = None

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
LAYOUTS = ROOT / "sdcard_src" / "layouts"
BACKUPS = ROOT / "sdcard_src" / "layout_backups"
LIBRARY = HERE / "library"
APPARATUS = ROOT / "sdcard_src" / "apparatus"
PARTS_SOURCE = Path(os.environ.get(
    "HMI_PARTS_SOURCE",
    r"C:\Users\Nick\Desktop\Новая папка\_СЛИЯНИЕ\Похожие_картинки"))

NAME_RE = re.compile(r"^[a-z0-9_-]{1,32}$")
ASSET_RE = re.compile(r"^assets/[A-Za-z0-9_-]{1,48}\.png$")
ZIP_MEMBER_RE = re.compile(r"^([a-z0-9_-]{1,32})/(layout\.json|assets/[A-Za-z0-9_-]{1,48}\.png)$")

MAX_LAYOUT = 1 * 1024 * 1024
MAX_ASSET = 4 * 1024 * 1024
MAX_TOTAL = 32 * 1024 * 1024
MAX_ZIP = 64 * 1024 * 1024
PNG_SIG = b"\x89PNG\r\n\x1a\n"


class ApiError(Exception):
    def __init__(self, status, message, extra=None):
        super().__init__(message)
        self.status = status
        self.message = message
        self.extra = extra or {}


def safe_child(base: Path, rel: str) -> Path:
    """Join one path component under `base` and prove it stays inside.

    CodeQL py/path-injection: HTTP input must never escape the layouts folder.
    os.path.basename removes separators/traversal; resolve()+parent check is
    the containment barrier.
    """
    base_r = base.resolve()
    leaf = str(rel or "")
    if (not leaf or leaf in (".", "..") or os.path.basename(leaf) != leaf
            or "/" in leaf or "\\" in leaf):
        raise ValueError("empty path")
    p = (base_r / leaf).resolve()
    if p.parent != base_r:
        raise ValueError("path escapes " + str(base_r))
    return p


def check_name(name) -> str:
    name = str(name or "")
    if not NAME_RE.fullmatch(name):
        raise ApiError(400, "имя: латиница/цифры/_/-, до 32 символов")
    return name


def write_atomic(path: Path, data: bytes):
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(path.name + ".tmp")
    with open(tmp, "wb") as f:
        f.write(data)
        f.flush()
        os.fsync(f.fileno())
    os.replace(tmp, path)


def safe_relative(base: Path, rel: str) -> Path:
    """Путь из manifest внутри base; никаких .., абсолютных и чужих корней."""
    base_r = base.resolve()
    parts = Path(str(rel or "")).parts
    if not parts or any(p in ("", ".", "..") for p in parts):
        raise ValueError("bad relative path")
    p = (base_r / Path(*parts)).resolve()
    if p != base_r and base_r not in p.parents:
        raise ValueError("path escapes " + str(base_r))
    return p


def load_parts_index() -> dict:
    p = LIBRARY / "index.json"
    if not p.is_file():
        return {"version": 1, "installed": False, "categories": [], "parts": []}
    try:
        data = json.loads(p.read_text(encoding="utf-8"))
    except Exception:
        return {"version": 1, "installed": False, "categories": [], "parts": []}
    if not isinstance(data, dict):
        return {"version": 1, "installed": False, "categories": [], "parts": []}
    data["installed"] = True
    return data


def validate_apparatus(doc) -> list:
    issues = []
    if not isinstance(doc, dict):
        return ["doc должен быть объектом"]
    parts = doc.get("parts")
    if not isinstance(parts, list):
        return ["parts должен быть массивом"]
    if len(parts) > 200:
        issues.append("деталей больше 200")
    for i, p in enumerate(parts):
        if not isinstance(p, dict):
            issues.append("деталь %d: не объект" % (i + 1)); continue
        if not isinstance(p.get("partId"), str) or not p.get("partId"):
            issues.append("деталь %d: нет partId" % (i + 1))
        for key in ("x", "y", "w", "h"):
            if not isinstance(p.get(key), (int, float)) or isinstance(p.get(key), bool):
                issues.append("деталь %d: нет числа %s" % (i + 1, key))
    pipes = doc.get("pipes") or []
    if not isinstance(pipes, list):
        issues.append("pipes должен быть массивом")
    elif len(pipes) > 200:
        issues.append("труб больше 200")
    return issues


def backup_layout(name: str, src: Path, keep: int = 10):
    """Копирует layout.json в sdcard_src/layout_backups/<имя>/<время>.json."""
    lf = src / "layout.json"
    if not lf.is_file():
        return None
    folder = BACKUPS / name
    folder.mkdir(parents=True, exist_ok=True)
    stamp = time.strftime("%Y%m%d-%H%M%S")
    dst = folder / (stamp + ".json")
    n = 2
    while dst.exists():
        dst = folder / ("%s-%d.json" % (stamp, n))
        n += 1
    shutil.copy2(lf, dst)
    old = sorted(folder.glob("*.json"))
    for f in old[:-keep]:
        try:
            f.unlink()
        except OSError:
            pass
    return dst


def backup_apparatus(name: str, src: Path, keep: int = 10):
    f = src / "apparatus.json"
    if not f.is_file():
        return None
    folder = BACKUPS / "apparatus" / name
    folder.mkdir(parents=True, exist_ok=True)
    stamp = time.strftime("%Y%m%d-%H%M%S")
    dst = folder / (stamp + ".json")
    shutil.copy2(f, dst)
    for old in sorted(folder.glob("*.json"))[:-keep]:
        try:
            old.unlink()
        except OSError:
            pass
    return dst


def read_index() -> dict:
    p = LAYOUTS / "index.json"
    if not p.is_file():
        return {"version": 1, "modes": {}}
    try:
        data = json.loads(p.read_text(encoding="utf-8"))
    except Exception:
        return {"version": 1, "modes": {}}
    modes = data.get("modes") if isinstance(data, dict) else None
    clean = {}
    if isinstance(modes, dict):
        for k, v in modes.items():
            if str(k).isdigit() and NAME_RE.fullmatch(str(v or "")):
                clean[str(k)] = str(v)
    return {"version": 1, "modes": clean}


def write_index(modes: dict) -> dict:
    clean = {}
    for k, v in (modes or {}).items():
        ks, name = str(k), str(v or "")
        if ks.isdigit() and NAME_RE.fullmatch(name):
            clean[ks] = name
    write_atomic(LAYOUTS / "index.json",
                 json.dumps({"version": 1, "modes": clean},
                            ensure_ascii=False, indent=2).encode("utf-8"))
    return clean


def copy_layout_to(src: Path, dst_root: Path, name: str) -> Path:
    """Копирует схему на карту, сохраняя предыдущую версию рядом."""
    layouts = dst_root / "layouts"
    layouts.mkdir(parents=True, exist_ok=True)
    dst = layouts / name
    if dst.exists():
        bak_root = dst_root / ".hmi_backup"
        bak_root.mkdir(parents=True, exist_ok=True)
        stamp = time.strftime("%Y%m%d-%H%M%S")
        bak = bak_root / (name + "-" + stamp)
        try:
            shutil.copytree(dst, bak)
        except OSError:
            pass
        shutil.rmtree(dst)
    shutil.copytree(src, dst)
    return dst


def send(handler, code, obj, extra_headers=None):
    body = json.dumps(obj, ensure_ascii=False).encode("utf-8")
    handler.send_response(code)
    handler.send_header("Content-Type", "application/json; charset=utf-8")
    handler.send_header("Content-Length", str(len(body)))
    handler.send_header("Cache-Control", "no-store")
    for k, v in (extra_headers or {}).items():
        handler.send_header(k, v)
    handler.end_headers()
    handler.wfile.write(body)


class Handler(BaseHTTPRequestHandler):
    server_version = "HMIDesigner/2.0"

    def log_message(self, fmt, *args):
        sys.stderr.write("  %s\n" % (fmt % args))

    # ---------- static ----------
    def do_GET(self):
        try:
            u = urlparse(self.path)
            if u.path in ("/", "/index.html"):
                return self.static("index.html", "text/html; charset=utf-8")
            if u.path == "/app.js":
                return self.static("app.js", "application/javascript; charset=utf-8")
            if u.path == "/apparatus.js":
                return self.static("apparatus.js", "application/javascript; charset=utf-8")
            if u.path == "/style.css":
                return self.static("style.css", "text/css; charset=utf-8")
            if u.path == "/api/layouts":
                return self.api_layouts()
            if u.path == "/api/index":
                return send(self, 200, read_index())
            if u.path == "/api/screens":
                return self.api_screens()
            if u.path == "/api/parts":
                return self.api_parts()
            if u.path == "/api/part":
                return self.api_part(parse_qs(u.query))
            if u.path == "/api/apparatus":
                return self.api_apparatus(parse_qs(u.query))
            if u.path == "/api/layout":
                return self.api_layout(parse_qs(u.query))
            if u.path == "/api/zip":
                return self.api_zip(parse_qs(u.query))
            if u.path == "/api/info":
                return send(self, 200, {
                    "ok": True, "version": schema.SCHEMA_VERSION,
                    "layouts": str(LAYOUTS), "backups": str(BACKUPS),
                    "library": str(LIBRARY), "apparatus": str(APPARATUS),
                    "parts_source": str(PARTS_SOURCE),
                })
            send(self, 404, {"error": "not found"})
        except ApiError as e:
            send(self, e.status, {"error": e.message, **e.extra})
        except Exception as e:  # pragma: no cover - defensive
            send(self, 500, {"error": str(e)})

    def static(self, name, ctype):
        p = safe_child(HERE, name)
        if not p.is_file():
            return send(self, 404, {"error": "missing " + name})
        data = p.read_bytes()
        self.send_response(200)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    # ---------- CSRF ----------
    def guard_post(self):
        ctype = (self.headers.get("Content-Type") or "").split(";")[0].strip().lower()
        if ctype != "application/json":
            raise ApiError(415, "POST принимает только application/json")
        origin = (self.headers.get("Origin") or "").strip()
        if origin:
            host = (self.headers.get("Host") or "").strip()
            allowed = {"http://" + host, "https://" + host}
            port = self.server.server_address[1]
            allowed.update({
                "http://127.0.0.1:%d" % port,
                "http://localhost:%d" % port,
            })
            if origin not in allowed:
                raise ApiError(403, "запрос с чужого Origin отклонён")

    def do_POST(self):
        try:
            self.guard_post()
            u = urlparse(self.path)
            routes = {
                "/api/save": self.api_save,
                "/api/validate": self.api_validate,
                "/api/export": self.api_export,
                "/api/export_all": self.api_export_all,
                "/api/delete": self.api_delete,
                "/api/save_index": self.api_save_index,
                "/api/import_zip": self.api_import_zip,
                "/api/parts_import": self.api_parts_import,
                "/api/apparatus/save": self.api_apparatus_save,
                "/api/apparatus/delete": self.api_apparatus_delete,
            }
            route = routes.get(u.path)
            if not route:
                return send(self, 404, {"error": "not found"})
            return route()
        except ApiError as e:
            send(self, e.status, {"error": e.message, **e.extra})
        except ValueError as e:
            send(self, 400, {"error": str(e)})
        except Exception as e:  # pragma: no cover - defensive
            send(self, 500, {"error": str(e)})

    def read_json(self):
        n = int(self.headers.get("Content-Length") or 0)
        if n <= 0 or n > MAX_TOTAL * 2 + MAX_LAYOUT:
            raise ApiError(400, "неверный размер тела запроса")
        raw = self.rfile.read(n)
        try:
            body = json.loads(raw.decode("utf-8"))
        except Exception:
            raise ApiError(400, "тело не JSON")
        if not isinstance(body, dict):
            raise ApiError(400, "тело должно быть объектом")
        return body

    # ---------- api ----------
    def api_parts(self):
        send(self, 200, load_parts_index())

    def api_part(self, q):
        pid = (q.get("id") or [""])[0]
        idx = load_parts_index()
        entry = next((p for p in idx.get("parts") or [] if p.get("id") == pid), None)
        if not entry:
            raise ApiError(404, "деталь не найдена")
        rel = entry.get("thumb") if (q.get("thumb") or [""])[0] == "1" else entry.get("file")
        try:
            p = safe_relative(LIBRARY, rel)
        except ValueError:
            raise ApiError(400, "недопустимый путь детали")
        if not p.is_file():
            raise ApiError(404, "файл детали не найден")
        data = p.read_bytes()
        self.send_response(200)
        self.send_header("Content-Type", "image/png")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "max-age=3600")
        self.end_headers()
        self.wfile.write(data)

    def api_apparatus(self, q):
        name = (q.get("name") or [""])[0]
        if name:
            name = check_name(name)
            try:
                d = safe_child(APPARATUS, name)
            except ValueError:
                raise ApiError(400, "недопустимое имя")
            f = d / "apparatus.json"
            if not f.is_file():
                raise ApiError(404, "аппарат не найден")
            try:
                doc = json.loads(f.read_text(encoding="utf-8"))
            except Exception as e:
                raise ApiError(500, "apparatus.json: " + str(e))
            return send(self, 200, {"name": name, "doc": doc})
        items = []
        if APPARATUS.is_dir():
            for d in sorted(APPARATUS.iterdir()):
                f = d / "apparatus.json"
                if d.is_dir() and f.is_file():
                    try:
                        doc = json.loads(f.read_text(encoding="utf-8"))
                        n = len(doc.get("parts") or [])
                    except Exception:
                        n = 0
                    items.append({"name": d.name, "parts": n,
                                  "mtime": int(f.stat().st_mtime)})
        send(self, 200, {"items": items})

    def api_layouts(self):
        items = []
        if LAYOUTS.is_dir():
            for d in sorted(LAYOUTS.iterdir()):
                if d.is_dir() and not d.name.startswith(".") and (d / "layout.json").is_file():
                    layers = 0
                    try:
                        layout = json.loads((d / "layout.json").read_text(encoding="utf-8"))
                        layers = len(layout.get("layers") or [])
                    except Exception:
                        pass
                    st = (d / "layout.json").stat()
                    items.append({
                        "name": d.name,
                        "layers": layers,
                        "mtime": int(st.st_mtime),
                        "size": st.st_size,
                    })
        send(self, 200, {
            "layouts": [i["name"] for i in items],
            "items": items,
            "index": read_index(),
        })

    def api_screens(self):
        items = []
        p = ROOT / "firmware_hmi_project" / "main" / "ui" / "ui_generated.c"
        try:
            txt = p.read_text(encoding="utf-8")
            m = re.search(r"s_titles\[\]\s*=\s*\{(.*?)\n\};", txt, re.S)
            if m:
                for title, idname in re.findall(
                        r'"((?:[^"\\]|\\.)*)"\s*,\s*/\*\s*([A-Za-z0-9_]+)\s*\*/',
                        m.group(1)):
                    items.append({"title": title.replace('\\"', '"'),
                                  "idname": idname})
        except Exception as e:
            raise ApiError(500, "ui_generated.c: " + str(e))
        send(self, 200, {"screens": items})

    def api_layout(self, q):
        name = check_name((q.get("name") or [""])[0])
        try:
            d = safe_child(LAYOUTS, name)
        except ValueError:
            raise ApiError(400, "недопустимое имя")
        lf = d / "layout.json"
        if not lf.is_file():
            raise ApiError(404, "схема не найдена")
        try:
            layout = json.loads(lf.read_text(encoding="utf-8"))
        except Exception as e:
            raise ApiError(500, "layout.json: " + str(e))
        layout, _ = schema.upgrade_layout(layout)
        assets = []
        ad = d / "assets"
        if ad.is_dir():
            for f in sorted(ad.glob("*.png")):
                assets.append({"name": f.name,
                               "b64": base64.b64encode(f.read_bytes()).decode("ascii")})
        send(self, 200, {"layout": layout, "assets": assets,
                         "issues": schema.validate_layout(layout)})

    def api_validate(self):
        body = self.read_json()
        layout, changed = schema.upgrade_layout(body.get("layout"))
        send(self, 200, {"ok": True, "changed": changed,
                         "issues": schema.validate_layout(layout),
                         "version": schema.SCHEMA_VERSION})

    def api_parts_import(self):
        if import_parts is None:
            raise ApiError(500, "нет Pillow: pip install pillow")
        src = Path(PARTS_SOURCE)
        if not src.is_dir():
            raise ApiError(404, "папка с деталями не найдена: " + str(src))
        try:
            idx = import_parts.run(src, LIBRARY, force=True)
        except Exception as e:
            raise ApiError(500, "импорт деталей: " + str(e))
        send(self, 200, {"ok": True, "parts": len(idx.get("parts") or []),
                         "categories": len(idx.get("categories") or [])})

    def api_apparatus_save(self):
        body = self.read_json()
        name = check_name(body.get("name"))
        doc = body.get("doc")
        issues = validate_apparatus(doc)
        if issues:
            raise ApiError(400, "аппарат не прошёл проверку", {"issues": issues})
        raw = json.dumps(doc, ensure_ascii=False, indent=2).encode("utf-8")
        if len(raw) > 2 * 1024 * 1024:
            raise ApiError(400, "apparatus.json больше 2 МБ")
        try:
            d = safe_child(APPARATUS, name)
        except ValueError:
            raise ApiError(400, "недопустимое имя")
        backup_apparatus(name, d)
        write_atomic(d / "apparatus.json", raw)
        send(self, 200, {"ok": True, "name": name})

    def api_apparatus_delete(self):
        body = self.read_json()
        name = check_name(body.get("name"))
        try:
            d = safe_child(APPARATUS, name)
        except ValueError:
            raise ApiError(400, "недопустимое имя")
        if not d.is_dir():
            raise ApiError(404, "аппарат не найден")
        backup_apparatus(name, d)
        shutil.rmtree(d)
        send(self, 200, {"ok": True})

    def api_save(self):
        body = self.read_json()
        name = check_name(body.get("name"))
        layout = body.get("layout")
        if not isinstance(layout, dict):
            raise ApiError(400, "layout должен быть объектом")

        layout, changed = schema.upgrade_layout(layout)
        issues = schema.validate_layout(layout)
        errors = schema.errors_only(issues)
        if errors:
            raise ApiError(400, "схема не прошла проверку", {"issues": issues})

        raw = json.dumps(layout, ensure_ascii=False, indent=2).encode("utf-8")
        if len(raw) > MAX_LAYOUT:
            raise ApiError(400, "layout.json больше 1 МБ")

        assets = body.get("assets") or []
        if not isinstance(assets, list):
            raise ApiError(400, "assets должен быть массивом")

        total = 0
        decoded = []
        for a in assets:
            path = str(a.get("path") or "")
            if not ASSET_RE.fullmatch(path):
                raise ApiError(400, "asset path: assets/<имя>.png")
            try:
                data = base64.b64decode(a.get("b64") or "", validate=True)
            except Exception:
                raise ApiError(400, "asset base64: " + path)
            if not data.startswith(PNG_SIG):
                raise ApiError(400, "asset не PNG: " + path)
            if len(data) > MAX_ASSET:
                raise ApiError(400, "asset больше 4 МБ: " + path)
            total += len(data)
            if total > MAX_TOTAL:
                raise ApiError(400, "картинки больше 32 МБ")
            decoded.append((path, data))

        used = {str(l.get("asset")) for l in (layout.get("layers") or [])
                if isinstance(l, dict) and l.get("type") == "image"}
        missing = used - {p for p, _ in decoded}
        if missing:
            raise ApiError(400, "нет картинок: " + ", ".join(sorted(missing)))

        try:
            d = safe_child(LAYOUTS, name)
        except ValueError:
            raise ApiError(400, "недопустимое имя")

        backup_layout(name, d)
        (d / "assets").mkdir(parents=True, exist_ok=True)
        for path, data in decoded:
            try:
                write_atomic(safe_child(d / "assets", Path(path).name), data)
            except ValueError:
                raise ApiError(400, "asset path вне assets/")
        keep = {Path(p).name for p, _ in decoded}
        for f in (d / "assets").glob("*.png"):
            if f.name not in keep:
                try:
                    f.unlink()
                except OSError:
                    pass
        write_atomic(d / "layout.json", raw)
        try:
            rel = str(d.relative_to(ROOT)).replace("\\", "/")
        except ValueError:
            rel = str(d)
        send(self, 200, {
            "ok": True, "changed": changed,
            "dir": rel,
            "issues": issues,
        })

    def api_save_index(self):
        body = self.read_json()
        modes = body.get("modes") or {}
        if not isinstance(modes, dict):
            raise ApiError(400, "modes должен быть объектом")
        if body.get("replace"):
            clean = write_index(modes)
        else:
            cur = read_index()
            cur["modes"].update({str(k): v for k, v in modes.items()})
            clean = write_index(cur["modes"])
        send(self, 200, {"ok": True, "modes": clean})

    def api_delete(self):
        body = self.read_json()
        name = check_name(body.get("name"))
        try:
            d = safe_child(LAYOUTS, name)
        except ValueError:
            raise ApiError(400, "недопустимое имя")
        if not d.is_dir():
            raise ApiError(404, "схема не найдена")
        backup_layout(name, d)
        shutil.rmtree(d)
        send(self, 200, {"ok": True})

    def api_export(self):
        body = self.read_json()
        name = check_name(body.get("name"))
        drive = str(body.get("drive") or "").replace(":", "").strip().upper()
        if not re.match(r"^[A-Z]$", drive):
            raise ApiError(400, "буква диска: A…Z")
        try:
            src = safe_child(LAYOUTS, name)
        except ValueError:
            raise ApiError(400, "недопустимое имя")
        if not (src / "layout.json").is_file():
            raise ApiError(404, "сначала сохраните схему")
        dst_root = Path(drive + ":\\")
        if not dst_root.exists():
            raise ApiError(400, "диск " + drive + ": не найден")
        dst = copy_layout_to(src, dst_root, name)
        send(self, 200, {"ok": True, "path": str(dst)})

    def api_export_all(self):
        body = self.read_json()
        drive = str(body.get("drive") or "").replace(":", "").strip().upper()
        if not re.match(r"^[A-Z]$", drive):
            raise ApiError(400, "буква диска: A…Z")
        modes = body.get("modes") or {}
        if not isinstance(modes, dict):
            raise ApiError(400, "modes должен быть объектом")
        clean = {}
        for k, v in modes.items():
            ks = str(k)
            if not ks.isdigit():
                continue
            name = check_name(v)
            try:
                src = safe_child(LAYOUTS, name)
            except ValueError:
                raise ApiError(400, "недопустимое имя")
            if not (src / "layout.json").is_file():
                raise ApiError(404, "нет схемы «%s» — сохраните её" % name)
            clean[ks] = name
        if not clean:
            raise ApiError(400, "нечего публиковать")
        dst_root = Path(drive + ":\\")
        if not dst_root.exists():
            raise ApiError(400, "диск " + drive + ": не найден")
        copied = []
        for name in sorted(set(clean.values())):
            copy_layout_to(LAYOUTS / name, dst_root, name)
            copied.append(name)
        write_atomic(dst_root / "layouts" / "index.json",
                     json.dumps({"version": 1, "modes": clean},
                                ensure_ascii=False, indent=2).encode("utf-8"))
        send(self, 200, {"ok": True, "copied": copied, "modes": clean})

    def api_zip(self, q):
        raw = (q.get("names") or [""])[0]
        names = [n for n in raw.split(",") if n] or [
            i["name"] for i in self._layout_items()]
        names = [check_name(n) for n in names]
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, "w", zipfile.ZIP_DEFLATED) as z:
            for name in names:
                try:
                    d = safe_child(LAYOUTS, name)
                except ValueError:
                    continue
                if not (d / "layout.json").is_file():
                    continue
                z.write(d / "layout.json", name + "/layout.json")
                ad = d / "assets"
                if ad.is_dir():
                    for f in sorted(ad.glob("*.png")):
                        z.write(f, name + "/assets/" + f.name)
        data = buf.getvalue()
        if not data:
            raise ApiError(404, "нет схем для экспорта")
        fname = "hmi_layouts_" + time.strftime("%Y%m%d_%H%M") + ".zip"
        self.send_response(200)
        self.send_header("Content-Type", "application/zip")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Content-Disposition",
                         "attachment; filename=%s; filename*=UTF-8''%s" %
                         (fname, quote(fname)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def _layout_items(self):
        items = []
        if LAYOUTS.is_dir():
            for d in sorted(LAYOUTS.iterdir()):
                if d.is_dir() and not d.name.startswith(".") and (d / "layout.json").is_file():
                    items.append({"name": d.name})
        return items

    def api_import_zip(self):
        body = self.read_json()
        try:
            raw = base64.b64decode(body.get("b64") or "", validate=True)
        except Exception:
            raise ApiError(400, "ZIP: неверный base64")
        if not raw or len(raw) > MAX_ZIP:
            raise ApiError(400, "ZIP пустой или больше 64 МБ")
        try:
            zf = zipfile.ZipFile(io.BytesIO(raw))
        except Exception:
            raise ApiError(400, "это не ZIP")
        members = {}
        total = 0
        with zf:
            for info in zf.infolist():
                if info.is_dir():
                    continue
                m = ZIP_MEMBER_RE.fullmatch(info.filename)
                if not m:
                    raise ApiError(400, "в ZIP недопустимый путь: " + info.filename)
                if info.file_size > MAX_ASSET:
                    raise ApiError(400, "файл в ZIP больше 4 МБ: " + info.filename)
                total += info.file_size
                if total > MAX_ZIP:
                    raise ApiError(400, "ZIP распаковывается больше 64 МБ")
                data = zf.read(info)
                if m.group(2) == "layout.json":
                    if len(data) > MAX_LAYOUT:
                        raise ApiError(400, "layout.json больше 1 МБ")
                    try:
                        layout = json.loads(data.decode("utf-8"))
                    except Exception:
                        raise ApiError(400, "битый layout.json: " + info.filename)
                    layout, _ = schema.upgrade_layout(layout)
                    errs = schema.errors_only(schema.validate_layout(layout))
                    if errs:
                        raise ApiError(400, "схема %s не прошла проверку" % m.group(1),
                                       {"issues": errs})
                    data = json.dumps(layout, ensure_ascii=False, indent=2).encode("utf-8")
                else:
                    if not data.startswith(PNG_SIG):
                        raise ApiError(400, "в ZIP не PNG: " + info.filename)
                members.setdefault(m.group(1), {})[m.group(2)] = data
        if not members:
            raise ApiError(400, "в ZIP нет схем")
        for name, files in members.items():
            if "layout.json" not in files:
                continue
            try:
                lay = json.loads(files["layout.json"].decode("utf-8"))
            except Exception:
                raise ApiError(400, "битый layout.json: " + name)
            used = {str(l.get("asset")) for l in (lay.get("layers") or [])
                    if isinstance(l, dict) and l.get("type") == "image"}
            missing = used - set(files)
            if missing:
                raise ApiError(400, "в схеме %s нет картинок: %s" %
                               (name, ", ".join(sorted(missing))))

        LAYOUTS.mkdir(parents=True, exist_ok=True)
        tmp_root = LAYOUTS / (".import-" + secrets.token_hex(6))
        tmp_root.mkdir()
        imported = []
        try:
            for name, files in members.items():
                if "layout.json" not in files:
                    continue
                dst = tmp_root / name
                (dst / "assets").mkdir(parents=True, exist_ok=True)
                for rel, data in files.items():
                    write_atomic(dst / rel, data)
                imported.append(name)
            for name in imported:
                final = LAYOUTS / name
                backup_layout(name, final)
                if final.exists():
                    shutil.rmtree(final)
                shutil.move(str(tmp_root / name), str(final))
        finally:
            shutil.rmtree(tmp_root, ignore_errors=True)
        send(self, 200, {"ok": True, "imported": imported})


def create_server(port=8765, host="127.0.0.1"):
    LAYOUTS.mkdir(parents=True, exist_ok=True)
    APPARATUS.mkdir(parents=True, exist_ok=True)
    httpd = ThreadingHTTPServer((host, port), Handler)
    httpd.daemon_threads = True
    return httpd


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--no-browser", action="store_true")
    ap.add_argument("--parts-source", default="",
                    help="папка с исходными PNG деталей аппарата")
    args = ap.parse_args()

    global PARTS_SOURCE
    if args.parts_source:
        PARTS_SOURCE = Path(args.parts_source)

    url = "http://127.0.0.1:%d/" % args.port
    httpd = create_server(args.port)
    print("HMI designer: %s" % url)
    print("layouts:      %s" % LAYOUTS)
    print("backups:      %s" % BACKUPS)
    if not args.no_browser:
        threading.Timer(0.6, lambda: webbrowser.open(url)).start()
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        print("\nstop")


if __name__ == "__main__":
    main()
