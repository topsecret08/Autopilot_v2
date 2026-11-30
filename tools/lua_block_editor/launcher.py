"""
launcher.py — обёртка для сборки конструктора Lua-сценариев в exe.

В обычном режиме распаковывает index.html и generator.js во временную папку
и открывает редактор в браузере по умолчанию.

Флаги:
  --check   проверить, что оба файла присутствуют, и вернуть код 0/1
  --path    вывести путь к временному index.html и завершиться
"""
import os
import shutil
import sys
import tempfile
from pathlib import Path
import webbrowser

ASSETS = ("index.html", "generator.js")


def base_dir() -> Path:
    """Папка с ресурсами: внутри PyInstaller это _MEIPASS."""
    meipass = getattr(sys, "_MEIPASS", None)
    if meipass:
        return Path(meipass)
    return Path(__file__).resolve().parent


def prepare_workdir() -> Path:
    target = Path(tempfile.mkdtemp(prefix="lua_block_editor_"))
    for name in ASSETS:
        src = base_dir() / name
        if not src.is_file():
            raise FileNotFoundError(src)
        shutil.copyfile(src, target / name)
    return target


def main() -> int:
    try:
        workdir = prepare_workdir()
    except Exception as exc:  # noqa: BLE001
        print(f"LuaBlockEditor: launch failed: {exc}", file=sys.stderr)
        return 1

    index = workdir / "index.html"
    if "--check" in sys.argv:
        return 0 if all((workdir / n).is_file() for n in ASSETS) else 1
    if "--path" in sys.argv:
        print(index)
        return 0

    webbrowser.open(index.as_uri())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
