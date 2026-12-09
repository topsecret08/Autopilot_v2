#!/usr/bin/env python3
"""Собирает docs/developer/HMI_SCREEN_TREE.html из menu_tree.json.

Один файл: дерево экранов, выбор экрана, статус и комментарий.
Работает без интернета, на компьютере и телефоне.
Комментарии хранятся в браузере (localStorage) и выгружаются в JSON/Markdown.

`--check` проверяет актуальность файла (код 1 при расхождении), без записи.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TREE_JSON = ROOT / "firmware_hmi" / "ui_tree" / "menu_tree.json"
OUT_HTML = ROOT / "docs" / "developer" / "HMI_SCREEN_TREE.html"

TEMPLATE = """<!doctype html>
<html lang="ru">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Дерево экранов HMI — правки</title>
<style>
  :root {
    --bg: #f5f6f8; --panel: #fff; --text: #1c1c1e; --muted: #6b7280;
    --line: #e3e5e9; --accent: #007aff; --warn: #ff9500; --red: #ff3b30;
    --green: #34c759; --radius: 10px;
  }
  @media (prefers-color-scheme: dark) {
    :root {
      --bg: #111214; --panel: #1b1d21; --text: #f2f3f5; --muted: #9aa0a8;
      --line: #2b2e34; --accent: #4aa3ff;
    }
  }
  * { box-sizing: border-box; }
  html, body { margin: 0; padding: 0; }
  body {
    background: var(--bg); color: var(--text);
    font: 15px/1.45 -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, Arial, sans-serif;
    -webkit-text-size-adjust: 100%;
  }
  header {
    position: sticky; top: 0; z-index: 10; background: var(--panel);
    border-bottom: 1px solid var(--line); padding: 10px 14px;
  }
  h1 { font-size: 17px; margin: 0 0 2px; }
  .sub { color: var(--muted); font-size: 12px; }
  .bar { display: flex; flex-wrap: wrap; gap: 8px; margin-top: 10px; }
  input[type=search], select, textarea {
    font: inherit; color: var(--text); background: var(--bg);
    border: 1px solid var(--line); border-radius: 8px; padding: 8px 10px;
  }
  input[type=search] { flex: 1 1 180px; min-width: 0; }
  button {
    font: inherit; color: var(--text); background: var(--panel);
    border: 1px solid var(--line); border-radius: 8px; padding: 8px 12px;
    cursor: pointer;
  }
  button:hover { border-color: var(--accent); }
  button.primary { background: var(--accent); border-color: var(--accent); color: #fff; }
  main {
    display: grid; grid-template-columns: minmax(280px, 1fr) minmax(320px, 1fr);
    gap: 12px; padding: 12px; max-width: 1200px; margin: 0 auto;
    align-items: start;
  }
  .panel {
    background: var(--panel); border: 1px solid var(--line);
    border-radius: var(--radius); padding: 10px;
  }
  .panel h2 { font-size: 14px; margin: 0 0 8px; color: var(--muted); font-weight: 600; }
  #tree { max-height: 68vh; overflow: auto; }
  ul.tree, ul.tree ul { list-style: none; margin: 0; padding: 0; }
  ul.tree ul { margin-left: 14px; border-left: 1px solid var(--line); padding-left: 6px; }
  .node {
    display: flex; align-items: center; gap: 6px;
    padding: 5px 6px; border-radius: 7px; cursor: pointer;
    user-select: none; -webkit-user-select: none;
  }
  .node:hover { background: var(--bg); }
  .node.sel { background: var(--accent); color: #fff; }
  .node.sel .id, .node.sel .cnt { color: #fff; opacity: .85; }
  .tw { width: 16px; text-align: center; color: var(--muted); flex: 0 0 16px; }
  .lbl { flex: 1 1 auto; min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .id { color: var(--muted); font-size: 11px; font-family: ui-monospace, Menlo, Consolas, monospace; }
  .dot { width: 8px; height: 8px; border-radius: 50%; flex: 0 0 8px; }
  .dot.fix { background: var(--warn); }
  .dot.q { background: var(--accent); }
  .dot.ok { background: var(--green); }
  .cnt {
    font-size: 11px; color: var(--muted); background: var(--bg);
    border-radius: 20px; padding: 0 6px;
  }
  .node.sel .cnt { background: rgba(255,255,255,.2); }
  #detail .path { color: var(--muted); font-size: 12px; word-break: break-word; }
  #detail h3 { margin: 6px 0 2px; font-size: 20px; }
  .meta { color: var(--muted); font-size: 12px; margin-bottom: 10px; }
  .meta code { color: var(--text); }
  textarea { width: 100%; min-height: 140px; resize: vertical; }
  .row { display: flex; gap: 8px; align-items: center; flex-wrap: wrap; margin: 8px 0; }
  .row label { color: var(--muted); font-size: 13px; }
  .hint { color: var(--muted); font-size: 12px; }
  .empty { color: var(--muted); padding: 24px 8px; text-align: center; }
  .kids { display: flex; flex-wrap: wrap; gap: 6px; margin: 6px 0 0; }
  .kids button { font-size: 12px; padding: 4px 8px; }
  nav.sections { display: flex; flex-wrap: wrap; gap: 6px; margin-top: 8px; }
  nav.sections button { font-size: 12px; padding: 4px 8px; }
  .only-mobile { display: none; }
  #note { position: fixed; left: 50%; bottom: 18px; transform: translateX(-50%);
    background: var(--text); color: var(--bg); padding: 8px 14px; border-radius: 8px;
    font-size: 13px; opacity: 0; pointer-events: none; transition: opacity .2s; z-index: 50; }
  #note.show { opacity: 1; }
  li { min-width: 0; }
  ul.tree { overflow-x: hidden; }
  @media (max-width: 860px) {
    main { grid-template-columns: 1fr; padding: 8px; }
    header { position: static; padding: 8px 10px; }
    h1 { font-size: 16px; }
    .bar { display: grid; grid-template-columns: 1fr 1fr; gap: 6px; margin-top: 8px; }
    .bar > input[type=search], .bar > select { grid-column: 1 / -1; }
    .only-mobile { display: block; }
    .bar .more { display: none; }
    .bar.show-more .more { display: block; }
    .sub.hint { display: none; }
    .bar button, .bar select, nav.sections button { padding: 6px 8px; font-size: 12px; }
    #tree { max-height: 45vh; }
    #detail textarea { min-height: 120px; }
  }
  @media print {
    header, #treePanel, nav.sections, .bar, #note { display: none !important; }
    main { display: block; }
    .panel { border: 0; }
  }
</style>
</head>
<body>
<header>
  <h1>Дерево экранов HMI — правки</h1>
  <div class="sub hint">Выберите экран, поставьте статус и напишите комментарий. Затем выгрузите JSON — правки можно передать другому.</div>
  <div class="sub" id="stats"></div>
  <div class="bar">
    <input type="search" id="search" placeholder="Поиск по названию или id">
    <select id="filter" title="Фильтр">
      <option value="all">Все экраны</option>
      <option value="notes">Только с комментариями</option>
      <option value="fix">Только «правка»</option>
      <option value="open">Только без статуса</option>
    </select>
    <button id="expandAll" class="more" type="button">Раскрыть всё</button>
    <button id="collapseAll" class="more" type="button">Свернуть</button>
    <button id="exportJson" class="primary" type="button">Выгрузить JSON</button>
    <button id="exportMd" type="button">Выгрузить Markdown</button>
    <button id="importBtn" class="more" type="button">Загрузить JSON</button>
    <input type="file" id="importFile" accept=".json,application/json" hidden>
    <button id="clearAll" class="more" type="button">Очистить всё</button>
    <button id="moreBtn" class="only-mobile" type="button">Ещё</button>
  </div>
  <nav class="sections" id="sections"></nav>
</header>
<main>
  <section class="panel" id="treePanel">
    <h2>Экраны</h2>
    <div id="tree"></div>
  </section>
  <section class="panel" id="detail">
    <div class="empty">Выберите экран в дереве.</div>
  </section>
</main>
<div id="note"></div>
<script>
const TREE = __DATA__;
const KEY = "automatika.hmi.screenReview.v1";
const screens = {};
TREE.screens.forEach(s => { screens[s.id] = s; });

function loadStore() {
  try {
    const raw = localStorage.getItem(KEY);
    return raw ? JSON.parse(raw) : {};
  } catch (e) {
    return {};
  }
}
let store = loadStore();
let storageOk = true;
try { localStorage.setItem(KEY + ".test", "1"); localStorage.removeItem(KEY + ".test"); }
catch (e) { storageOk = false; store = loadStore(); }

let selected = null;
let expanded = new Set([TREE.meta.root || "main"]);
let query = "";
let filterMode = "all";

function noteOf(id) { return store[id] || null; }
function noteText(id) { const n = noteOf(id); return n && n.text ? n.text : ""; }
function noteStatus(id) { const n = noteOf(id); return n && n.status ? n.status : ""; }
function hasNote(id) { const n = noteOf(id); return !!(n && ((n.text && n.text.trim()) || n.status)); }

function kids(id) {
  const s = screens[id];
  if (!s) return [];
  return s.children.filter(c => screens[c]);
}
function subtreeCount(id) {
  let n = hasNote(id) ? 1 : 0;
  kids(id).forEach(c => { n += subtreeCount(c); });
  return n;
}
function roots() {
  const all = TREE.screens.map(s => s.id);
  return all.filter(id => !screens[id].parent || !screens[screens[id].parent]);
}
function pathOf(id) {
  const out = [];
  let cur = id;
  while (cur && screens[cur]) { out.unshift(cur); cur = screens[cur].parent; }
  return out;
}
function leafCount(id) {
  const k = kids(id);
  if (!k.length) return 1;
  return k.reduce((a, c) => a + leafCount(c), 0);
}

function selfOk(id) {
  const s = screens[id];
  if (query) {
    const q = query.toLowerCase();
    if (!(s.title.toLowerCase().includes(q) || s.id.toLowerCase().includes(q))) return false;
  }
  if (filterMode === "fix") return noteStatus(id) === "fix";
  if (filterMode === "open") return !noteStatus(id);
  return true;
}
// Элемент показываем, если он сам подходит или подходит кто-то из детей.
function visible(id) {
  if (filterMode === "notes") return subtreeCount(id) > 0;
  return selfOk(id) || kids(id).some(visible);
}

function toast(msg) {
  const n = document.getElementById("note");
  n.textContent = msg;
  n.classList.add("show");
  clearTimeout(toast._t);
  toast._t = setTimeout(() => n.classList.remove("show"), 1800);
}

function save() {
  if (!storageOk) { toast("Браузер не даёт сохранить. Выгрузите JSON."); return; }
  try { localStorage.setItem(KEY, JSON.stringify(store)); }
  catch (e) { toast("Не удалось сохранить. Выгрузите JSON."); }
}

function setNote(id, patch) {
  const cur = store[id] || { status: "", text: "" };
  const next = Object.assign({}, cur, patch);
  next.updated = new Date().toISOString();
  if (!next.status && !(next.text && next.text.trim())) delete store[id];
  else store[id] = next;
  save();
}

function dotHtml(id) {
  const st = noteStatus(id);
  if (st === "fix") return '<span class="dot fix"></span>';
  if (st === "q") return '<span class="dot q"></span>';
  if (st === "ok") return '<span class="dot ok"></span>';
  if (noteText(id).trim()) return '<span class="dot q"></span>';
  return '<span class="dot"></span>';
}

function renderTree() {
  const box = document.getElementById("tree");
  box.innerHTML = "";
  const ul = document.createElement("ul");
  ul.className = "tree";
  const list = roots().filter(visible);
  if (!list.length) {
    box.innerHTML = '<div class="empty">Ничего не найдено.</div>';
    return;
  }
  list.forEach(id => ul.appendChild(nodeEl(id)));
  box.appendChild(ul);
  updateStats();
}

function nodeEl(id) {
  const s = screens[id];
  const ch = kids(id).filter(visible);
  const li = document.createElement("li");
  const row = document.createElement("div");
  row.className = "node" + (id === selected ? " sel" : "");
  row.dataset.id = id;
  const open = expanded.has(id) || (query && ch.length);
  row.innerHTML =
    '<span class="tw">' + (kids(id).length ? (open ? "▾" : "▸") : "") + "</span>" +
    dotHtml(id) +
    '<span class="lbl">' + esc(s.title) + ' <span class="id">' + esc(s.id) + "</span></span>" +
    (subtreeCount(id) ? '<span class="cnt">' + subtreeCount(id) + "</span>" : "");
  row.addEventListener("click", ev => {
    if (ev.target.classList.contains("tw")) {
      if (expanded.has(id)) expanded.delete(id); else expanded.add(id);
      renderTree();
      return;
    }
    select(id);
  });
  li.appendChild(row);
  if (open && ch.length) {
    const sub = document.createElement("ul");
    ch.forEach(c => sub.appendChild(nodeEl(c)));
    li.appendChild(sub);
  }
  return li;
}

function esc(s) {
  return String(s).replace(/[&<>"]/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[c]));
}

function select(id) {
  selected = id;
  const p = pathOf(id).slice(0, -1);
  p.forEach(a => expanded.add(a));
  expanded.add(id);
  renderTree();
  renderDetail();
  if (window.innerWidth <= 860) {
    document.getElementById("detail").scrollIntoView({ behavior: "smooth", block: "start" });
  }
}

function renderDetail() {
  const box = document.getElementById("detail");
  if (!selected || !screens[selected]) {
    box.innerHTML = '<div class="empty">Выберите экран в дереве.</div>';
    return;
  }
  const s = screens[selected];
  const st = noteStatus(selected);
  const text = noteText(selected);
  const ch = kids(s.id);
  const crumb = pathOf(s.id).map((id, i, arr) =>
    i === arr.length - 1 ? esc(screens[id].title) : esc(screens[id].title) + " → "
  ).join("");
  box.innerHTML =
    '<div class="path">' + crumb + "</div>" +
    "<h3>" + esc(s.title) + "</h3>" +
    '<div class="meta">id: <code>' + esc(s.id) + "</code> · родитель: <code>" +
      esc(s.parent || "—") + "</code> · тип: " + esc(s.kind || "leaf") +
      (ch.length ? " · детей: " + ch.length + " · листьев: " + leafCount(s.id) : "") +
      (s.manual ? " · manual: " + esc(s.manual) : "") +
    "</div>" +
    '<div class="row"><label for="status">Статус</label>' +
      '<select id="status">' +
        '<option value="">без статуса</option>' +
        '<option value="fix">правка</option>' +
        '<option value="q">вопрос</option>' +
        '<option value="ok">готово</option>' +
      "</select>" +
      '<span class="hint" id="saved"></span></div>' +
    '<textarea id="comment" placeholder="Что исправить или уточнить на этом экране…"></textarea>' +
    '<div class="row"><span class="hint">Сохраняется в этом браузере автоматически.</span></div>' +
    (ch.length ? '<h2>Дочерние экраны</h2><div class="kids">' +
      ch.map(c => '<button type="button" data-go="' + esc(c) + '">' + esc(screens[c].title) + "</button>").join("") +
      "</div>" : "");

  const sel = document.getElementById("status");
  sel.value = st;
  sel.addEventListener("change", () => {
    setNote(selected, { status: sel.value });
    document.getElementById("saved").textContent = "сохранено";
    renderTree();
  });
  const ta = document.getElementById("comment");
  ta.value = text;
  let t;
  ta.addEventListener("input", () => {
    clearTimeout(t);
    t = setTimeout(() => {
      setNote(selected, { text: ta.value });
      document.getElementById("saved").textContent = "сохранено";
      renderTree();
    }, 350);
  });
  box.querySelectorAll("[data-go]").forEach(b =>
    b.addEventListener("click", () => select(b.dataset.go)));
}

function updateStats() {
  const total = TREE.screens.length;
  const noted = TREE.screens.filter(s => hasNote(s.id)).length;
  const fix = TREE.screens.filter(s => noteStatus(s.id) === "fix").length;
  const ok = TREE.screens.filter(s => noteStatus(s.id) === "ok").length;
  document.getElementById("stats").textContent =
    total + " экранов · с комментарием: " + noted + " · правка: " + fix + " · готово: " + ok +
    (storageOk ? "" : " · сохранение в браузере недоступно");
}

function renderSections() {
  const nav = document.getElementById("sections");
  nav.innerHTML = "";
  kids("main").forEach(id => {
    const b = document.createElement("button");
    b.type = "button";
    b.textContent = screens[id].title;
    b.addEventListener("click", () => { expanded.add("main"); expanded.add(id); select(id); });
    nav.appendChild(b);
  });
}

function stamp() {
  const d = new Date();
  const p = n => String(n).padStart(2, "0");
  return d.getFullYear() + "-" + p(d.getMonth() + 1) + "-" + p(d.getDate()) +
    "_" + p(d.getHours()) + "-" + p(d.getMinutes());
}

function download(name, text, type) {
  const blob = new Blob([text], { type: type });
  const a = document.createElement("a");
  a.href = URL.createObjectURL(blob);
  a.download = name;
  document.body.appendChild(a);
  a.click();
  setTimeout(() => { URL.revokeObjectURL(a.href); a.remove(); }, 1000);
}

function exportJson() {
  const data = { tool: "HMI screen review", version: 1, exported: new Date().toISOString(), screens: store };
  download("hmi_screen_review_" + stamp() + ".json", JSON.stringify(data, null, 2), "application/json");
  toast("JSON выгружен");
}

function exportMd() {
  const lines = [];
  lines.push("# Правки по экранам HMI", "");
  lines.push("Выгружено: " + new Date().toLocaleString("ru-RU"), "");
  const label = v => ({ fix: "правка", q: "вопрос", ok: "готово" }[v] || "—");
  const ids = TREE.screens.map(s => s.id).filter(hasNote);
  if (!ids.length) lines.push("Пока нет комментариев.");
  const byRoot = {};
  ids.forEach(id => {
    const p = pathOf(id);
    const root = p[0] || "—";
    (byRoot[root] = byRoot[root] || []).push(id);
  });
  Object.keys(byRoot).forEach(root => {
    lines.push("## " + (screens[root] ? screens[root].title : root) + " (`" + root + "`)", "");
    byRoot[root].forEach(id => {
      lines.push("- **" + screens[id].title + "** (`" + id + "`) — " + label(noteStatus(id)));
      (noteText(id) || "").split("\\n").forEach(t => { if (t.trim()) lines.push("  " + t.trim()); });
    });
    lines.push("");
  });
  download("hmi_screen_edits_" + stamp() + ".md", lines.join("\\n"), "text/markdown");
  toast("Markdown выгружен");
}

document.getElementById("moreBtn").addEventListener("click", () => {
  const bar = document.getElementById("moreBtn").closest(".bar");
  bar.classList.toggle("show-more");
});
document.getElementById("search").addEventListener("input", e => {
  query = e.target.value.trim();
  renderTree();
});
document.getElementById("filter").addEventListener("change", e => {
  filterMode = e.target.value;
  renderTree();
});
document.getElementById("expandAll").addEventListener("click", () => {
  TREE.screens.forEach(s => expanded.add(s.id));
  renderTree();
});
document.getElementById("collapseAll").addEventListener("click", () => {
  expanded = new Set(["main"]);
  renderTree();
});
document.getElementById("exportJson").addEventListener("click", exportJson);
document.getElementById("exportMd").addEventListener("click", exportMd);
document.getElementById("importBtn").addEventListener("click", () => {
  document.getElementById("importFile").click();
});
document.getElementById("importFile").addEventListener("change", ev => {
  const f = ev.target.files[0];
  if (!f) return;
  const r = new FileReader();
  r.onload = () => {
    try {
      const data = JSON.parse(r.result);
      const src = data.screens || data;
      let n = 0;
      Object.keys(src).forEach(id => {
        if (!screens[id]) return;
        const v = src[id] || {};
        if (v.status || v.text) { store[id] = v; n++; }
      });
      save(); renderTree(); renderDetail(); updateStats();
      toast("Загружено записей: " + n);
    } catch (e) { toast("Не удалось прочитать JSON"); }
  };
  r.readAsText(f);
  ev.target.value = "";
});
document.getElementById("clearAll").addEventListener("click", () => {
  if (!confirm("Удалить все комментарии и статусы?")) return;
  store = {};
  save(); renderTree(); renderDetail();
  toast("Очищено");
});

expanded.add("main");
renderSections();
renderTree();
if (TREE.screens.length) select("main");
</script>
</body>
</html>
"""


def build_html(data: dict) -> str:
    payload = json.dumps(data, ensure_ascii=False, separators=(",", ":"))
    payload = payload.replace("</", "<\\/")
    return TEMPLATE.replace("__DATA__", payload)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="проверить без записи")
    args = parser.parse_args(argv)

    data = json.loads(TREE_JSON.read_text(encoding="utf-8"))
    if "main" in {s["id"] for s in data["screens"]}:
        data["meta"] = dict(data.get("meta", {}), root="main")
    html = build_html(data)

    if args.check:
        current = OUT_HTML.read_text(encoding="utf-8") if OUT_HTML.exists() else ""
        if current.replace("\r\n", "\n") != html:
            print(f"out of date: {OUT_HTML}", file=sys.stderr)
            return 1
        print(f"ok: {OUT_HTML}")
        return 0

    OUT_HTML.parent.mkdir(parents=True, exist_ok=True)
    OUT_HTML.write_text(html, encoding="utf-8", newline="\n")
    print(f"written {OUT_HTML}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
