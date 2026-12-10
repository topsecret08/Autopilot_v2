"""Встроенные веб-инструменты конструктора (WebView2) и локальные серверы.

Конструктор экранов HMI и конструктор Lua-скриптов — веб-приложения.
Здесь они поднимаются локально (127.0.0.1, случайный порт) и показываются
внутри главного окна через WebView2. Если WebView2 недоступен, панель
показывает кнопку «Открыть в браузере».
"""

from __future__ import annotations

import ctypes
import importlib.util
import os
import sys
import threading
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Callable

import tkinter as tk

# WebView2 (через pywebview) требует STA. Tkinter сам COM не инициализирует,
# поэтому делаем это до импорта pywebview/tkwebview2.
if sys.platform == "win32":
    try:
        ctypes.windll.ole32.CoInitializeEx(None, 0x2)  # COINIT_APARTMENTTHREADED
    except Exception:  # pragma: no cover - defensive
        pass

_WEBVIEW_ERROR: str | None = None
_WEBVIEW_READY = False
_DESIGNER_MODULE = None


def _prepare_webview() -> bool:
    """Импортирует WebView2 и правит несовместимость tkwebview2 с pywebview 6."""
    global _WEBVIEW_ERROR, _WEBVIEW_READY
    if _WEBVIEW_READY:
        return True
    if _WEBVIEW_ERROR:
        return False
    try:
        import webview.platforms.edgechromium as edge

        if not hasattr(edge.EdgeChrome, "web_view"):
            edge.EdgeChrome.web_view = property(lambda self: self.webview)
        import tkwebview2.tkwebview2  # noqa: F401
    except Exception as exc:  # pragma: no cover - зависит от окружения
        _WEBVIEW_ERROR = str(exc)
        return False
    _WEBVIEW_READY = True
    return True


def webview_error() -> str | None:
    _prepare_webview()
    return _WEBVIEW_ERROR


def app_root() -> Path:
    """Корень ресурсов: внутри PyInstaller — _MEIPASS, иначе корень репозитория."""
    meipass = getattr(sys, "_MEIPASS", None)
    if meipass:
        return Path(meipass)
    return Path(__file__).resolve().parents[2]


def data_root() -> Path:
    base = Path(os.environ.get("AUTOMATIKA_DATA", Path.home() / ".automatika"))
    root = base / "designer"
    for name in ("layouts", "layout_backups", "apparatus", "library"):
        (root / name).mkdir(parents=True, exist_ok=True)
    return root


class _QuietHandler(SimpleHTTPRequestHandler):
    def log_message(self, fmt: str, *args) -> None:  # noqa: A003
        pass


def start_static_server(directory: Path) -> tuple[ThreadingHTTPServer, str]:
    """Раздаёт папку с HTML/JS редактора на 127.0.0.1 со случайным портом."""
    directory = Path(directory)
    if not (directory / "index.html").is_file():
        raise FileNotFoundError(directory / "index.html")

    def factory(*args, **kwargs):
        return _QuietHandler(*args, directory=str(directory), **kwargs)

    httpd = ThreadingHTTPServer(("127.0.0.1", 0), factory)
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    return httpd, "http://127.0.0.1:%d/index.html" % httpd.server_address[1]


def start_designer_server(root: Path | None = None) -> tuple[ThreadingHTTPServer, str]:
    """Поднимает serve.py конструктора экранов с данными в пользовательской папке."""
    global _DESIGNER_MODULE
    here = app_root() / "tools" / "hmi_designer"
    data = Path(root) if root else data_root()
    if str(here) not in sys.path:
        sys.path.insert(0, str(here))
    spec = importlib.util.spec_from_file_location("hmi_designer_serve",
                                                  here / "serve.py")
    if spec is None or spec.loader is None:
        raise RuntimeError("serve.py не найден: %s" % here)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    module.LAYOUTS = data / "layouts"
    module.BACKUPS = data / "layout_backups"
    module.APPARATUS = data / "apparatus"
    module.LIBRARY = data / "library"
    source = os.environ.get("HMI_PARTS_SOURCE", "").strip()
    module.PARTS_SOURCE = (Path(source) if source
                           else data / "no-parts-source")
    if hasattr(module, "Handler"):
        module.Handler.log_message = lambda *args, **kwargs: None
    _DESIGNER_MODULE = module
    httpd = module.create_server(0)
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    return httpd, "http://127.0.0.1:%d/" % httpd.server_address[1]


def set_parts_source(path: str | Path | None) -> None:
    """Задаёт папку-источник деталей для импорта в библиотеку конструктора."""
    if _DESIGNER_MODULE is not None:
        _DESIGNER_MODULE.PARTS_SOURCE = Path(path) if path else Path("")


def import_parts(url: str, timeout: float = 120.0) -> dict:
    """Вызывает /api/parts_import у локального сервера конструктора."""
    import json as _json
    import urllib.request

    origin = url.rstrip("/")
    request = urllib.request.Request(
        origin + "/api/parts_import", data=b"{}", method="POST",
        headers={"Content-Type": "application/json", "Origin": origin})
    with urllib.request.urlopen(request, timeout=timeout) as resp:
        return _json.loads(resp.read().decode("utf-8"))


class WebPanel(tk.Frame):
    """Панель с ленивым WebView2: создаётся при первом показе, скрывается вместе со вкладкой."""

    def __init__(self, parent, bg: str, on_error: Callable[[str], None] | None = None):
        super().__init__(parent, bg=bg)
        self._view = None
        self._url = ""
        self._on_error = on_error

    @property
    def available(self) -> bool:
        return _prepare_webview()

    def open(self, url: str) -> None:
        self.update_idletasks()
        if not _prepare_webview():
            if self._on_error:
                self._on_error(_WEBVIEW_ERROR or "WebView2 недоступен")
            return
        if self._view is None:
            from tkwebview2.tkwebview2 import WebView2

            width = max(320, self.winfo_width())
            height = max(240, self.winfo_height())
            self._view = WebView2(self, width=width, height=height)
            self._view.pack(fill="both", expand=True)
        if url != self._url:
            self._url = url
            self._view.load_url(url)

    def reload(self) -> None:
        if self._view is not None:
            self._view.reload()

    def set_visible(self, visible: bool) -> None:
        if self._view is None:
            return
        try:
            ctypes.windll.user32.ShowWindow(self._view.chwnd, 5 if visible else 0)
        except Exception:  # pragma: no cover - defensive
            pass

    def destroy(self) -> None:  # noqa: D401
        try:
            if self._view is not None:
                self._view.destroy()
        finally:
            super().destroy()
