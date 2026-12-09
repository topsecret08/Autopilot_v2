#!/usr/bin/env python3
"""Генерирует docs/developer/HMI_SCREEN_TREE.md из menu_tree.json.

`--check` проверяет актуальность (код 1 при расхождении), без записи.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TREE_JSON = ROOT / "firmware_hmi" / "ui_tree" / "menu_tree.json"
OUT_DOC = ROOT / "docs" / "developer" / "HMI_SCREEN_TREE.md"


def build_doc(data: dict) -> str:
    meta = data["meta"]
    screens = {s["id"]: s for s in data["screens"]}
    order = [s["id"] for s in data["screens"]]

    def kids(sid: str) -> list[str]:
        return [c for c in screens[sid]["children"] if c in screens]

    depth: dict[str, int] = {}

    def walk(sid: str, d: int) -> None:
        depth[sid] = d
        for c in kids(sid):
            walk(c, d + 1)

    roots = kids("main")
    for r in roots:
        walk(r, 1)
    overlays = meta.get("global_overlay", [])
    for o in overlays:
        if o in screens and o not in depth:
            walk(o, 1)

    lines: list[str] = []
    add = lines.append
    add("# Дерево экранов HMI")
    add("")
    add("> Сгенерировано `python tools/gen_screen_tree.py` из")
    add("> `firmware_hmi/ui_tree/menu_tree.json` — источника истины для HMI.")
    add("> Не редактировать вручную.")
    add("")
    add("Интерактивная версия дерева: [`HMI_SCREEN_TREE.html`](HMI_SCREEN_TREE.html).")
    add("В ней можно выбрать экран и оставить комментарий, есть поиск и выгрузка в")
    add("Markdown. Файл собирает `python tools/gen_screen_tree_html.py`; CI проверяет")
    add("его командой `python3 tools/gen_screen_tree_html.py --check`.")
    add("")
    add("Чтобы открыть страницу, скачайте файл и откройте его в браузере. Сеть не нужна.")
    add("")
    menus = sum(1 for s in data["screens"] if kids(s["id"]))
    leaves = len(data["screens"]) - menus
    add(f"- Разрешение: **{meta['resolution']}**, LVGL: **{meta['lvgl']}**")
    add(f"- Всего экранов: **{len(data['screens'])}** (меню: {menus}, листьев: {leaves})")
    add(f"- Максимальная глубина от `main`: **{max(depth.values()) if depth else 0}**")
    add(f"- Корневые разделы: {', '.join('`%s`' % r for r in roots)}")
    add(f"- Глобальные оверлеи из шапки: {', '.join('`%s`' % o for o in overlays)}")
    add("")
    add("## Правила")
    add("")
    add("- Вход — короткое нажатие; назад — кнопка в подвале, свайп вправо,")
    add("  удержание 2 с; вперёд — свайп влево.")
    add("- Свайп сверху вниз — шторка быстрого доступа; снизу вверх — переходы.")
    add("- Режим глобальных экранов (`settings`, `params`, `equipment`, `limits`,")
    add("  `alarms`, `journal`, `report`, `recipe_*`) берётся из NVS `ui/mode`.")
    add("- `help` и `calculators` — оверлеи из шапки, в детях `main` их нет.")
    add("")
    add("## Структура")
    add("")
    add("```text")
    add("main")
    for i, r in enumerate(roots):
        render(r, "", i == len(roots) - 1, kids, screens, add)
    add("```")

    add("")
    add("## Экраны по разделам")
    add("")
    add("| Раздел | Экранов | Листьев | Глубина |")
    add("|---|---:|---:|---:|")
    for r in roots:
        ids = subtree(r, kids)
        lv = sum(1 for i in ids if not kids(i))
        add(f"| `{r}` · {screens[r]['title']} | {len(ids)} | {lv} | {max(depth[i] for i in ids)} |")
    add("")
    add("## Все экраны")
    add("")
    add("| id | Заголовок | Родитель | Детей |")
    add("|---|---|---|---:|")
    for sid in order:
        if sid not in depth:
            continue
        s = screens[sid]
        add(f"| `{sid}` | {s['title']} | `{s['parent']}` | {len(kids(sid))} |")
    add("")
    return "\n".join(lines) + "\n"


def subtree(sid: str, kids) -> list[str]:
    out = [sid]
    for c in kids(sid):
        out += subtree(c, kids)
    return out


def render(sid: str, prefix: str, last: bool, kids, screens, add) -> None:
    conn = "└── " if last else "├── "
    add(f"{prefix}{conn}{screens[sid]['title']} (`{sid}`)")
    ch = kids(sid)
    ext = "    " if last else "│   "
    for i, c in enumerate(ch):
        render(c, prefix + ext, i == len(ch) - 1, kids, screens, add)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="проверить без записи")
    args = parser.parse_args(argv)

    data = json.loads(TREE_JSON.read_text(encoding="utf-8"))
    text = build_doc(data)

    if args.check:
        current = OUT_DOC.read_text(encoding="utf-8") if OUT_DOC.exists() else ""
        if current.replace("\r\n", "\n") != text:
            print(f"out of date: {OUT_DOC}", file=sys.stderr)
            return 1
        print(f"ok: {OUT_DOC}")
        return 0

    OUT_DOC.parent.mkdir(parents=True, exist_ok=True)
    OUT_DOC.write_text(text, encoding="utf-8", newline="\n")
    print(f"written {OUT_DOC}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
