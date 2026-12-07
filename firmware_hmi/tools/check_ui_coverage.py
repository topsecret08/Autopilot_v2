#!/usr/bin/env python3
"""
check_ui_coverage.py — проверяет, что каждый экран проектного дерева
(ui_tree/menu_tree.json) реально отрисовывается ui_gen_content.c,
а не падает в пустое меню/заглушку.

Правила ui_gen_content_create():
  * узел с детьми      -> create_menu(id)
  * префиксы семейств  -> create_*()
  * явные strcmp       -> create_*()
  * документы (help/calc) -> ui_docs_*.c (в генераторе)

Запуск: python tools/check_ui_coverage.py
"""

import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TREE = ROOT / "ui_tree" / "menu_tree.json"
CONTENT = ROOT.parent / "firmware_hmi_project" / "main" / "ui" / "ui_gen_content.c"

PREFIXES = [
    "dash_", "charts_", "journal_", "alarms_", "report_", "params_",
    "equipment_", "limits_", "recipe_load_", "recipe_save_", "recipe_io_",
]
DOCS = {
    "help", "help_current", "help_glossary", "help_safety", "help_about",
    "calculators", "calc_strength", "calc_temp", "calc_flow", "calc_units",
}


def main() -> int:
    data = json.loads(TREE.read_text(encoding="utf-8"))
    screens = data["screens"]
    children = {s["id"]: s["children"] for s in screens}
    src = CONTENT.read_text(encoding="utf-8")
    explicit = set(re.findall(r'strcmp\(n,\s*"([a-z0-9_]+)"\)', src))

    missing = []
    for s in screens:
        sid = s["id"]
        if sid in DOCS or children[sid]:
            continue
        if sid.startswith(tuple(PREFIXES)) or sid in explicit:
            continue
        missing.append(sid)

    if missing:
        print("Нет рендера для %d экранов:" % len(missing))
        for sid in missing:
            print("  " + sid)
        return 1

    print("OK: все %d экранов дерева имеют рендер" % len(screens))
    return 0


if __name__ == "__main__":
    sys.exit(main())
