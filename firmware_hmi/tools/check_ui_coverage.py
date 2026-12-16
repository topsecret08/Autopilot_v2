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
    # Windows CI использует cp1252 для stdout/stderr: кириллица в print()
    # иначе падает с UnicodeEncodeError. Переводим вывод в UTF-8.
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="replace")
    data = json.loads(TREE.read_text(encoding="utf-8"))
    screens = data["screens"]
    ids = [s["id"] for s in screens]
    children = {s["id"]: s["children"] for s in screens}
    src = CONTENT.read_text(encoding="utf-8")
    generated = CONTENT.with_name("ui_generated.c").read_text(encoding="utf-8")
    if len(ids) != len(children):
        raise ValueError("Повторяющийся идентификатор экрана")

    def table(name):
        start = generated.split(f" {name}[] = {{", 1)[1]
        return re.sub(r"/\*.*?\*/", "", start.split("};", 1)[0], flags=re.S)

    def numbers(name):
        return [int(n) for n in re.findall(r"\d+", table(name))]

    if ids != re.findall(r'"([^"]+)"', table("s_ids")):
        raise ValueError("Идентификаторы дерева и прошивки различаются")
    starts, counts, links = map(numbers, ("s_child_start", "s_child_count", "s_children"))
    for i, sid in enumerate(ids):
        actual = [ids[j] for j in links[starts[i]:starts[i] + counts[i]]]
        if actual != children[sid]:
            raise ValueError(f"Другие переходы в прошивке: {sid}")
        if f"case UI_GEN_{sid.upper()}:" not in generated:
            raise ValueError(f"Нет диспетчера экрана: {sid}")

    # Справка и калькуляторы открываются из общей шапки.
    pending = ["main", "help", "calculators"]
    visited = set()
    while pending:
        sid = pending.pop()
        if sid in visited:
            continue
        visited.add(sid)
        pending.extend(children[sid])
    if visited != set(ids):
        raise ValueError(f"Недоступные узлы: {sorted(set(ids) - visited)}")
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

    print("OK: %d экранов, %d переходов дерева. Статическая проверка." %
          (len(visited), sum(counts)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
