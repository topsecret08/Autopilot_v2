#!/usr/bin/env python3
"""
gen_ui.py — генератор LVGL-экранов из ui_tree/menu_tree.json.

На выходе (по умолчанию — рабочее дерево сборки, если оно есть рядом):
  <out>/ui_generated.h
  <out>/ui_generated.c

По умолчанию пишет в ../firmware_hmi_project/main/ui (там лежит
ui_gen_content.c, который эти экраны и рисует). Переопределяется
аргументом --out DIR.

ВНИМАНИЕ: сгенерированные файлы НЕ редактируются вручную.
Меняй menu_tree.json (или make_menu_tree.py) и запускай generator again.
"""

import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TREE = ROOT / "ui_tree" / "menu_tree.json"
PROJECT_UI = ROOT.parent / "firmware_hmi_project" / "main" / "ui"
DEFAULT_OUT = PROJECT_UI if PROJECT_UI.is_dir() else ROOT / "main" / "ui"
OUT_H = DEFAULT_OUT / "ui_generated.h"
OUT_C = DEFAULT_OUT / "ui_generated.c"


def cstr(s: str) -> str:
    return json.dumps(s, ensure_ascii=False)


def enum_name(sid: str) -> str:
    return "UI_GEN_" + sid.upper()


def main():
    out_h, out_c = OUT_H, OUT_C
    # --out DIR позволяет сгенерировать файлы сразу в рабочее дерево
    # (например, firmware_hmi_project/main/ui).
    if "--out" in sys.argv:
        out_dir = Path(sys.argv[sys.argv.index("--out") + 1]).resolve()
        out_h = out_dir / "ui_generated.h"
        out_c = out_dir / "ui_generated.c"

    data = json.loads(TREE.read_text(encoding="utf-8"))
    screens = data["screens"]

    # Стабильный порядок — как в JSON
    ids = [s["id"] for s in screens]
    index = {sid: i for i, sid in enumerate(ids)}
    count = len(screens)

    # Плоский массив детей
    children = []
    child_start = []
    child_count = []
    for s in screens:
        child_start.append(len(children))
        for ch in s["children"]:
            children.append(index[ch])
        child_count.append(len(s["children"]))

    parents = [index[s["parent"]] if s["parent"] in index else -1 for s in screens]

    # Справка и калькуляторы читают контент с SD-карты (ui_docs.c).
    # Все остальные экраны (меню, дашборды, журналы, параметры, отчёты,
    # подготовка, диагностика, система) рисует ui_gen_content.c из реальных
    # данных телеметрии/CAN/SD/NVS по префиксу id — без заглушек.
    docs_help = {"help", "help_current", "help_glossary",
                 "help_safety", "help_about"}
    docs_calc = {"calculators", "calc_strength", "calc_temp",
                 "calc_flow", "calc_units"}

    # ------------------------------------------------------------------ .h
    h = []
    h.append("#pragma once")
    h.append("")
    h.append('#include <stdint.h>')
    h.append('#include "lvgl.h"')
    h.append("")
    h.append("/* ---------------------------------------------------------------")
    h.append(" * СГЕНЕРИРОВАНО tools/gen_ui.py из ui_tree/menu_tree.json.")
    h.append(" * НЕ РЕДАКТИРУЙТЕ ВРУЧНУЮ — изменения будут перезаписаны.")
    h.append(f" * Экранов: {count}. Разрешение: 800x480. LVGL 8.3.")
    h.append(" * --------------------------------------------------------------- */")
    h.append("")
    h.append("typedef enum {")
    for sid in ids:
        h.append(f"    {enum_name(sid)},")
    h.append(f"    UI_GEN_COUNT = {count}")
    h.append("} ui_gen_screen_t;")
    h.append("")
    h.append("/* Создать экран и сделать его активным. */")
    h.append("lv_obj_t *ui_gen_screen_create(ui_gen_screen_t id, lv_event_cb_t on_select);")
    h.append("const char *ui_gen_title(ui_gen_screen_t id);")
    h.append("const char *ui_gen_id_name(ui_gen_screen_t id);")
    h.append("ui_gen_screen_t ui_gen_parent(ui_gen_screen_t id);")
    h.append("int ui_gen_child_count(ui_gen_screen_t id);")
    h.append("ui_gen_screen_t ui_gen_child(ui_gen_screen_t id, int n);")
    h.append("int ui_gen_find(const char *id_name);")
    h.append("")
    h.append("/* Вызывать 1 раз/сек из main loop для часов в шапке. */")
    h.append("void ui_gen_clock_tick(void);")
    h.append("")
    h.append("/* Если время приходит из телеметрии контроллера. */")
    h.append("void ui_gen_clock_set_epoch(uint32_t epoch);")
    h.append("")
    h.append("/* Включить глобальные иконки ? и fx в шапке. */")
    h.append("void ui_gen_init_overlays(void);")

    # ------------------------------------------------------------------ .c
    c = []
    c.append("/* СГЕНЕРИРОВАНО tools/gen_ui.py — НЕ РЕДАКТИРОВАТЬ ВРУЧНУЮ. */")
    c.append('')
    c.append('#include "ui_generated.h"')
    c.append('#include "ui_futuristic.h"')
    c.append('#include "ui_metrics.h"')
    c.append('#include "ui_fonts.h"')
    c.append('#include "ui_docs.h"')
    c.append('#include "ui_gen_content.h"')
    c.append('#include "ui_nav.h"')
    c.append('')
    c.append('#include <stdint.h>')
    c.append('#include "ai/page_predictor.h"')
    c.append('')
    c.append("static const char * const s_titles[] = {")
    for s in screens:
        c.append(f"    {cstr(s['title'])}, /* {s['id']} */")
    c.append("};")
    c.append('')
    c.append("static const char * const s_ids[] = {")
    for sid in ids:
        c.append(f"    {cstr(sid)},")
    c.append("};")
    c.append('')
    c.append("static const int16_t s_parent[] = {")
    for i, p in enumerate(parents):
        c.append(f"    {p}, /* {ids[i]} */")
    c.append("};")
    c.append('')
    c.append("static const uint16_t s_child_start[] = {")
    for i, v in enumerate(child_start):
        c.append(f"    {v}, /* {ids[i]} */")
    c.append("};")
    c.append('')
    c.append("static const uint8_t s_child_count[] = {")
    for i, v in enumerate(child_count):
        c.append(f"    {v}, /* {ids[i]} */")
    c.append("};")
    c.append('')
    c.append("static const uint16_t s_children[] = {")
    for i, v in enumerate(children):
        c.append(f"    {v},")
    c.append("};")
    c.append('')

    c.append("const char *ui_gen_title(ui_gen_screen_t id)")
    c.append("{")
    c.append("    if ((int)id < 0 || (int)id >= UI_GEN_COUNT) return \"\";")
    c.append("    return s_titles[id];")
    c.append("}")
    c.append('')
    c.append("const char *ui_gen_id_name(ui_gen_screen_t id)")
    c.append("{")
    c.append("    if ((int)id < 0 || (int)id >= UI_GEN_COUNT) return \"\";")
    c.append("    return s_ids[id];")
    c.append("}")
    c.append('')
    c.append("ui_gen_screen_t ui_gen_parent(ui_gen_screen_t id)")
    c.append("{")
    c.append("    if ((int)id < 0 || (int)id >= UI_GEN_COUNT) return id;")
    c.append("    int16_t p = s_parent[id];")
    c.append("    return p < 0 ? id : (ui_gen_screen_t)p;")
    c.append("}")
    c.append('')
    c.append("int ui_gen_child_count(ui_gen_screen_t id)")
    c.append("{")
    c.append("    if ((int)id < 0 || (int)id >= UI_GEN_COUNT) return 0;")
    c.append("    return s_child_count[id];")
    c.append("}")
    c.append('')
    c.append("ui_gen_screen_t ui_gen_child(ui_gen_screen_t id, int n)")
    c.append("{")
    c.append("    if ((int)id < 0 || (int)id >= UI_GEN_COUNT) return id;")
    c.append("    if (n < 0 || n >= s_child_count[id]) return id;")
    c.append("    return (ui_gen_screen_t)s_children[s_child_start[id] + n];")
    c.append("}")
    c.append('')
    c.append("int ui_gen_find(const char *name)")
    c.append("{")
    c.append("    if (!name) return -1;")
    c.append("    for (int i = 0; i < UI_GEN_COUNT; i++) {")
    c.append("        if (strcmp(s_ids[i], name) == 0) return i;")
    c.append("    }")
    c.append("    return -1;")
    c.append("}")
    c.append('')

    # Generic screen helpers
    c.append("lv_obj_t *ui_gen_screen_create(ui_gen_screen_t id,")
    c.append("                               lv_event_cb_t on_select)")
    c.append("{")
    c.append("    (void)on_select;")
    c.append("    lv_obj_t *scr = NULL;")
    c.append("    switch (id) {")
    for sid in ids:
        en = enum_name(sid)
        if sid in docs_help:
            c.append(f"        case {en}: scr = ui_docs_help_create(id); break;")
        elif sid in docs_calc:
            c.append(f"        case {en}: scr = ui_docs_calc_create(id); break;")
        else:
            c.append(f"        case {en}: scr = ui_gen_content_create(id); break;")
    c.append("        default: scr = ui_gen_content_create(UI_GEN_MAIN); break;")
    c.append("    }")
    c.append("    if (scr) {")
    c.append("        static hmi_screen_id_t s_prev2 = HMI_SCR_NONE;")
    c.append("        static hmi_screen_id_t s_prev1 = HMI_SCR_NONE;")
    c.append("        static uint32_t s_obs = 0;")
    c.append("        hmi_screen_id_t cur = (hmi_screen_id_t)id;")
    c.append("        hmi_predictor_observe(s_prev2, s_prev1, cur);")
    c.append("        s_prev2 = s_prev1;")
    c.append("        s_prev1 = cur;")
    c.append("        if ((++s_obs % 10U) == 0U) {")
    c.append("            hmi_predictor_train_tick();")
    c.append("        }")
    c.append("        lv_scr_load(scr);")
    c.append("    }")
    c.append("    return scr;")
    c.append("}")
    c.append('')
    c.append("void ui_gen_clock_tick(void)")
    c.append("{")
    c.append("    ui_fut_clock_tick();")
    c.append("}")
    c.append('')
    c.append("void ui_gen_clock_set_epoch(uint32_t epoch)")
    c.append("{")
    c.append("    ui_fut_clock_set_epoch(epoch);")
    c.append("}")
    c.append('')
    c.append("static void gen_overlay_cb(void *ud)")
    c.append("{")
    c.append("    int which = (int)(intptr_t)ud;")
    c.append("    ui_nav_show((ui_target_t){ UI_TARGET_GEN,")
    c.append("        (uint16_t)(which == 0 ? UI_GEN_HELP : UI_GEN_CALCULATORS) });")
    c.append("}")
    c.append('')
    c.append("void ui_gen_init_overlays(void)")
    c.append("{")
    c.append("    ui_fut_set_overlay_cb(gen_overlay_cb);")
    c.append("}")

    # strcmp из string.h
    c.insert(6, '#include <string.h>')

    out_h.write_text("\n".join(h) + "\n", encoding="utf-8")
    out_c.write_text("\n".join(c) + "\n", encoding="utf-8")

    print(f"Generated {count} screens:")
    print(f"  {out_h}")
    print(f"  {out_c}")


if __name__ == "__main__":
    main()
