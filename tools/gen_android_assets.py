#!/usr/bin/env python3
"""Статические данные для Android-приложения: справка, каталог рецептов и техдокументация.

Источник — generate_sdcard.py (тот же набор, что уходит на SD-карту).
Результат кладётся в android/app/src/main/assets/static/ и вшивается в APK,
поэтому текст справки и рецептов не запрашивается у контроллера.
Динамические данные (состояние, параметры, журналы) по-прежнему идут по API.

  python tools/gen_android_assets.py          # обновить ассеты
  python tools/gen_android_assets.py --check  # проверить, что ассеты актуальны (для CI)
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GENERATOR = ROOT / "generate_sdcard.py"
TARGET = ROOT / "android" / "app" / "src" / "main" / "assets" / "static"
DOC_SOURCE = ROOT / "android" / "content" / "docs"
RECIPE_FILES = ("beer.json", "spirits.json", "mash.json")
MINI_READMES = (
    "README.mini.md",
    "help/README.mini.md",
    "recipes/README.mini.md",
)


def copy_lf(src: Path, dst: Path) -> None:
    """Копирует файл с переводами строк LF: иначе Windows и Linux дают разные байты."""
    dst.write_bytes(src.read_bytes().replace(b"\r\n", b"\n"))


def build_into(out: Path) -> None:
    """Запускает генератор во временной папке и копирует нужные файлы в out."""
    preserved = {}
    if out.exists():
        for rel in MINI_READMES:
            path = out / rel
            if path.is_file():
                preserved[rel] = path.read_bytes()

    with tempfile.TemporaryDirectory() as tmp:
        # Генератор печатает кириллицу: не зависим от кодировки консоли (на CI — cp1252).
        env = dict(os.environ, PYTHONUTF8="1", PYTHONIOENCODING="utf-8")
        subprocess.run([sys.executable, str(GENERATOR)], cwd=tmp, check=True,
                       stdout=subprocess.DEVNULL, env=env)
        src = Path(tmp) / "sdcard"
        help_out = out / "help"
        recipes_out = out / "recipes"
        if out.exists():
            shutil.rmtree(out)
        help_out.mkdir(parents=True)
        recipes_out.mkdir(parents=True)
        for md in sorted((src / "help").glob("*.md")):
            copy_lf(md, help_out / md.name)
        for name in RECIPE_FILES:
            copy_lf(src / "recipes" / name, recipes_out / name)
        # Техдокументация живёт в android/content/docs (руками), а в APK
        # попадает как assets/static/docs — тогда её видно и в --check.
        docs_out = out / "docs"
        docs_out.mkdir(parents=True)
        for md in sorted(DOC_SOURCE.glob("*.md")):
            copy_lf(md, docs_out / md.name)
        for rel, data in preserved.items():
            dst = out / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            dst.write_bytes(data)


def same_tree(a: Path, b: Path) -> bool:
    if not a.is_dir() or not b.is_dir():
        return False
    names_a = sorted(str(p.relative_to(a)) for p in a.rglob("*")
                     if p.is_file() and p.name != "README.mini.md")
    names_b = sorted(str(p.relative_to(b)) for p in b.rglob("*")
                     if p.is_file() and p.name != "README.mini.md")
    if names_a != names_b:
        return False
    def norm(path: Path) -> bytes:
        return path.read_bytes().replace(b"\r\n", b"\n")

    return all(norm(a / n) == norm(b / n) for n in names_a)


def main(argv: list[str]) -> int:
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(errors="replace")
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="проверить без записи")
    args = parser.parse_args(argv)

    if args.check:
        with tempfile.TemporaryDirectory() as tmp:
            fresh = Path(tmp) / "static"
            build_into(fresh)
            if same_tree(fresh, TARGET):
                print("static assets: актуальны")
                return 0
            print(f"устарел: {TARGET} — запустите python tools/gen_android_assets.py")
            return 1

    build_into(TARGET)
    files = sum(1 for p in TARGET.rglob("*") if p.is_file())
    print(f"static assets: {files} файлов в {TARGET}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
