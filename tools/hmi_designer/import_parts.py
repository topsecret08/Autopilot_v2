#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Подготовка библиотеки деталей аппарата для конструктора HMI.

Берёт исходные PNG (прозрачный фон), уменьшает до 1024 px по длинной стороне,
делает миниатюры 160 px и пишет `library/index.json`.

    python tools/hmi_designer/import_parts.py
    python tools/hmi_designer/import_parts.py --source "D:\\parts" --force

Исходники не копируются в git: библиотека локальная (см. .gitignore).
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import time
from pathlib import Path

try:
    from PIL import Image
except Exception as exc:  # pragma: no cover - depends on environment
    Image = None
    _PIL_ERROR = exc
else:
    _PIL_ERROR = None

HERE = Path(__file__).resolve().parent
DEFAULT_SOURCE = Path(
    r"C:\Users\Nick\Desktop\Новая папка\_СЛИЯНИЕ\Похожие_картинки")
MAX_PART = 1024
MAX_THUMB = 160
MAX_PREVIEW = 640
SKIP_DIRS = {"Превью_групп", "previews"}


def _num(name: str) -> str:
    m = re.search(r"(\d+)(?!.*\d)", name)
    return m.group(1) if m else ""


def _save(im, path: Path, max_side: int):
    if im.mode != "RGBA":
        im = im.convert("RGBA")
    im.thumbnail((max_side, max_side), Image.LANCZOS)
    path.parent.mkdir(parents=True, exist_ok=True)
    im.save(path, "PNG", optimize=True)
    return im.size


def run(source: Path, out: Path, force: bool = True) -> dict:
    if Image is None:
        raise RuntimeError("нужен Pillow: pip install pillow (%s)" % _PIL_ERROR)
    source = Path(source)
    if not source.is_dir():
        raise FileNotFoundError("нет папки с деталями: " + str(source))

    if force and out.exists():
        shutil.rmtree(out)
    parts_dir = out / "parts"
    thumbs_dir = out / "thumbs"
    previews_dir = out / "previews"
    for d in (parts_dir, thumbs_dir, previews_dir):
        d.mkdir(parents=True, exist_ok=True)

    cats = []
    parts = []
    cat_index = 0
    for d in sorted(p for p in source.iterdir() if p.is_dir()):
        if d.name in SKIP_DIRS or d.name.startswith("."):
            continue
        cat_index += 1
        cat_id = "cat%02d" % cat_index
        cat_dir = parts_dir / cat_id
        cat_dir.mkdir(parents=True, exist_ok=True)
        count = 0
        for f in sorted(d.glob("*.png")):
            try:
                with Image.open(f) as im:
                    w, h = _save(im, cat_dir / f.name, MAX_PART)
                    _save(im, thumbs_dir / (cat_id + "__" + f.name), MAX_THUMB)
            except Exception:
                continue
            count += 1
            n = _num(f.stem)
            label = (d.name.split("_", 1)[1] if "_" in d.name else d.name)
            label = label.replace("_", " ").strip()
            parts.append({
                "id": cat_id + "/" + f.stem,
                "cat": cat_id,
                "file": "parts/%s/%s" % (cat_id, f.name),
                "thumb": "thumbs/%s__%s" % (cat_id, f.name),
                "w": w, "h": h,
                "label": (label + " · " + n) if n else label,
            })
        preview = source / "Превью_групп" / (d.name + ".png")
        preview_rel = ""
        if preview.is_file():
            try:
                with Image.open(preview) as im:
                    _save(im, previews_dir / (cat_id + ".png"), MAX_PREVIEW)
                preview_rel = "previews/%s.png" % cat_id
            except Exception:
                pass
        cats.append({
            "id": cat_id, "name": d.name, "count": count,
            "preview": preview_rel,
        })

    index = {
        "version": 1,
        "generated": int(time.time()),
        "source": str(source),
        "max_side": MAX_PART,
        "categories": cats,
        "parts": parts,
    }
    (out / "index.json").write_text(
        json.dumps(index, ensure_ascii=False, indent=1), encoding="utf-8")
    return index


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--source", default=os.environ.get("HMI_PARTS_SOURCE",
                                                       str(DEFAULT_SOURCE)))
    ap.add_argument("--out", default=str(HERE / "library"))
    ap.add_argument("--no-force", action="store_true")
    args = ap.parse_args()
    idx = run(Path(args.source), Path(args.out), force=not args.no_force)
    print("parts:", len(idx["parts"]), "categories:", len(idx["categories"]))
    print("library:", args.out)


if __name__ == "__main__":
    main()
