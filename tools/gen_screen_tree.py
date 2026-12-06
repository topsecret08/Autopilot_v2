#!/usr/bin/env python3
"""Дерево экранов HMI: фактическая навигация и проектное дерево menu_tree.json.

Источники:
  * firmware_hmi/ui_tree/menu_tree.json — 216 экранов, родители и дети;
  * main/ui/ui_screen_menu.c и main/main.c — корневые плитки и переходы;
  * main/ui/ui_screen_modes.c — плитки режимов и нижний ряд навигации.

Результат: docs/developer/HMI_SCREEN_TREE.md.

`--check` не пишет файл, а завершается с кодом 1, если документ устарел
(удобно для CI).
"""

from __future__ import annotations

import argparse
import json
import sys
from datetime import date
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TREE_JSON = ROOT / "firmware_hmi" / "ui_tree" / "menu_tree.json"
OUT_DOC = ROOT / "docs" / "developer" / "HMI_SCREEN_TREE.md"

# Корневые плитки ui_screen_menu.c: (подпись, обработчик, файл экрана, id экрана).
ROOT_TILES = [
    ("Управление", "WORK", "ui_screen_rectification.c", "work_rectification"),
    ("Параметры", "PARAMS", "ui_screen_params.c", None),
    ("Рецепты", "RECIPES", "ui_screen_recipes.c", None),
    ("Профили", "PROFILES", "ui_screen_profiles.c", None),
    ("PID", "PID", "ui_screen_pid.c", None),
    ("OTA", "OTA", "ui_screen_ota.c", None),
    ("Сеть", "NET", "ui_screen_net.c", None),
    ("Режимы", "MODES", "ui_screen_modes.c", None),
]

# Рабочие экраны, которые рисует gen_make_screen() (меню из 5 вкладок).
GEN_WORK_MENUS = [
    "work_distillation", "work_beer", "work_pvk", "work_nbk",
    "work_vacuum", "work_double", "work_fermentation",
]

MANUAL_FILES = {
    "main": "`main/ui/ui_screen_menu.c`",
    "work_rectification": "`main/ui/ui_screen_rectification.c`",
    "preparation": "`main/ui/ui_screens_modes.c`",
    "diagnostics": "`main/ui/ui_screens_modes.c`",
    "system": "`main/ui/ui_screens_modes.c`",
}

MODE_SCREENS = [
    ("Дистилляция", "work_distillation", "генерируемый, 5 вкладок"),
    ("Ректификация", "work_rectification", "ручной, ui_screen_rectification.c"),
    ("Пивоварня", "work_beer", "генерируемый"),
    ("ПВК", "work_pvk", "генерируемый"),
    ("НБК", "work_nbk", "генерируемый"),
    ("Вакуум", "work_vacuum", "генерируемый"),
    ("Двойная", "work_double", "генерируемый"),
    ("Габриэль", "work_double", "алиас двойной перегонки"),
    ("Брожение", "work_fermentation", "генерируемый"),
]


def build_doc(data: dict) -> str:
    meta = data["meta"]
    screens = {s["id"]: s for s in data["screens"]}
    overlays = meta.get("global_overlay", [])

    def kids(sid: str):
        return [c for c in screens[sid]["children"] if c in screens]

    depth = {}

    def walk(sid: str, d: int):
        depth[sid] = d
        for c in kids(sid):
            walk(c, d + 1)

    walk("main", 0)
    for o in overlays:
        walk(o, 1)

    def subtree_ids(sid: str):
        out = [sid]
        for c in kids(sid):
            out += subtree_ids(c)
        return out

    def marker(sid: str) -> str:
        if screens[sid].get("manual"):
            return "  ← ручной экран"
        if not kids(sid):
            return "  · заглушка"
        return ""

    def render(sid: str, prefix: str = "", is_last: bool = True):
        s = screens[sid]
        conn = "└── " if is_last else "├── "
        lines = ["%s%s%s `%s`%s" % (prefix, conn, s["title"], sid, marker(sid))]
        ch = kids(sid)
        ext = "    " if is_last else "│   "
        for i, c in enumerate(ch):
            lines += render(c, prefix + ext, i == len(ch) - 1)
        return lines

    rows = []
    for top in overlays + kids("main"):
        ids = subtree_ids(top)
        leaves = sum(1 for i in ids if not kids(i))
        rows.append((screens[top]["title"], top, len(ids), len(ids) - leaves,
                     leaves, max(depth[i] for i in ids)))

    reachable = ["main", "modes", "preparation", "diagnostics", "system",
                 "help", "calculators", "work_rectification"]
    for _, _, _, sid in ROOT_TILES:
        if sid:
            reachable.append(sid)
    for sid in GEN_WORK_MENUS:
        reachable.append(sid)
        reachable += kids(sid)
    for o in overlays:
        reachable += kids(o)
    reachable = sorted(set(reachable))
    unreachable = sorted(set(screens) - set(reachable))

    L = []
    A = L.append
    A("# Дерево экранов HMI")
    A("")
    A("> Сгенерировано `python tools/gen_screen_tree.py` из")
    A("> `firmware_hmi/ui_tree/menu_tree.json` — источника истины для навигации HMI.")
    A("> Код экранов генерируется `tools/gen_ui.py` в `main/ui/ui_generated.c`.")
    A("")
    A("- Разрешение: **%s**, LVGL: **%s**" % (meta["resolution"], meta["lvgl"]))
    A("- Всего экранов: **%d** (меню: %d, листьев: %d)" % (
        len(screens),
        sum(1 for s in data["screens"] if kids(s["id"])),
        sum(1 for s in data["screens"] if not kids(s["id"]))))
    A("- Максимальная глубина: **%d** уровней от `main`" % max(depth.values()))
    A("- Ручных экранов: **%d**, остальные — сгенерированные меню и заглушки" %
      sum(1 for s in data["screens"] if s.get("manual")))
    A("- Реально достижимо из прошивки: **%d** экранов из `menu_tree.json` "
      "(+ 6 ручных вне JSON), не подключено: **%d**" %
      (len(reachable), len(unreachable)))
    A("")
    A("## Навигация")
    A("")
    A("- Вход: %s · Назад: %s · Энкодер: %s" % (
        meta["navigation"]["enter"], meta["navigation"]["back"],
        "да" if meta["navigation"]["encoder"] else "нет"))
    A("- Кнопка «назад» ведёт к `parent` экрана; у `main` возврата нет.")
    A("- `help` и `calculators` — глобальные оверлеи из шапки, поэтому в списке")
    A("  детей `main` их нет.")
    A("")
    A("## Фактическая навигация (что прошито сейчас)")
    A("")
    A("Корень — `ui_screen_menu_create()`: сетка 4×2 из восьми плиток. Состав плиток")
    A("задан в `ui_screen_menu.c`, обработчик `on_menu_select()` в `main/main.c`")
    A("превращает плитку в экран.")
    A("")
    A("```text")
    A("ГЛАВНОЕ МЕНЮ  (main, ручной · ui_screen_menu.c)")
    for i, (title, item, fname, sid) in enumerate(ROOT_TILES):
        conn = "└──" if i == len(ROOT_TILES) - 1 else "├──"
        dest = " → `%s` (%s)" % (sid, fname) if sid else " (%s)" % fname
        A("%s %s%s" % (conn, title, dest))
    A("")
    A("Внутри «Режимы» (ui_screen_modes.c):")
    A("├── короткий тап по режиму → рабочий экран")
    for i, (title, sid, note) in enumerate(MODE_SCREENS):
        conn = "│   └──" if i == len(MODE_SCREENS) - 1 else "│   ├──"
        A("%s %-12s → %-19s (%s)" % (conn, title, sid, note))
    A("│       └── вкладки: dash_* · charts_* · journal_* · alarms_* · report_*")
    A("├── долгое нажатие по режиму → CAN {\"cmd\":\"start\",\"mode\":\"<id>\"}")
    A("├── ПОДГОТОВКА  → preparation (ручной)")
    A("├── ДИАГНОСТИКА → diagnostics (ручной)")
    A("├── СИСТЕМА     → system      (ручной)")
    A("└── ← НАЗАД В ГЛАВНОЕ МЕНЮ → main")
    A("")
    A("Шапка любого экрана (ui_fut_header):")
    A("├── «?»  → help         (меню, 4 статьи)")
    A("└── «fx» → calculators  (меню, 4 калькулятора)")
    A("```")
    A("")
    A("## Расхождения кода и `menu_tree.json`")
    A("")
    A("- **Корень другой.** В JSON у `main` четыре ветки (`modes`, `preparation`, "
      "`diagnostics`, `system`), в прошивке — восемь плиток. Ветки JSON открываются "
      "не с корня, а из «Режимов» (нижний ряд) и через плитку «Управление».")
    A("- **Узел `mode_*` пропускается.** Тап по режиму сразу открывает `work_*`, "
      "минуя `mode_*` с его `settings_*`/`params_*`/`equipment_*`/`limits_*`/"
      "`recipes_*`. Поэтому вся ветка настроек режима сейчас недостижима.")
    A("- **Дети ручных экранов не подключены.** У `preparation`, `diagnostics`, "
      "`system`, `work_rectification` есть дети в JSON (`prep_*`, `diag_*`, "
      "`sys_*`, `dash_rectification`…), но сами экраны — самостоятельные дашборды "
      "без навигации внутрь.")
    A("- **«Габриэль» есть только в коде.** Девятая плитка режима ведёт на "
      "`work_double`; отдельного узла в JSON нет.")
    A("- **У сгенерированных экранов нет обработчика «назад».** В футере написан "
      "«УДЕРЖАНИЕ 2 С — НАЗАД», но событие не заведено: вернуться можно только "
      "перезагрузкой. У ручных экранов кнопка «назад» работает.")
    A("- **Help/калькуляторы заменяют экран**, а не рисуются поверх: "
      "`gen_overlay_cb()` создаёт новый screen и удаляет старый.")
    A("")
    A("Что не достижимо сейчас (%d экранов): `settings_*`, `params_*`, "
      "`equipment_*`, `limits_*`, `recipes_*`, `recipe_load_*`, `recipe_save_*`, "
      "`recipe_io_*` всех режимов; `mode_*`; дети `preparation`/`diagnostics`/"
      "`system`; `dash_rectification`…`report_rectification`." % len(unreachable))
    A("")
    A("## Проектное дерево (`menu_tree.json`)")
    A("")
    A("### Обзор")
    A("")
    A("```mermaid")
    A("flowchart TD")
    A('    MAIN["%s<br/><code>main</code>"]' % screens["main"]["title"])
    for top in kids("main"):
        A('    MAIN --> %s["%s<br/><code>%s</code>"]' %
          (top.upper(), screens[top]["title"], top))
    for o in overlays:
        A('    MAIN -.оверлей.-> %s["%s<br/><code>%s</code>"]' %
          (o.upper(), screens[o]["title"], o))
    A("```")
    A("")
    A("| Ветка | Экранов | Меню | Листьев | Глубина |")
    A("|---|---:|---:|---:|---:|")
    for title, sid, n, m, l, d in rows:
        A("| %s (`%s`) | %d | %d | %d | %d |" % (title, sid, n, m, l, d))
    A("")
    A("### Полное дерево")
    A("")
    A("Обозначения: `← ручной экран` — отдельный C-файл, `· заглушка` —")
    A("сгенерированная карточка «ЗНАЧЕНИЕ / Данные появятся после подключения")
    A("телеметрии».")
    A("")
    A("```text")
    A("%s `main`" % screens["main"]["title"])
    main_kids = kids("main")
    for i, c in enumerate(main_kids):
        L += render(c, "", i == len(main_kids) - 1)
    A("")
    A("Глобальные оверлеи (из шапки):")
    for i, o in enumerate(overlays):
        L += render(o, "", i == len(overlays) - 1)
    A("```")
    A("")
    A("## Шаблон подэкранов режима")
    A("")
    A("Каждый из 8 режимов даёт одинаковое поддерево из 15 узлов:")
    A("")
    A("| Суффикс id | Назначение |")
    A("|---|---|")
    for suffix, title in [
        ("mode_<mode>", "Экран режима (меню)"),
        ("settings_<mode>", "Настройки режима"),
        ("params_<mode>", "Параметры процесса"),
        ("equipment_<mode>", "Оборудование"),
        ("limits_<mode>", "Ограничения и блокировки"),
        ("recipes_<mode>", "Рецепты"),
        ("recipe_load_<mode>", "Загрузить рецепт"),
        ("recipe_save_<mode>", "Сохранить рецепт"),
        ("recipe_io_<mode>", "Импорт / экспорт"),
        ("work_<mode>", "Рабочий экран"),
        ("dash_<mode>", "Дашборд"),
        ("charts_<mode>", "Графики"),
        ("journal_<mode>", "Журнал"),
        ("alarms_<mode>", "Аварии"),
        ("report_<mode>", "Отчёт"),
    ]:
        A("| `%s` | %s |" % (suffix, title))
    A("")
    A("## Ручные экраны")
    A("")
    A("| Экран | Файл |")
    A("|---|---|")
    for sid, s in screens.items():
        if s.get("manual"):
            A("| %s (`%s`) | %s — %s |" %
              (s["title"], sid, s["manual"], MANUAL_FILES.get(sid, "")))
    A("")
    A("Остальные экраны обслуживает `ui_gen_screen_create()` в "
      "`main/ui/ui_generated.c`.")
    A("")
    A("## Как обновить")
    A("")
    A("```bash")
    A("python tools/gen_screen_tree.py          # пересобрать этот документ")
    A("python tools/gen_screen_tree.py --check  # проверить актуальность (CI)")
    A("```")
    A("")
    A("_Сгенерировано %s._" % date.today().isoformat())

    return "\n".join(L) + "\n"


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true",
                    help="не писать файл, вернуть 1 если документ устарел")
    args = ap.parse_args(argv)

    data = json.loads(TREE_JSON.read_text(encoding="utf-8"))
    text = build_doc(data)

    if args.check:
        if not OUT_DOC.exists():
            print("missing: %s" % OUT_DOC, file=sys.stderr)
            return 1
        # дата генерации не должна ломать проверку
        current = OUT_DOC.read_text(encoding="utf-8")
        norm = lambda s: "\n".join(l for l in s.splitlines()
                                   if not l.startswith("_Сгенерировано "))
        if norm(current) != norm(text):
            print("outdated: %s" % OUT_DOC, file=sys.stderr)
            return 1
        print("ok: %s" % OUT_DOC)
        return 0

    OUT_DOC.write_text(text, encoding="utf-8", newline="\n")
    print("written %s" % OUT_DOC)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
