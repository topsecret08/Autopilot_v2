'use strict';

/* ============================================================
 * HMI · Конструктор экранов (локальное веб-приложение).
 * Схемы: sdcard_src/layouts/<имя>/layout.json + assets/*.png.
 * Версия формата: 2 (см. docs/design/HMI_CUSTOM_LAYOUT.md).
 * ============================================================ */

const SENSORS = [
  { id: 'tc',          name: 'T куба, °C',           def: '%.1f °C',   min: -20, max: 150 },
  { id: 'ts',          name: 'Уставка, °C',          def: '%.1f °C',   min: -20, max: 150 },
  { id: 'm',           name: 'Доп. температура, °C', def: '%.1f °C',   min: -20, max: 150 },
  { id: 'p',           name: 'Мощность, %',          def: '%.0f %%',   min: 0,   max: 100 },
  { id: 'lv',          name: 'Уровень, %',           def: '%u %%',     min: 0,   max: 100 },
  { id: 'stg',         name: 'Стадия',               def: '%s',        min: 0,   max: 11 },
  { id: 'heads',       name: 'Головы, мл',           def: '%lu мл',    min: 0,   max: 100000 },
  { id: 'body',        name: 'Тело, мл',             def: '%lu мл',    min: 0,   max: 100000 },
  { id: 'tails',       name: 'Хвосты, мл',           def: '%lu мл',    min: 0,   max: 100000 },
  { id: 'flow',        name: 'Поток, л/мин',         def: '%.1f л/мин', min: 0,  max: 100 },
  { id: 'baro',        name: 'Давление, мбар',       def: '%.0f мбар', min: 0,   max: 2000 },
  { id: 'pt506_bar',   name: 'PT-506, бар',          def: '%.2f бар',  min: 0,   max: 10 },
  { id: 'elapsed',     name: 'Наработка',            def: '%s',        min: 0,   max: 1e9 },
  { id: 'frac',        name: 'Фракция',              def: '%s',        min: 0,   max: 3 },
  { id: 'alarm_count', name: 'Аварии, шт',           def: '%u',        min: 0,   max: 100 },
];

const STATUSES = [
  { id: 'link',        name: 'Связь CAN',    on: 'СВЯЗЬ ЕСТЬ', off: 'НЕТ СВЯЗИ' },
  { id: 'run',         name: 'Работа',       on: 'РАБОТА',     off: 'ОСТАНОВ' },
  { id: 'pause',       name: 'Пауза',        on: 'ПАУЗА',      off: '—' },
  { id: 'estop',       name: 'E-STOP',       on: 'E-STOP',     off: 'НОРМА' },
  { id: 'alarm_count', name: 'Аварии',       on: 'Аварий: {}', off: 'Норма' },
];

const STAGES = [
  'Ожидание', 'Нагрев', 'Стабилизация', 'Головы', 'Тело', 'Хвосты',
  'Охлаждение', 'Готово', 'Проверка', 'Разгон', 'Работа', 'Ошибка',
];

const ACTIONS = [
  { id: 'start',              name: 'Пуск режима',              confirm: true },
  { id: 'stop',               name: 'Стоп',                     confirm: true },
  { id: 'power',              name: 'Мощность, %',              params: ['value'] },
  { id: 'setpoint',           name: 'Уставка режима',           params: ['mode', 'field', 'value'] },
  { id: 'mode',               name: 'Выбрать режим',            params: ['mode'] },
  { id: 'screen',             name: 'Открыть экран',            params: ['target'] },
  { id: 'actuator_test',      name: 'Проверка исполнителя',      params: ['channel'], confirm: true },
  { id: 'safety_reset',       name: 'Сброс аварий безопасности', confirm: true },
  { id: 'overflow_reset',     name: 'Сброс переполнения',        confirm: true },
  { id: 'boost_start',        name: 'Разгон: старт',             confirm: true },
  { id: 'boost_stop',         name: 'Разгон: стоп',              confirm: true },
  { id: 'pid_autotune_start', name: 'PID автотюн: старт',        confirm: true },
  { id: 'pid_autotune_stop',  name: 'PID автотюн: стоп',         confirm: true },
  { id: 'reset_mode',         name: 'Сброс уставок режима',      confirm: true },
  { id: 'back',               name: 'Назад' },
];

const MODES = [
  { id: 0, name: 'Дистилляция' }, { id: 1, name: 'Ректификация' },
  { id: 2, name: 'Пивоварня' },   { id: 3, name: 'ПВК' },
  { id: 4, name: 'НБК' },         { id: 5, name: 'Вакуум' },
  { id: 6, name: 'Двойная' },     { id: 8, name: 'Брожение' },
];

const FIELDS = [
  { id: 0,  name: 'Мощность, %',        min: 0,  max: 100, step: 1 },
  { id: 1,  name: 'Отбор, мл/мин',      min: 0,  max: 5000, step: 1 },
  { id: 2,  name: 'T куба, °C',         min: 0,  max: 150, step: 0.1 },
  { id: 3,  name: 'T колонны, °C',      min: 0,  max: 150, step: 0.1 },
  { id: 4,  name: 'ΔT, °C',             min: 0,  max: 30, step: 0.1 },
  { id: 5,  name: 'Стабилизация, с',    min: 0,  max: 7200, step: 1 },
  { id: 8,  name: 'Тело, мл',           min: 0,  max: 100000, step: 1 },
  { id: 9,  name: 'Конец, °C',          min: 0,  max: 150, step: 0.1 },
  { id: 10, name: 'Автопереход',        min: 0,  max: 1, step: 1 },
];

const ACTUATORS = [
  'ТЭН основной (Loncont LSA)',
  'ТЭН разгона (SSR GPA6)',
  'Клапан «Головы» (GPA0)',
  'Клапан «Тело» (GPA1)',
  'Клапан «Хвосты» (GPA2)',
  'Мешалка (GPA3)',
  'Насос охлаждения (GPA4)',
  'Насос флегмы (GPA5)',
  'Дозатор отбора/подачи',
  'Резерв (GPA7)',
];

const PALETTE = [
  { type: 'sensor',   ico: '🌡', cap: 'Датчик',      sub: 'значение' },
  { type: 'status',   ico: '●',  cap: 'Статус',      sub: 'связь/работа' },
  { type: 'button',   ico: '⏺',  cap: 'Кнопка',      sub: 'команда' },
  { type: 'actuator', ico: '⚙',  cap: 'Исполнитель', sub: 'проверка' },
  { type: 'bar',      ico: '▰',  cap: 'Шкала',       sub: 'прогресс' },
  { type: 'chart',    ico: '📈', cap: 'График',      sub: 'история' },
  { type: 'slider',   ico: '🎚', cap: 'Слайдер',     sub: 'мощность' },
  { type: 'input',    ico: '⌨',  cap: 'Ввод',        sub: 'значение' },
  { type: 'alarm',    ico: '🚨', cap: 'Аварии',      sub: 'баннер' },
  { type: 'image',    ico: '🖼', cap: 'Картинка',    sub: 'слой' },
  { type: 'text',     ico: 'T',  cap: 'Текст',       sub: 'подпись' },
  { type: 'rect',     ico: '▭',  cap: 'Панель',      sub: 'фон/рамка' },
];

const MODE_TABS = [
  { key: 'distill', name: 'Дистилляция' },
  { key: 'rectify', name: 'Ректификация' },
  { key: 'beer',    name: 'Пивоварня' },
  { key: 'pvk',     name: 'ПВК' },
  { key: 'nbk',     name: 'НБК' },
  { key: 'vacuum',  name: 'Вакуум' },
  { key: 'double',  name: 'Двойная' },
  { key: 'ferment', name: 'Брожение' },
];

const SHAPES = [
  { value: 'rounded', label: 'Скруглённая' },
  { value: 'rect',    label: 'Прямоугольник' },
  { value: 'pill',    label: 'Таблетка' },
  { value: 'circle',  label: 'Круг' },
];

const FONTS = [12, 14, 16, 18, 20, 24, 28, 32];
const COLORS = ['#0B1118', '#121D2A', '#1E90FF', '#22D3EE', '#22C55E', '#F59E0B', '#EF4444', '#FFFFFF', '#8FA3BF'];
const TAGS = ['', '#22D3EE', '#22C55E', '#F59E0B', '#EF4444', '#A78BFA', '#8FA3BF'];
const AUTOSAVE_KEY = 'hmi.autosave.v2';

let SCREENS = [];
let LAYOUTS = [];
let LAYOUT_INDEX = { modes: {} };

const state = {
  layout: null,
  sel: null,
  selSet: new Set(),
  zoom: 1,
  grid: true,
  gridSize: 20,
  snap: 10,
  clip: [],
  mode: 0,
  tabs: [],
  preview: false,
  safeArea: false,
  assets: new Map(),
  activeProject: null,
  collapsed: new Set(),
  layerFilter: '',
  styleClip: null,
  customGuides: [],
  recentColors: [],
  lastColorInput: null,
};
try {
  state.recentColors = JSON.parse(localStorage.getItem('hmi.recentColors.v1') || '[]');
} catch (e) { /* ignore */ }

let snapshotTimer = null;
let autosaveTimer = null;
let previewTimer = null;
let booting = true;
let dirty = false;

const $ = (id) => document.getElementById(id);
const canvas = $('canvas');
const stage = $('stage');
const stageWrap = stage.closest('.stage-wrap');
const sel = $('sel');
const inspector = $('inspector');
const statusBar = $('status');
const coordsBar = $('coords');

const SAMPLE = {
  tc: 78.4, ts: 78.5, m: 77.9, p: 60, lv: 45, stg: 4,
  heads: 250, body: 1200, tails: 80, flow: 1.8, baro: 1013,
  pt506_bar: 0.35, elapsed: 8050, frac: 2, alarm_count: 1,
};
const SIM = Object.assign({}, SAMPLE);
let simStart = Date.now();

/* ============================================================
 * Утилиты
 * ============================================================ */

function uid() { return 'l' + Math.random().toString(36).slice(2, 8); }
function esc(s) {
  return String(s == null ? '' : s).replace(/[&<>"]/g, c =>
    ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
}
function clamp(v, lo, hi) { return Math.max(lo, Math.min(hi, v)); }
function sanitizeName(s) {
  return String(s || '').toLowerCase().replace(/[^a-z0-9_-]+/g, '_')
    .replace(/^_+|_+$/g, '').slice(0, 32);
}
function setStatus(text, kind) {
  statusBar.textContent = text;
  statusBar.className = 'status-text' + (kind ? ' ' + kind : '');
}

function showCoords(x, y, w, h) {
  if (!coordsBar) return;
  if (x == null) { coordsBar.textContent = ''; return; }
  coordsBar.textContent = 'X: ' + Math.round(x) + '  Y: ' + Math.round(y) +
    (w != null ? '   ' + Math.round(w) + '×' + Math.round(h) : '');
}
function findSensor(id) { return SENSORS.find(s => s.id === id) || SENSORS[0]; }
function findStatus(id) { return STATUSES.find(s => s.id === id) || STATUSES[0]; }

function newLayout(name) {
  return {
    version: 2, name: name || 'my_screen',
    canvas: { w: 800, h: 480, bg: '#0B1118', safe: false },
    layers: [],
  };
}

function normalizeLayout(l) {
  if (!l || typeof l !== 'object') return newLayout();
  l.version = 2;
  l.canvas = l.canvas || { w: 800, h: 480, bg: '#0B1118' };
  l.canvas.w = l.canvas.w || 800;
  l.canvas.h = l.canvas.h || 480;
  l.canvas.bg = l.canvas.bg || '#0B1118';
  l.layers = Array.isArray(l.layers) ? l.layers : [];
  for (const x of l.layers) {
    if (!x.id) x.id = uid();
    x.x = Number(x.x) || 0;
    x.y = Number(x.y) || 0;
    x.w = Math.max(8, Number(x.w) || 100);
    x.h = Math.max(8, Number(x.h) || 40);
    x.opacity = x.opacity == null ? 100 : x.opacity;
  }
  return l;
}

/* ============================================================
 * Предпросмотр: живые значения
 * ============================================================ */

function simTick() {
  if (!state.preview) return;
  const t = (Date.now() - simStart) / 1000;
  SIM.tc = 78.4 + Math.sin(t / 9) * 1.6;
  SIM.m = SIM.tc - 0.6 + Math.sin(t / 13) * 0.3;
  SIM.p = 60 + Math.sin(t / 5) * 4;
  SIM.flow = 1.8 + Math.sin(t / 7) * 0.25;
  SIM.lv = 45 + Math.sin(t / 11) * 3;
  SIM.elapsed = 8050 + Math.floor(t);
  SIM.baro = 1013 + Math.sin(t / 17) * 2;
  SIM.alarm_count = (Math.floor(t / 20) % 4 === 0) ? 1 : 0;
  SIM.heads = 250 + Math.floor(t / 3);
  SIM.body = 1200 + Math.floor(t / 2);
  renderCanvas();
}

function sensorNumber(id) {
  const v = SIM[id];
  return typeof v === 'number' ? v : null;
}

function fmtSensor(l) {
  const s = findSensor(l.sensor);
  let v = SIM[l.sensor];
  let f = l.format || s.def;
  if (v == null) return '—';
  let out = '';
  let idx = 0;
  f = f.replace(/%%/g, '\u0000');
  out = f.replace(/%[-+0-9.]*(?:l|h|ll)?[dsuf]/g, (m) => {
    const kind = m[m.length - 1];
    if (kind === 's') return String(v);
    if (kind === 'f') {
      const dec = (m.match(/\.(\d+)/) || [])[1];
      return Number(v).toFixed(dec == null ? 1 : parseInt(dec, 10));
    }
    return String(Math.round(Number(v) || 0));
  });
  out = out.replace(/\u0000/g, '%');
  return out;
}

function printfValue(fmt, v) {
  let f = String(fmt || '%.1f').replace(/%%/g, '\u0000');
  const out = f.replace(/%[-+0-9.]*(?:l|h|ll)?[dsuf]/g, (m) => {
    const kind = m[m.length - 1];
    if (kind === 's') return String(v);
    if (kind === 'f') {
      const dec = (m.match(/\.(\d+)/) || [])[1];
      return Number(v).toFixed(dec == null ? 1 : parseInt(dec, 10));
    }
    return String(Math.round(Number(v) || 0));
  });
  return out.replace(/\u0000/g, '%');
}

function statusOn(id) {
  if (id === 'estop' || id === 'alarm_count') return SIM.alarm_count > 0;
  if (id === 'run') return true;
  if (id === 'pause') return false;
  return true;
}

function statusText(l) {
  const st = findStatus(l.source);
  const on = statusOn(st.id);
  let txt = on ? (l.on_text || st.on) : (l.off_text || st.off);
  if (st.id === 'alarm_count' && on) txt = txt.replace('{}', SIM.alarm_count);
  return { txt, on, color: on ? (l.on_color || '#22C55E') : (l.off_color || '#F97316') };
}

function thresholdColor(l, v) {
  if (v == null) return l.color || '#FFFFFF';
  if (l.alarm_above != null && Number.isFinite(+l.alarm_above) && v >= +l.alarm_above)
    return l.alarm_color || '#EF4444';
  if (l.warn_above != null && Number.isFinite(+l.warn_above) && v >= +l.warn_above)
    return l.warn_color || '#F59E0B';
  if (l.alarm_below != null && Number.isFinite(+l.alarm_below) && v <= +l.alarm_below)
    return l.alarm_color || '#EF4444';
  if (l.warn_below != null && Number.isFinite(+l.warn_below) && v <= +l.warn_below)
    return l.warn_color || '#F59E0B';
  return l.color || '#FFFFFF';
}

function layerVisible(l) {
  const c = l.show_if;
  if (!c || !c.kind) return true;
  if (c.kind === 'status') return statusOn(c.id) === (c.on !== false);
  const v = sensorNumber(c.id);
  if (v == null) return true;
  const n = Number(c.value) || 0;
  if (c.op === '>') return v > n;
  if (c.op === '<') return v < n;
  if (c.op === '>=') return v >= n;
  if (c.op === '<=') return v <= n;
  return true;
}

/* ============================================================
 * Вкладки режимов, undo/redo, автосохранение
 * ============================================================ */

// Имя схемы = проект + '_' + режим (до 7 символов), а прошивка открывает
// каталог не длиннее 31 символа: поэтому проект ограничен 23 символами.
const PROJECT_MAX = 23;
function projectBase() {
  const el = $('layoutName');
  const base = sanitizeName(el ? el.value : '').slice(0, PROJECT_MAX).replace(/_+$/, '');
  return base || 'my';
}
function currentTab() { return state.tabs[state.mode] || null; }
function undoStack() { const t = currentTab(); return t ? t.undo : []; }
function redoStack() { const t = currentTab(); return t ? t.redo : []; }

function syncNames() {
  const base = projectBase();
  state.tabs.forEach((t, i) => { if (t.auto) t.name = base + '_' + MODE_TABS[i].key; });
  const t = currentTab();
  if (t) state.layout.name = t.name;
}

function stashTab() {
  const t = currentTab();
  if (!t) return;
  t.layout = state.layout;
  t.layout.name = t.name;
}

function updateModeBar() {
  const bar = $('modesBar');
  if (!bar) return;
  bar.innerHTML = '';
  MODE_TABS.forEach((m, i) => {
    const b = document.createElement('button');
    const t = state.tabs[i];
    const used = t && t.layout && t.layout.layers && t.layout.layers.length > 0;
    b.textContent = m.name + (used ? ' •' : '');
    if (i === state.mode) b.classList.add('active');
    b.title = t ? t.name + '.json' : '';
    b.onclick = () => switchMode(i);
    bar.appendChild(b);
  });
}

function switchMode(i) {
  if (i === state.mode || !state.tabs[i]) return;
  stashTab();
  state.mode = i;
  state.sel = null;
  state.selSet = new Set();
  state.layout = state.tabs[i].layout;
  state.layout.name = state.tabs[i].name;
  renderAll();
  updateModeBar();
  updateHistoryButtons();
  if (!state.tabs[i].undo.length) pushHistory();
  setStatus('Режим: ' + MODE_TABS[i].name + ' · ' + state.tabs[i].name + '.json');
}

function resetTabs() {
  const base = projectBase();
  state.tabs = MODE_TABS.map((m) => ({
    key: m.key, auto: true, name: base + '_' + m.key,
    layout: newLayout(base + '_' + m.key),
    undo: [], redo: [], undoTimes: [], redoTimes: [],
  }));
  state.mode = 0;
  state.layout = state.tabs[0].layout;
  state.sel = null;
  state.selSet = new Set();
  updateModeBar();
}

function showHistory() {
  const list = $('historyList');
  list.innerHTML = '';
  const inApp = document.body.classList.contains('apparatus-view');
  const undos = inApp ? app.undo : undoStack();
  const times = inApp ? (app.undoTimes || []) : (currentTab() ? currentTab().undoTimes : []);
  if (!undos.length) {
    list.innerHTML = '<div class="hint-small">История пуста</div>';
  } else {
    for (let i = undos.length - 1; i >= 0; i--) {
      let layers = 0;
      try { layers = (JSON.parse(undos[i]).layers || []).length; } catch (e) { /* ignore */ }
      const b = document.createElement('button');
      b.className = 'history-row';
      const t = times[i] ? new Date(times[i]).toLocaleTimeString('ru-RU') : '';
      b.innerHTML = '<span>#' + (i + 1) + ' · ' + layers + ' слоёв</span><em>' + t + '</em>';
      b.onclick = () => {
        $('historyModal').hidden = true;
        if (inApp) restoreAppHistory(i); else restoreScreenHistory(i);
      };
      list.appendChild(b);
    }
  }
  $('historyModal').hidden = false;
}

function restoreScreenHistory(i) {
  const t = currentTab();
  if (!t || i < 0 || i >= t.undo.length) return;
  const old = t.undo.slice();
  const oldTimes = (t.undoTimes || []).slice();
  const target = old[i];
  t.undo = old.slice(0, i);
  t.undoTimes = oldTimes.slice(0, i);
  t.redo = old.slice(i + 1).reverse();
  t.redoTimes = oldTimes.slice(i + 1).reverse();
  restoreLayout(target);
  setStatus('История: состояние #' + (i + 1), 'ok');
}

function restoreAppHistory(i) {
  if (!app || i < 0 || i >= app.undo.length) return;
  const old = app.undo.slice();
  const oldTimes = (app.undoTimes || []).slice();
  const target = old[i];
  app.undo = old.slice(0, i);
  app.undoTimes = oldTimes.slice(0, i);
  app.redo = old.slice(i + 1).reverse();
  app.redoTimes = oldTimes.slice(i + 1).reverse();
  app.doc = JSON.parse(target);
  $('appName').value = app.doc.name || 'my_apparatus';
  app.sel = null; app.selKind = null; app.pipeStart = null;
  renderApp();
  setStatus('История аппарата: состояние #' + (i + 1), 'ok');
}

function updateHistoryButtons() {
  const u = $('btnUndo'), r = $('btnRedo');
  if (u) u.disabled = undoStack().length === 0;
  if (r) r.disabled = redoStack().length === 0;
}

function pushHistory() {
  const t = currentTab();
  const us = undoStack(), rs = redoStack();
  const s = JSON.stringify(state.layout);
  if (us.length && us[us.length - 1] === s) return;
  us.push(s);
  if (t) { t.undoTimes = t.undoTimes || []; t.undoTimes.push(Date.now()); }
  if (us.length > 100) { us.shift(); if (t) t.undoTimes.shift(); }
  rs.length = 0;
  if (t) { t.redoTimes = t.redoTimes || []; t.redoTimes.length = 0; }
  updateHistoryButtons();
}

function snapshotSoon() {
  dirty = true;
  updateTitle();
  if (snapshotTimer) clearTimeout(snapshotTimer);
  snapshotTimer = setTimeout(() => { snapshotTimer = null; pushHistory(); }, 350);
  scheduleAutosave();
}

function updateTitle() {
  document.title = (dirty ? '* ' : '') + 'HMI · Конструктор';
}

function restoreLayout(s) {
  const t = currentTab();
  state.layout = normalizeLayout(JSON.parse(s));
  if (t) {
    state.layout.name = t.name;
    t.layout = state.layout;
  }
  state.sel = null;
  state.selSet = new Set();
  renderAll();
  updateHistoryButtons();
}

function undo() {
  if (snapshotTimer) { clearTimeout(snapshotTimer); snapshotTimer = null; }
  const t = currentTab();
  const us = undoStack(), rs = redoStack();
  if (!us.length) return;
  rs.push(JSON.stringify(state.layout));
  if (t) { t.redoTimes = t.redoTimes || []; t.redoTimes.push(Date.now()); }
  if (t) { t.undoTimes = t.undoTimes || []; t.undoTimes.pop(); }
  restoreLayout(us.pop());
}
function redo() {
  if (snapshotTimer) { clearTimeout(snapshotTimer); snapshotTimer = null; }
  const t = currentTab();
  const us = undoStack(), rs = redoStack();
  if (!rs.length) return;
  us.push(JSON.stringify(state.layout));
  if (t) { t.undoTimes = t.undoTimes || []; t.undoTimes.push(Date.now()); }
  if (t) { t.redoTimes = t.redoTimes || []; t.redoTimes.pop(); }
  restoreLayout(rs.pop());
}

/* ---------- автосохранение в localStorage ---------- */

function scheduleAutosave() {
  if (booting) return;
  if (autosaveTimer) clearTimeout(autosaveTimer);
  autosaveTimer = setTimeout(() => { autosaveTimer = null; persistAutosave(); }, 800);
}

function blobToDataURL(blob) {
  return new Promise((res, rej) => {
    const r = new FileReader();
    r.onload = () => res(String(r.result));
    r.onerror = () => rej(new Error('read error'));
    r.readAsDataURL(blob);
  });
}

async function persistAutosave() {
  try {
    stashTab();
    const assets = [];
    let bytes = 0;
    for (const [base, a] of state.assets) {
      if (a.kind === 'svg') {
        assets.push({ base, kind: 'svg', text: a.text, w: a.w, h: a.h });
      } else if (bytes < 3 * 1024 * 1024) {
        const url = a.blob ? await blobToDataURL(a.blob)
          : (a.url && a.url.startsWith('data:') ? a.url : '');
        if (url) {
          bytes += url.length;
          assets.push({ base, kind: 'png', url, w: a.w, h: a.h });
        }
      }
    }
    const data = {
      at: Date.now(), base: projectBase(), mode: state.mode,
      safeArea: state.safeArea,
      assets,
      tabs: state.tabs.map(t => ({ name: t.name, auto: t.auto, layout: t.layout })),
    };
    localStorage.setItem(AUTOSAVE_KEY, JSON.stringify(data));
  } catch (e) {
    /* квота или приватный режим — молча продолжаем */
  }
}

async function restoreAutosave() {
  let data;
  try {
    data = JSON.parse(localStorage.getItem(AUTOSAVE_KEY) || 'null');
  } catch (e) { return false; }
  if (!data || !Array.isArray(data.tabs) || !data.tabs.length) return false;
  try {
    state.assets = new Map();
    for (const a of data.assets || []) {
      if (a.kind === 'svg') {
        state.assets.set(a.base, { kind: 'svg', text: a.text, w: a.w, h: a.h,
          url: 'data:image/svg+xml;charset=utf-8,' + encodeURIComponent(a.text) });
      } else if (a.url) {
        const img = await loadImage(a.url);
        state.assets.set(a.base, { kind: 'png', url: a.url,
          w: img.naturalWidth || a.w, h: img.naturalHeight || a.h });
      }
    }
    state.tabs = data.tabs.map((t, i) => ({
      key: MODE_TABS[i] ? MODE_TABS[i].key : 'mode' + i,
      name: t.name, auto: t.auto === true,
      layout: normalizeLayout(t.layout),
      undo: [], redo: [], undoTimes: [], redoTimes: [],
    }));
    while (state.tabs.length < MODE_TABS.length) {
      const i = state.tabs.length;
      const base = data.base || 'my';
      state.tabs.push({ key: MODE_TABS[i].key, auto: true,
        name: base + '_' + MODE_TABS[i].key,
        layout: newLayout(base + '_' + MODE_TABS[i].key),
        undo: [], redo: [], undoTimes: [], redoTimes: [] });
    }
    state.mode = clamp(Number(data.mode) || 0, 0, state.tabs.length - 1);
    state.layout = state.tabs[state.mode].layout;
    state.safeArea = !!data.safeArea;
    $('layoutName').value = data.base || 'my';
    updateModeBar();
    return true;
  } catch (e) {
    return false;
  }
}

/* ============================================================
 * Рендер холста
 * ============================================================ */

function assetUrl(asset) {
  if (!asset) return '';
  const base = asset.replace(/^assets\//, '').replace(/\.(png|svg)$/i, '');
  const a = state.assets.get(base);
  return a ? a.url : '';
}

function alignFlex(a) {
  return a === 'left' ? 'flex-start' : a === 'right' ? 'flex-end' : 'center';
}
function cssRadius(l) {
  if (l.shape === 'pill' || l.shape === 'circle') return '999px';
  if (l.shape === 'rect') return '0';
  return (l.radius == null ? 12 : l.radius) + 'px';
}
function withAlpha(hex, pct) {
  let h = String(hex || '#ffffff').replace('#', '');
  if (h.length === 3) h = h.split('').map(c => c + c).join('');
  const r = parseInt(h.slice(0, 2), 16) || 0;
  const g = parseInt(h.slice(2, 4), 16) || 0;
  const b = parseInt(h.slice(4, 6), 16) || 0;
  const a = clamp(pct == null ? 100 : pct, 0, 100) / 100;
  return 'rgba(' + r + ',' + g + ',' + b + ',' + a + ')';
}
function textStyle(l) {
  const fs = FONTS.includes(+l.font) ? +l.font : 16;
  const color = withAlpha(l.color || '#E6EEF8', l.text_opacity == null ? 100 : l.text_opacity);
  const align = l.align || 'center';
  const valign = l.valign || 'middle';
  const wrap = l.wrap || 'clip';
  return 'font-size:' + fs + 'px;color:' + color +
    ';text-align:' + align +
    ';justify-content:' + (align === 'left' ? 'flex-start' : align === 'right' ? 'flex-end' : 'center') +
    ';align-items:' + (valign === 'top' ? 'flex-start' : valign === 'bottom' ? 'flex-end' : 'center') +
    ';white-space:' + (wrap === 'wrap' ? 'pre-wrap' : 'nowrap') +
    ';text-overflow:' + (wrap === 'dots' ? 'ellipsis' : 'clip') +
    (l.line_space ? ';line-height:' + l.line_space + 'px' : ';line-height:1.15');
}

function makeLayerEl(l) {
  const el = document.createElement('div');
  el.className = 'layer ' + l.type +
    (isSelected(l) ? ' selected' : '') + (l.locked ? ' locked' : '');
  el.dataset.id = l.id;
  el.style.left = (l.x || 0) + 'px';
  el.style.top = (l.y || 0) + 'px';
  el.style.width = (l.w || 10) + 'px';
  el.style.height = (l.h || 10) + 'px';
  el.style.opacity = (l.opacity == null ? 100 : l.opacity) / 100;
  if (l.rot) el.style.transform = 'rotate(' + l.rot + 'deg)';
  if (l.flip_x || l.flip_y) {
    const tr = [];
    if (l.rot) tr.push('rotate(' + l.rot + 'deg)');
    if (l.flip_x) tr.push('scaleX(-1)');
    if (l.flip_y) tr.push('scaleY(-1)');
    el.style.transform = tr.join(' ');
  }
  if (l.hidden || !layerVisible(l)) el.style.display = 'none';
  if (l.border_width) {
    el.style.border = l.border_width + 'px solid ' + (l.border_color || '#223247');
  }

  if (l.type === 'image') {
    el.classList.add('img');
    const url = assetUrl(l.asset);
    el.innerHTML = url
      ? '<img src="' + url + '" alt="">'
      : '<div class="txt" style="color:#8FA3BF;font-size:12px">нет картинки<br>' +
        esc(l.asset || '') + '</div>';
  } else if (l.type === 'sensor') {
    const v = sensorNumber(l.sensor);
    const col = thresholdColor(l, v);
    el.innerHTML =
      (l.label ? '<div class="cap">' + esc(l.label) + '</div>' : '') +
      '<div class="txt" style="' + textStyle(Object.assign({}, l, { color: col })) + '">' +
      esc(fmtSensor(l)) + '</div>';
  } else if (l.type === 'status') {
    const st = statusText(l);
    el.innerHTML = '<div class="txt" style="' + textStyle(Object.assign({}, l, { color: st.color })) +
      '">' + esc(st.txt) + '</div>';
  } else if (l.type === 'button' || l.type === 'actuator') {
    el.style.background = withAlpha(l.color || (l.type === 'actuator' ? '#26313F' : '#1E90FF'),
      l.bg_opacity == null ? 100 : l.bg_opacity);
    el.style.borderRadius = cssRadius(l);
    const tcol = withAlpha(l.text_color || '#FFFFFF', l.text_opacity == null ? 100 : l.text_opacity);
    const cap = l.text || (l.type === 'actuator' ? l.name : 'Кнопка');
    if (l.bind_kind) {
      const val = l.bind_kind === 'status'
        ? esc(l.bind_on || 'ВКЛ')
        : esc(printfValue(l.bind_format || '%.1f', sensorNumber(l.bind_id) ?? 0));
      el.innerHTML =
        '<div class="txt" style="flex-direction:column;gap:1px;font-size:' +
        (l.font || 18) + 'px;color:' + tcol + '">' +
        '<span style="font-size:10px;opacity:.75">' + esc(cap) + '</span>' +
        '<span>' + val + '</span></div>';
    } else {
      el.innerHTML = '<div class="txt" style="font-size:' + (l.font || 18) +
        'px;color:' + tcol + '">' + esc(cap) + '</div>';
    }
  } else if (l.type === 'text') {
    el.innerHTML = '<div class="txt" style="' + textStyle(l) + '">' +
      esc(l.text || 'Текст') + '</div>';
  } else if (l.type === 'rect') {
    el.style.background = withAlpha(l.color || '#121D2A',
      l.bg_opacity == null ? 100 : l.bg_opacity);
    el.style.borderRadius = cssRadius(l);
  } else if (l.type === 'bar') {
    el.style.background = withAlpha(l.bg_color || '#121D2A',
      l.bg_opacity == null ? 100 : l.bg_opacity);
    el.style.borderRadius = cssRadius(l);
    const v = sensorNumber(l.sensor);
    const min = l.min == null ? findSensor(l.sensor).min : +l.min;
    const max = l.max == null ? findSensor(l.sensor).max : +l.max;
    const pct = v == null ? 0 : clamp((v - min) / Math.max(1e-6, max - min) * 100, 0, 100);
    const col = thresholdColor(l, v);
    el.innerHTML =
      '<div class="bar-fill" style="width:' + pct + '%;background:' + col +
      ';border-radius:inherit"></div>' +
      (l.label ? '<div class="bar-cap">' + esc(l.label) + '</div>' : '') +
      (l.show_value ? '<div class="bar-val" style="color:' + col + '">' + esc(fmtSensor(l)) + '</div>' : '');
  } else if (l.type === 'chart') {
    el.style.background = withAlpha(l.bg_color || '#0B1118',
      l.bg_opacity == null ? 100 : l.bg_opacity);
    el.style.borderRadius = cssRadius(l);
    el.innerHTML = chartHtml(l);
  } else if (l.type === 'slider') {
    el.style.background = 'transparent';
    const min = l.min == null ? 0 : +l.min;
    const max = l.max == null ? 100 : +l.max;
    const val = clamp(l.value == null ? min : +l.value, min, max);
    const pct = (val - min) / Math.max(1e-6, max - min) * 100;
    el.innerHTML =
      (l.label ? '<div class="slider-cap">' + esc(l.label) + '</div>' : '') +
      '<div class="slider-track"><div class="slider-fill" style="width:' + pct +
      '%;background:' + (l.color || '#1E90FF') + '"></div>' +
      '<div class="slider-knob" style="left:' + pct + '%"></div></div>' +
      '<div class="slider-val">' + esc(printfValue(l.format || '%.0f', val)) + '</div>';
  } else if (l.type === 'input') {
    const val = l.value == null ? 0 : l.value;
    el.style.background = withAlpha(l.color || '#121D2A', 100);
    el.style.borderRadius = cssRadius(l);
    el.innerHTML = '<div class="input-box"><span>' + esc(printfValue(l.format || '%.0f', val)) +
      '</span><span class="pen">✎</span></div>' +
      (l.label ? '<div class="input-cap">' + esc(l.label) + '</div>' : '');
  } else if (l.type === 'alarm') {
    const n = SIM.alarm_count || 0;
    const on = n > 0;
    el.style.background = withAlpha(on ? (l.color || '#7F1D1D') : (l.normal_color || '#14532D'), 100);
    el.style.borderRadius = cssRadius(l);
    const txt = on
      ? String(l.text || 'АВАРИИ: {}').replace('{}', n)
      : (l.normal_text || 'Норма');
    el.innerHTML = '<div class="txt" style="' + textStyle(Object.assign({}, l,
      { color: on ? '#FFFFFF' : '#BBF7D0' })) + '">' + esc(txt) + '</div>';
  }
  return el;
}

function chartSeries(l) {
  const raw = (Array.isArray(l.series) && l.series.length)
    ? l.series
    : [{ sensor: l.sensor || 'tc', color: l.color || '#22D3EE', label: l.label || '' }];
  return raw.slice(0, 4).map((s, i) => ({
    sensor: s.sensor || 'tc',
    color: s.color || ['#22D3EE', '#F59E0B', '#22C55E', '#A78BFA'][i % 4],
    label: s.label || findSensor(s.sensor || 'tc').name,
  }));
}

function chartHtml(l) {
  const series = chartSeries(l);
  const n = clamp(parseInt(l.points, 10) || 60, 10, 120);
  const min = l.min == null ? findSensor(series[0].sensor).min : +l.min;
  const max = l.max == null ? findSensor(series[0].sensor).max : +l.max;
  const span = Math.max(1e-6, max - min);

  let svg = '<svg viewBox="0 0 100 40" preserveAspectRatio="none" class="chart-svg">';
  if (l.show_stages) {
    const marks = [[0.18, 1], [0.40, 3], [0.62, 4], [0.84, 5]];
    for (let i = 0; i < marks.length; i++) {
      const x = marks[i][0] * 100;
      const st = marks[i][1];
      svg += '<line x1="' + x + '" y1="0" x2="' + x + '" y2="40" stroke="' +
        (l.stage_color || '#F59E0B') + '" stroke-width=".35" stroke-dasharray="1 1.5" opacity=".75"/>' +
        '<text x="' + x + '" y="' + (i % 2 ? 37 : 4.5) +
        '" font-size="2.7" text-anchor="middle" fill="' + (l.stage_color || '#F59E0B') +
        '" opacity=".95">' + esc(STAGES[st] || '') + '</text>';
    }
  }

  for (let k = 0; k < series.length; k++) {
    const s = series[k];
    const phase = k * 1.9 + (l.id || '').length * 0.13;
    const base = sensorNumber(s.sensor);
    const center = base == null ? 0.5 : clamp((base - min) / span, 0.05, 0.95);
    const pts = [];
    for (let i = 0; i < n; i++) {
      const t = i / Math.max(1, n - 1);
      const wave = 0.5 + 0.28 * Math.sin((i + phase) * 0.18) +
        0.07 * Math.sin((i + phase) * 0.61);
      const mix = center * t + wave * (1 - t);
      const y = 38 - clamp(mix, 0, 1) * 36;
      pts.push((t * 100).toFixed(2) + ',' + y.toFixed(2));
    }
    const lastY = 38 - center * 36;
    svg += '<polyline points="' + pts.join(' ') + '" fill="none" stroke="' + s.color +
      '" stroke-width="1.2" vector-effect="non-scaling-stroke"/>' +
      '<circle cx="100" cy="' + lastY.toFixed(2) + '" r="1.5" fill="' + s.color + '"/>';
  }
  svg += '</svg>';

  const legend = (l.legend === false) ? '' :
    '<div class="chart-legend">' + series.map(s =>
      '<span><i style="background:' + s.color + '"></i>' + esc(s.label) + '</span>').join('') +
    '</div>';
  return '<div class="chart-wrap">' + svg + legend + '</div>';
}

function applyGridSize() {
  const g = state.gridSize || 20;
  canvas.style.backgroundSize = g + 'px ' + g + 'px, ' + g + 'px ' + g + 'px, ' +
    (g * 5) + 'px ' + (g * 5) + 'px, ' + (g * 5) + 'px ' + (g * 5) + 'px';
}

function renderCanvas() {
  canvas.innerHTML = '';
  canvas.style.backgroundColor = state.layout.canvas.bg || '#0B1118';
  canvas.classList.toggle('grid', !!state.grid && !state.preview);
  canvas.classList.toggle('pixel', state.zoom >= 2 && !!state.grid && !state.preview);
  applyGridSize();
  for (const l of state.layout.layers) canvas.appendChild(makeLayerEl(l));
  const old = stage.querySelector('.safe-area');
  if (old) old.remove();
  if (state.safeArea || state.layout.canvas.safe) {
    const d = document.createElement('div');
    d.className = 'safe-area';
    stage.appendChild(d);
  }
  clearGuides();
  renderCustomGuides();
  updateSel();
}

/* ---------- выделение ---------- */

function select(id, add) {
  if (!id) {
    state.selSet = new Set();
    state.sel = null;
  } else if (add) {
    if (state.selSet.has(id)) {
      state.selSet.delete(id);
      if (state.sel === id) state.sel = state.selSet.size ? [...state.selSet].pop() : null;
    } else {
      state.selSet.add(id);
      state.sel = id;
    }
  } else {
    state.selSet = new Set([id]);
    state.sel = id;
  }
  renderLayers();
  updateSel();
  renderInspector();
}
function getSel() { return state.layout.layers.find(l => l.id === state.sel) || null; }
function isSelected(l) { return state.selSet.has(l.id); }
function selectedLayers() { return state.layout.layers.filter(isSelected); }

function updateSel() {
  const l = getSel();
  if (!l || state.selSet.size !== 1) { sel.hidden = true; return; }
  sel.hidden = false;
  sel.style.left = l.x + 'px';
  sel.style.top = l.y + 'px';
  sel.style.width = l.w + 'px';
  sel.style.height = l.h + 'px';
  sel.style.transform = 'rotate(' + (l.rot || 0) + 'deg)';
}

/* ---------- направляющие / рамка выделения ---------- */

function clearGuides() {
  const g = $('guides');
  if (!g) return;
  g.querySelectorAll('.guide:not(.custom)').forEach(e => e.remove());
}

function renderCustomGuides() {
  const g = $('guides');
  if (!g) return;
  g.querySelectorAll('.guide.custom').forEach(e => e.remove());
  for (let i = 0; i < state.customGuides.length; i++) {
    const q = state.customGuides[i];
    const d = document.createElement('div');
    d.className = 'guide custom ' + (q.axis === 'x' ? 'v' : 'h');
    d.style[q.axis === 'x' ? 'left' : 'top'] = Math.round(q.pos) + 'px';
    d.title = 'Перетащите; правый клик — удалить';
    d.onpointerdown = (ev) => {
      ev.preventDefault(); ev.stopPropagation();
      const move = (e2) => {
        const r = canvas.getBoundingClientRect();
        q.pos = clamp(q.axis === 'x'
          ? (e2.clientX - r.left) / state.zoom
          : (e2.clientY - r.top) / state.zoom, 0, q.axis === 'x' ? 800 : 480);
        d.style[q.axis === 'x' ? 'left' : 'top'] = Math.round(q.pos) + 'px';
      };
      const up = () => window.removeEventListener('pointermove', move);
      window.addEventListener('pointermove', move);
      window.addEventListener('pointerup', up, { once: true });
    };
    d.oncontextmenu = (ev) => {
      ev.preventDefault();
      state.customGuides.splice(i, 1);
      renderCustomGuides();
    };
    d.ondblclick = () => {
      state.customGuides.splice(i, 1);
      renderCustomGuides();
    };
    g.appendChild(d);
  }
}
function showGuide(axis, pos) {
  const g = $('guides');
  if (!g) return;
  const d = document.createElement('div');
  d.className = 'guide ' + (axis === 'x' ? 'v' : 'h');
  if (axis === 'x') d.style.left = Math.round(pos) + 'px';
  else d.style.top = Math.round(pos) + 'px';
  g.appendChild(d);
}

function bestSnap(values, targets, threshold) {
  let best = null;
  for (const a of values) {
    for (const b of targets) {
      const d = b - a;
      if (Math.abs(d) <= threshold && (!best || Math.abs(d) < Math.abs(best.d))) {
        best = { d, at: b };
      }
    }
  }
  return best;
}

function smartSnap(l, nx, ny, others) {
  const tx = [0, 400, 800];
  const ty = [0, 240, 480];
  for (const o of others) {
    if (o === l || o.hidden) continue;
    tx.push(o.x, o.x + o.w / 2, o.x + o.w);
    ty.push(o.y, o.y + o.h / 2, o.y + o.h);
  }
  for (const q of state.customGuides || []) {
    if (q.axis === 'x') tx.push(q.pos); else ty.push(q.pos);
  }
  const sx = bestSnap([nx, nx + l.w / 2, nx + l.w], tx, 5);
  const sy = bestSnap([ny, ny + l.h / 2, ny + l.h], ty, 5);
  clearGuides();
  if (sx) { nx += sx.d; showGuide('x', sx.at); }
  if (sy) { ny += sy.d; showGuide('y', sy.at); }
  return { x: nx, y: ny, snapped: !!(sx || sy) };
}

function startMarquee(e) {
  if (e.button !== 0 || state.preview) return;
  const p0 = canvasPoint(e);
  const base = e.shiftKey ? new Set(state.selSet) : new Set();
  const box = document.createElement('div');
  box.className = 'marquee';
  stage.appendChild(box);
  const onMove = (ev) => {
    const p = canvasPoint(ev);
    const x = Math.min(p0.x, p.x), y = Math.min(p0.y, p.y);
    const w = Math.abs(p.x - p0.x), h = Math.abs(p.y - p0.y);
    box.style.left = x + 'px'; box.style.top = y + 'px';
    box.style.width = w + 'px'; box.style.height = h + 'px';
    const hit = new Set(base);
    for (const l of state.layout.layers) {
      if (l.hidden || !layerVisible(l)) continue;
      if (l.x < x + w && l.x + l.w > x && l.y < y + h && l.y + l.h > y) hit.add(l.id);
    }
    state.selSet = hit;
    state.sel = hit.size ? [...hit].pop() : null;
    renderCanvas();
    renderLayers();
    renderInspector();
  };
  const onUp = () => {
    box.remove();
    window.removeEventListener('pointermove', onMove);
    updateSel();
    renderInspector();
  };
  window.addEventListener('pointermove', onMove);
  window.addEventListener('pointerup', onUp, { once: true });
  e.preventDefault();
}

/* ============================================================
 * Слои: список, переименование, перетаскивание
 * ============================================================ */

function layerTitle(l) {
  if (l.name) return l.name;
  if (l.type === 'sensor') return findSensor(l.sensor).name;
  if (l.type === 'status') return findStatus(l.source).name;
  if (l.type === 'button') return l.text || 'Кнопка';
  if (l.type === 'actuator') return l.name || 'Исполнитель';
  if (l.type === 'slider') return l.label || 'Слайдер';
  if (l.type === 'bar') return l.label || findSensor(l.sensor).name;
  if (l.type === 'chart') return 'График: ' + findSensor(l.sensor).name;
  if (l.type === 'input') return l.label || 'Поле ввода';
  if (l.type === 'alarm') return 'Баннер аварий';
  if (l.type === 'image') return (l.asset || '').replace(/^assets\//, '');
  if (l.type === 'text') return l.text || 'Текст';
  return l.type;
}

let layerDragId = null;

function renderLayers() {
  const ul = $('layers');
  ul.innerHTML = '';
  const filter = (state.layerFilter || '').trim().toLowerCase();
  let list = state.layout.layers.slice().reverse();
  if (filter) {
    list = list.filter(l => (layerTitle(l) + ' ' + l.type + ' ' + (l.group || ''))
      .toLowerCase().includes(filter));
  }
  const groups = new Map();
  const order = [];
  for (const l of list) {
    const g = l.group || '';
    if (!groups.has(g)) { groups.set(g, []); order.push(g); }
    groups.get(g).push(l);
  }

  for (const g of order) {
    const rows = groups.get(g);
    if (g) {
      const collapsed = state.collapsed.has(g) && !filter;
      const hdr = document.createElement('li');
      hdr.className = 'group-row';
      hdr.innerHTML = '<span class="arrow">' + (collapsed ? '▸' : '▾') + '</span>' +
        '<span class="n">' + esc(g) + '</span><span class="cnt">' + rows.length + '</span>';
      hdr.onclick = (ev) => {
        if (ev.target.classList.contains('arrow')) {
          if (state.collapsed.has(g)) state.collapsed.delete(g);
          else state.collapsed.add(g);
          renderLayers();
        } else {
          selectGroup(g);
        }
      };
      hdr.oncontextmenu = (ev) => {
        ev.preventDefault();
        showCtxMenu(ev.clientX, ev.clientY, groupMenu(g));
      };
      hdr.ondragover = (ev) => { ev.preventDefault(); hdr.classList.add('drop'); };
      hdr.ondragleave = () => hdr.classList.remove('drop');
      hdr.ondrop = (ev) => {
        ev.preventDefault();
        hdr.classList.remove('drop');
        const id = layerDragId || ev.dataTransfer.getData('text/plain');
        if (id) assignLayerGroup(id, g);
      };
      ul.appendChild(hdr);
      if (collapsed) continue;
    }
    for (const l of rows) ul.appendChild(layerRow(l));
  }
}

function layerRow(l) {
  const li = document.createElement('li');
  li.className = (isSelected(l) ? 'active ' : '') + (l.hidden ? 'hidden' : '');
  li.draggable = true;
  li.dataset.id = l.id;
  li.innerHTML = '<span class="t">' + l.type.slice(0, 3) + '</span>' +
    '<span class="n">' + esc(layerTitle(l)) + '</span>' +
    (l.tag ? '<span class="tag" style="background:' + l.tag + '"></span>' : '') +
    '<span class="eye" title="Показать/скрыть">' + (l.hidden ? '○' : '●') + '</span>' +
    '<span class="lock" title="Закрепить">' + (l.locked ? '🔒' : '🔓') + '</span>';
  li.onclick = (ev) => select(l.id, ev.shiftKey || ev.ctrlKey || ev.metaKey);
  li.ondblclick = (ev) => { ev.stopPropagation(); startRename(li, l); };
  li.oncontextmenu = (ev) => {
    ev.preventDefault();
    if (!isSelected(l)) select(l.id);
    showCtxMenu(ev.clientX, ev.clientY, layerMenu(l));
  };
  li.querySelector('.eye').onclick = (ev) => {
    ev.stopPropagation();
    l.hidden = !l.hidden;
    renderCanvas(); renderLayers(); snapshotSoon();
  };
  li.querySelector('.lock').onclick = (ev) => {
    ev.stopPropagation();
    l.locked = !l.locked;
    renderLayers();
  };
  li.ondragstart = (ev) => {
    layerDragId = l.id;
    ev.dataTransfer.effectAllowed = 'move';
    ev.dataTransfer.setData('text/plain', l.id);
  };
  li.ondragover = (ev) => { ev.preventDefault(); li.classList.add('drop'); };
  li.ondragleave = () => li.classList.remove('drop');
  li.ondrop = (ev) => {
    ev.preventDefault();
    li.classList.remove('drop');
    const id = layerDragId || ev.dataTransfer.getData('text/plain');
    if (!id || id === l.id) return;
    const r = li.getBoundingClientRect();
    const rows = [...document.querySelectorAll('#layers li[data-id]')];
    const fromRow = rows.findIndex(x => x.dataset.id === id);
    const toRow = rows.findIndex(x => x.dataset.id === l.id);
    let above = ev.clientY < r.top + r.height / 2;
    if (Math.abs(ev.clientY - (r.top + r.height / 2)) < 3)
      above = fromRow > toRow;
    reorderLayer(id, l.id, above);
  };
  return li;
}

function startRename(li, l) {
  const name = li.querySelector('.n');
  if (!name || name.querySelector('input')) return;
  const old = layerTitle(l);
  const inp = document.createElement('input');
  inp.type = 'text';
  inp.className = 'rename';
  inp.value = l.name || old;
  name.textContent = '';
  name.appendChild(inp);
  inp.focus();
  inp.select();
  let done = false;
  const finish = (save) => {
    if (done) return;
    done = true;
    if (save) {
      l.name = inp.value.trim().slice(0, 40);
      snapshotSoon();
    }
    renderLayers();
    renderInspector();
  };
  inp.onkeydown = (ev) => {
    ev.stopPropagation();
    if (ev.key === 'Enter') { ev.preventDefault(); finish(true); }
    if (ev.key === 'Escape') { ev.preventDefault(); finish(false); }
  };
  inp.onblur = () => finish(true);
}

function assignLayerGroup(id, group) {
  const l = state.layout.layers.find(x => x.id === id);
  if (!l) return;
  l.group = group;
  snapshotSoon();
  renderLayers();
}

function reorderLayer(id, targetId, above) {
  const arr = state.layout.layers;
  const from = arr.findIndex(x => x.id === id);
  const target = arr.find(x => x.id === targetId);
  if (from < 0 || !target) return;
  const l = arr.splice(from, 1)[0];
  let idx = arr.indexOf(target);
  if (above) idx += 1;
  arr.splice(idx, 0, l);
  renderCanvas(); renderLayers(); snapshotSoon();
}

function renameLayer(l) {
  const v = prompt('Имя слоя (видно в списке):', l.name || layerTitle(l));
  if (v == null) return;
  l.name = String(v).slice(0, 40);
  renderLayers(); renderInspector(); snapshotSoon();
}

/* ============================================================
 * Инспектор
 * ============================================================ */

function group(title) {
  const g = document.createElement('div');
  g.className = 'group';
  if (title) g.innerHTML = '<h4>' + esc(title) + '</h4>';
  return g;
}
function row(label, node) {
  const r = document.createElement('div');
  r.className = 'row';
  const lb = document.createElement('label');
  lb.textContent = label;
  r.appendChild(lb);
  r.appendChild(node);
  return r;
}
function rowRange(label, value, onchange) {
  const r = document.createElement('div');
  r.className = 'row';
  const lb = document.createElement('label');
  lb.textContent = label;
  r.appendChild(lb);
  const s = document.createElement('input');
  s.type = 'range'; s.min = 0; s.max = 100; s.value = value;
  const v = document.createElement('span');
  v.className = 'val'; v.textContent = value;
  s.oninput = () => { const n = parseInt(s.value, 10); v.textContent = n; onchange(n); };
  s.onchange = () => {
    if (!document.body.classList.contains('apparatus-view')) snapshotSoon();
  };
  r.appendChild(s); r.appendChild(v);
  return r;
}
function rowCheck(label, checked, onchange) {
  const c = document.createElement('input');
  c.type = 'checkbox'; c.checked = !!checked;
  c.onchange = () => onchange(c.checked);
  return row(label, c);
}
function inpNum(value, onchange, opts) {
  const i = document.createElement('input');
  i.type = 'number';
  i.value = (value == null || Number.isNaN(+value)) ? '' : value;
  if (opts && opts.min != null) i.min = opts.min;
  if (opts && opts.max != null) i.max = opts.max;
  if (opts && opts.step != null) i.step = opts.step;
  i.oninput = () => onchange(i.value === '' ? null : parseFloat(i.value));
  return i;
}
function inpText(value, onchange) {
  const i = document.createElement('input');
  i.type = 'text';
  i.value = value == null ? '' : value;
  i.oninput = () => onchange(i.value);
  return i;
}
function inpArea(value, onchange) {
  const i = document.createElement('textarea');
  i.rows = 2;
  i.value = value == null ? '' : value;
  i.oninput = () => onchange(i.value);
  return i;
}
function rememberColor(hex) {
  if (!/^#[0-9a-f]{6}$/i.test(hex || '')) return;
  state.recentColors = [hex, ...state.recentColors.filter(c => c.toLowerCase() !== hex.toLowerCase())]
    .slice(0, 12);
  try { localStorage.setItem('hmi.recentColors.v1', JSON.stringify(state.recentColors)); }
  catch (e) { /* ignore */ }
  renderRecentPalette();
}

function renderRecentPalette() {
  const el = $('recentPalette');
  if (!el) return;
  el.innerHTML = '';
  for (const c of state.recentColors) {
    const b = document.createElement('button');
    b.className = 'recent-swatch';
    b.style.background = c;
    b.title = c + ' — применить к последнему полю цвета';
    b.onclick = () => {
      const t = state.lastColorInput;
      if (t) {
        t.input.value = c;
        t.onchange(c);
      } else {
        navigator.clipboard && navigator.clipboard.writeText(c);
        setStatus('Цвет скопирован: ' + c, 'ok');
      }
    };
    el.appendChild(b);
  }
}

function inpColor(value, onchange) {
  const wrap = document.createElement('div');
  wrap.className = 'color-field';
  const i = document.createElement('input');
  i.type = 'color';
  i.value = value || '#ffffff';
  i.onfocus = () => { state.lastColorInput = { input: i, onchange }; };
  i.oninput = () => { rememberColor(i.value); onchange(i.value); };
  wrap.appendChild(i);
  const eye = document.createElement('button');
  eye.type = 'button';
  eye.className = 'eyedropper';
  eye.textContent = '◎';
  eye.title = 'Пипетка: взять цвет с экрана';
  eye.onclick = async (ev) => {
    ev.preventDefault();
    if (!window.EyeDropper) {
      setStatus('Пипетка не поддерживается этим браузером', 'err');
      return;
    }
    try {
      const res = await new window.EyeDropper().open();
      const hex = res.sRGBHex;
      i.value = hex;
      rememberColor(hex);
      state.lastColorInput = { input: i, onchange };
      onchange(hex);
    } catch (e) { /* отменено */ }
  };
  wrap.appendChild(eye);
  return wrap;
}

function appendRecentColors() {
  if (!state.recentColors.length) return;
  const g = group('Недавние цвета');
  const row = document.createElement('div');
  row.className = 'recent-colors';
  for (const c of state.recentColors) {
    const b = document.createElement('button');
    b.className = 'recent-swatch';
    b.style.background = c;
    b.title = c;
    b.onclick = () => {
      const t = state.lastColorInput;
      if (t) {
        t.input.value = c;
        t.onchange(c);
      } else {
        navigator.clipboard && navigator.clipboard.writeText(c);
        setStatus('Цвет скопирован: ' + c, 'ok');
      }
    };
    row.appendChild(b);
  }
  g.appendChild(row);
  inspector.appendChild(g);
}
function inpSelect(options, value, onchange) {
  const s = document.createElement('select');
  for (const o of options) {
    const op = document.createElement('option');
    op.value = o.value;
    op.textContent = o.label;
    if (String(o.value) === String(value)) op.selected = true;
    s.appendChild(op);
  }
  s.onchange = () => onchange(s.value);
  return s;
}
function fontSelect(value, onchange) {
  return inpSelect(FONTS.map(f => ({ value: f, label: f + ' px' })),
    FONTS.includes(+value) ? +value : 16, v => onchange(parseInt(v, 10)));
}
function btn(text, onclick, cls) {
  const b = document.createElement('button');
  b.textContent = text;
  if (cls) b.className = cls;
  b.onclick = onclick;
  return b;
}

function screenActionOptions() {
  const opts = [{ value: '', label: '— выберите —' }];
  for (const s of SCREENS) opts.push({ value: 'gen:' + s.idname, label: 'Экран: ' + s.title });
  for (const n of LAYOUTS) opts.push({ value: 'layout:' + n, label: 'Схема: ' + n });
  return opts;
}

function commit(l, listOnly) {
  if (!listOnly) renderCanvas();
  renderLayers();
  updateSel();
  snapshotSoon();
}

function renderInspector() {
  inspector.innerHTML = '';
  const selected = selectedLayers();
  if (selected.length > 1) {
    renderMultiInspector(selected);
    return;
  }

  const l = getSel();
  if (!l) {
    renderCanvasInspector();
    return;
  }

  /* --- общие свойства --- */
  const common = group('Положение');
  const posRow = document.createElement('div');
  posRow.className = 'row';
  const pair = document.createElement('div');
  pair.className = 'pair';
  pair.appendChild(inpNum(Math.round(l.x), v => { l.x = Number(v) || 0; commit(l, false); }, { step: 1 }));
  pair.appendChild(inpNum(Math.round(l.y), v => { l.y = Number(v) || 0; commit(l, false); }, { step: 1 }));
  posRow.appendChild(document.createElement('label')).textContent = 'X / Y';
  posRow.appendChild(pair);
  common.appendChild(posRow);

  const szRow = document.createElement('div');
  szRow.className = 'row';
  const pair2 = document.createElement('div');
  pair2.className = 'pair';
  pair2.appendChild(inpNum(Math.round(l.w), v => { l.w = Math.max(8, Number(v) || 8); commit(l, false); }, { min: 8 }));
  pair2.appendChild(inpNum(Math.round(l.h), v => { l.h = Math.max(8, Number(v) || 8); commit(l, false); }, { min: 8 }));
  szRow.appendChild(document.createElement('label')).textContent = 'Ш / В';
  szRow.appendChild(pair2);
  common.appendChild(szRow);

  const rotRow = document.createElement('div');
  rotRow.className = 'row';
  rotRow.appendChild(document.createElement('label')).textContent = 'Поворот';
  const rot = document.createElement('input');
  rot.type = 'range'; rot.min = -180; rot.max = 180; rot.step = 1; rot.value = l.rot || 0;
  const rotVal = document.createElement('span');
  rotVal.className = 'val'; rotVal.textContent = (l.rot || 0) + '°';
  rot.oninput = () => { l.rot = parseInt(rot.value, 10); rotVal.textContent = l.rot + '°'; commit(l, false); };
  rotRow.appendChild(rot); rotRow.appendChild(rotVal);
  common.appendChild(rotRow);

  const opRow = document.createElement('div');
  opRow.className = 'row';
  opRow.appendChild(document.createElement('label')).textContent = 'Прозрачность';
  const op = document.createElement('input');
  op.type = 'range'; op.min = 0; op.max = 100; op.value = l.opacity == null ? 100 : l.opacity;
  const opVal = document.createElement('span');
  opVal.className = 'val'; opVal.textContent = op.value;
  op.oninput = () => { l.opacity = parseInt(op.value, 10); opVal.textContent = op.value; renderCanvas(); };
  op.onchange = () => snapshotSoon();
  opRow.appendChild(op); opRow.appendChild(opVal);
  common.appendChild(opRow);
  inspector.appendChild(common);

  if (l.type === 'sensor') renderSensorInspector(l);
  if (l.type === 'status') renderStatusInspector(l);
  if (l.type === 'button') renderButtonInspector(l);
  if (l.type === 'actuator') renderActuatorInspector(l);
  if (l.type === 'image') renderImageInspector(l);
  if (l.type === 'text') renderTextInspector(l);
  if (l.type === 'rect') renderRectInspector(l);
  if (l.type === 'bar') renderBarInspector(l);
  if (l.type === 'chart') renderChartInspector(l);
  if (l.type === 'slider') renderSliderInspector(l);
  if (l.type === 'input') renderInputInspector(l);
  if (l.type === 'alarm') renderAlarmInspector(l);

  renderConditionInspector(l);
  renderLayerActions(l);
}

function renderCanvasInspector() {
  const g = group('Холст');
  g.appendChild(row('Фон', inpColor(state.layout.canvas.bg, v => {
    state.layout.canvas.bg = v; renderCanvas(); snapshotSoon();
  })));
  const size = document.createElement('div');
  size.className = 'row';
  size.innerHTML = '<label>Размер</label><span style="color:#8FA3BF">800 × 480</span>';
  g.appendChild(size);
  g.appendChild(row('Сетка', inpSelect([
    { value: 1, label: '1 px' }, { value: 5, label: '5 px' },
    { value: 10, label: '10 px' }, { value: 20, label: '20 px' },
  ], state.gridSize || 20, v => {
    state.gridSize = parseInt(v, 10);
    applyGridSize();
  })));
  g.appendChild(rowCheck('Показывать кнопку «назад»',
    state.safeArea || state.layout.canvas.safe, v => {
      state.safeArea = v;
      state.layout.canvas.safe = v;
      $('btnSafe').classList.toggle('active', v);
      renderCanvas(); snapshotSoon();
    }));
  inspector.appendChild(g);

  const g2 = group('Подсказка');
  g2.innerHTML += '<div style="color:#8FA3BF;font-size:12px;line-height:1.5">' +
    'Добавьте блоки из палитры слева. Картинки (корпус куба, колонна, трубки) ' +
    'импортируйте через «+ PNG / SVG», затем нажмите на миниатюру — слой появится на холсте.<br><br>' +
    'Мультивыделение: Shift+клик или рамка по пустому месту. ' +
    'Стрелки двигают на 1 px, Shift+стрелки — на 10 px.</div>';
  inspector.appendChild(g2);
}

function renderMultiInspector(list) {
  const g = group('Выбрано: ' + list.length);
  g.appendChild(alignRow());
  g.appendChild(distributeRow());
  const sizeRow = document.createElement('div');
  sizeRow.className = 'actions-row';
  sizeRow.appendChild(btn('Ширину =', () => matchSize('w')));
  sizeRow.appendChild(btn('Высоту =', () => matchSize('h')));
  g.appendChild(sizeRow);

  const grpInput = inpText(list[0].group || '', v => {
    for (const l of list) l.group = v;
    renderLayers(); snapshotSoon();
  });
  g.appendChild(row('Группа', grpInput));

  const ar = document.createElement('div');
  ar.className = 'actions-row';
  ar.appendChild(btn('Копия', () => duplicateSelection()));
  ar.appendChild(btn('Удалить', () => deleteSelection(), 'danger'));
  g.appendChild(ar);
  inspector.appendChild(g);

  const note = document.createElement('div');
  note.style.cssText = 'color:#8FA3BF;font-size:11px;line-height:1.5;padding:2px 4px';
  note.textContent = 'Слои в группе можно выделить повторно: выберите один и нажмите «Выбрать группу» ниже.';
  inspector.appendChild(note);
  if (list[0].group) {
    const g2 = group('Группа «' + list[0].group + '»');
    g2.appendChild(btn('Выбрать всю группу', () => selectGroup(list[0].group)));
    inspector.appendChild(g2);
  }
}

function alignRow() {
  const r = document.createElement('div');
  r.className = 'actions-row icons';
  const items = [
    ['⇤', 'left', 'По левому краю'], ['↔', 'hcenter', 'По центру по X'], ['⇥', 'right', 'По правому краю'],
    ['⤒', 'top', 'По верху'], ['↕', 'vcenter', 'По центру по Y'], ['⤓', 'bottom', 'По низу'],
  ];
  for (const [txt, kind, title] of items) {
    const b = btn(txt, () => alignSelection(kind));
    b.title = title;
    r.appendChild(b);
  }
  return r;
}

function distributeRow() {
  const r = document.createElement('div');
  r.className = 'actions-row';
  const h = btn('Равные промежутки ↔', () => distribute('h'));
  const v = btn('↕', () => distribute('v'));
  v.title = 'Равные промежутки по вертикали';
  r.appendChild(h); r.appendChild(v);
  return r;
}

function alignSelection(kind) {
  const list = selectedLayers();
  if (list.length < 2) return;
  const xs = list.map(l => l.x), ys = list.map(l => l.y);
  const x1 = Math.min(...xs), y1 = Math.min(...ys);
  const x2 = Math.max(...list.map(l => l.x + l.w));
  const y2 = Math.max(...list.map(l => l.y + l.h));
  for (const l of list) {
    if (kind === 'left') l.x = x1;
    if (kind === 'right') l.x = x2 - l.w;
    if (kind === 'hcenter') l.x = Math.round((x1 + x2 - l.w) / 2);
    if (kind === 'top') l.y = y1;
    if (kind === 'bottom') l.y = y2 - l.h;
    if (kind === 'vcenter') l.y = Math.round((y1 + y2 - l.h) / 2);
  }
  renderCanvas(); renderInspector(); snapshotSoon();
}

function distribute(axis) {
  const list = selectedLayers();
  if (list.length < 3) return;
  if (axis === 'h') {
    list.sort((a, b) => a.x - b.x);
    const first = list[0], last = list[list.length - 1];
    const total = (last.x + last.w) - first.x;
    const used = list.reduce((s, l) => s + l.w, 0);
    const gap = (total - used) / (list.length - 1);
    let x = first.x;
    for (const l of list) { l.x = Math.round(x); x += l.w + gap; }
  } else {
    list.sort((a, b) => a.y - b.y);
    const first = list[0], last = list[list.length - 1];
    const total = (last.y + last.h) - first.y;
    const used = list.reduce((s, l) => s + l.h, 0);
    const gap = (total - used) / (list.length - 1);
    let y = first.y;
    for (const l of list) { l.y = Math.round(y); y += l.h + gap; }
  }
  renderCanvas(); snapshotSoon();
}

function matchSize(kind) {
  const list = selectedLayers();
  if (list.length < 2) return;
  const ref = getSel() || list[0];
  for (const l of list) {
    if (kind === 'w') l.w = ref.w;
    else l.h = ref.h;
  }
  renderCanvas(); renderInspector(); snapshotSoon();
}

function selectGroup(name) {
  if (!name) return;
  state.selSet = new Set(state.layout.layers.filter(l => l.group === name).map(l => l.id));
  state.sel = state.selSet.size ? [...state.selSet][0] : null;
  renderCanvas(); renderLayers(); renderInspector();
}

function renderSensorInspector(l) {
  const g = group('Датчик');
  g.appendChild(row('Датчик', inpSelect(SENSORS.map(s => ({ value: s.id, label: s.name })),
    l.sensor, v => {
      l.sensor = v;
      l.format = findSensor(v).def;
      renderCanvas(); renderInspector();
    })));
  g.appendChild(row('Формат', inpText(l.format, v => { l.format = v; commit(l, false); })));
  g.appendChild(row('Подпись', inpText(l.label, v => { l.label = v; commit(l, false); })));
  g.appendChild(row('Шрифт', fontSelect(l.font || 24, v => { l.font = v; commit(l, false); })));
  g.appendChild(row('Цвет', inpColor(l.color || '#FFFFFF', v => { l.color = v; commit(l, false); })));
  g.appendChild(row('Выравн.', inpSelect([
    { value: 'left', label: 'слева' }, { value: 'center', label: 'центр' }, { value: 'right', label: 'справа' },
  ], l.align || 'center', v => { l.align = v; commit(l, false); })));
  g.appendChild(rowRange('Текст, %', l.text_opacity == null ? 100 : l.text_opacity,
    v => { l.text_opacity = v; renderCanvas(); }));
  inspector.appendChild(g);

  const t = group('Пороги');
  clientThresholds(t, l);
  inspector.appendChild(t);
}

function clientThresholds(g, l) {
  g.appendChild(row('Внимание >', inpNum(l.warn_above, v => { l.warn_above = v; commit(l, false); }, { step: 0.1 })));
  g.appendChild(row('Цвет', inpColor(l.warn_color || '#F59E0B', v => { l.warn_color = v; commit(l, false); })));
  g.appendChild(row('Авария >', inpNum(l.alarm_above, v => { l.alarm_above = v; commit(l, false); }, { step: 0.1 })));
  g.appendChild(row('Цвет', inpColor(l.alarm_color || '#EF4444', v => { l.alarm_color = v; commit(l, false); })));
  g.appendChild(row('Внимание <', inpNum(l.warn_below, v => { l.warn_below = v; commit(l, false); }, { step: 0.1 })));
  g.appendChild(row('Авария <', inpNum(l.alarm_below, v => { l.alarm_below = v; commit(l, false); }, { step: 0.1 })));
}

function renderStatusInspector(l) {
  const g = group('Статус');
  g.appendChild(row('Источник', inpSelect(STATUSES.map(s => ({ value: s.id, label: s.name })),
    l.source, v => { l.source = v; renderCanvas(); renderInspector(); })));
  const st = findStatus(l.source);
  g.appendChild(row('Вкл. текст', inpText(l.on_text || st.on, v => { l.on_text = v; commit(l, false); })));
  g.appendChild(row('Выкл. текст', inpText(l.off_text || st.off, v => { l.off_text = v; commit(l, false); })));
  g.appendChild(row('Цвет вкл.', inpColor(l.on_color || '#22C55E', v => { l.on_color = v; commit(l, false); })));
  g.appendChild(row('Цвет выкл.', inpColor(l.off_color || '#F97316', v => { l.off_color = v; commit(l, false); })));
  g.appendChild(row('Шрифт', fontSelect(l.font || 14, v => { l.font = v; commit(l, false); })));
  inspector.appendChild(g);
}

function renderButtonInspector(l) {
  const g = group('Команда');
  g.appendChild(row('Действие', inpSelect(ACTIONS.map(a => ({ value: a.id, label: a.name })),
    l.action, v => {
      l.action = v;
      const a = ACTIONS.find(x => x.id === v);
      l.confirm = !!(a && a.confirm);
      renderCanvas(); renderInspector();
    })));
  const action = ACTIONS.find(a => a.id === l.action);

  if (l.action === 'power') {
    const r = document.createElement('div');
    r.className = 'row';
    r.appendChild(document.createElement('label')).textContent = 'Мощность, %';
    const s = document.createElement('input');
    s.type = 'range'; s.min = 0; s.max = 100; s.value = l.value == null ? 60 : l.value;
    const v = document.createElement('span'); v.className = 'val'; v.textContent = s.value;
    s.oninput = () => { l.value = parseInt(s.value, 10); v.textContent = s.value; commit(l, false); };
    r.appendChild(s); r.appendChild(v);
    g.appendChild(r);
  }
  if (l.action === 'setpoint' || l.action === 'reset_mode') {
    g.appendChild(row('Режим', inpSelect(MODES.map(m => ({ value: m.id, label: m.name })),
      l.mode == null ? 0 : l.mode, v => { l.mode = parseInt(v, 10); snapshotSoon(); })));
  }
  if (l.action === 'setpoint') {
    g.appendChild(row('Параметр', inpSelect(FIELDS.map(f => ({ value: f.id, label: f.name })),
      l.field == null ? 0 : l.field, v => { l.field = parseInt(v, 10); renderInspector(); })));
    const f = FIELDS.find(x => x.id === (l.field == null ? 0 : l.field)) || FIELDS[0];
    g.appendChild(row('Значение', inpNum(l.value == null ? 0 : l.value,
      v => { l.value = v; }, { min: f.min, max: f.max, step: f.step })));
  }
  if (l.action === 'mode') {
    g.appendChild(row('Режим', inpSelect(MODES.map(m => ({ value: m.id, label: m.name })),
      l.mode == null ? 0 : l.mode, v => { l.mode = parseInt(v, 10); snapshotSoon(); })));
  }
  if (l.action === 'actuator_test') {
    g.appendChild(row('Канал', inpSelect(ACTUATORS.map((n, i) => ({ value: i, label: (i + ': ') + n })),
      l.channel == null ? 0 : l.channel, v => { l.channel = parseInt(v, 10); snapshotSoon(); })));
    g.appendChild(row('Время, мс', inpNum(l.ms == null ? 3000 : l.ms,
      v => { l.ms = clamp(parseInt(v, 10) || 0, 100, 60000); snapshotSoon(); },
      { min: 100, max: 60000, step: 100 })));
  }
  if (l.action === 'screen') {
    g.appendChild(row('Куда', inpSelect(screenActionOptions(), l.target || '',
      v => { l.target = v; snapshotSoon(); })));
  }
  if (action && action.confirm) {
    g.appendChild(rowCheck('Подтверждать', l.confirm !== false,
      v => { l.confirm = v; snapshotSoon(); }));
  }

  const v = group('Вид');
  v.appendChild(row('Текст', inpText(l.text, v2 => { l.text = v2; commit(l, false); })));
  v.appendChild(row('Цвет', inpColor(l.color || '#1E90FF', v2 => { l.color = v2; commit(l, false); })));
  v.appendChild(row('Цвет текста', inpColor(l.text_color || '#FFFFFF', v2 => { l.text_color = v2; commit(l, false); })));
  v.appendChild(row('Шрифт', fontSelect(l.font || 18, v2 => { l.font = v2; commit(l, false); })));
  v.appendChild(row('Форма', inpSelect(SHAPES, l.shape || 'rounded',
    v2 => { l.shape = v2; renderCanvas(); renderInspector(); })));
  if ((l.shape || 'rounded') === 'rounded')
    v.appendChild(row('Радиус', inpNum(l.radius == null ? 12 : l.radius,
      v2 => { l.radius = Math.max(0, v2 || 0); commit(l, false); }, { min: 0, max: 80 })));
  v.appendChild(rowRange('Фон, %', l.bg_opacity == null ? 100 : l.bg_opacity,
    v2 => { l.bg_opacity = v2; renderCanvas(); }));
  v.appendChild(rowRange('Текст, %', l.text_opacity == null ? 100 : l.text_opacity,
    v2 => { l.text_opacity = v2; renderCanvas(); }));

  const bnd = group('Индикация на кнопке');
  bnd.appendChild(row('Показывать', inpSelect([
    { value: '', label: 'нет' },
    { value: 'sensor', label: 'датчик' },
    { value: 'status', label: 'статус' },
  ], l.bind_kind || '', v2 => {
    l.bind_kind = v2;
    renderCanvas(); renderInspector();
  })));
  if (l.bind_kind === 'sensor') {
    bnd.appendChild(row('Датчик', inpSelect(SENSORS.map(s => ({ value: s.id, label: s.name })),
      l.bind_id || 'tc', v2 => { l.bind_id = v2; renderCanvas(); })));
    bnd.appendChild(row('Формат', inpText(l.bind_format || '%.1f',
      v2 => { l.bind_format = v2; renderCanvas(); })));
  } else if (l.bind_kind === 'status') {
    bnd.appendChild(row('Статус', inpSelect(STATUSES.map(s => ({ value: s.id, label: s.name })),
      l.bind_id || 'link', v2 => { l.bind_id = v2; renderCanvas(); })));
    bnd.appendChild(row('Вкл.', inpText(l.bind_on || 'ВКЛ', v2 => { l.bind_on = v2; renderCanvas(); })));
    bnd.appendChild(row('Выкл.', inpText(l.bind_off || 'ВЫКЛ', v2 => { l.bind_off = v2; renderCanvas(); })));
  }
  inspector.appendChild(g);
  inspector.appendChild(v);
  inspector.appendChild(bnd);

  const pr = group('Пресеты');
  const prow = document.createElement('div');
  prow.className = 'actions-row';
  const presets = [
    ['Синяя', '#1E90FF', '#FFFFFF'],
    ['Зелёная', '#16A34A', '#FFFFFF'],
    ['Красная', '#DC2626', '#FFFFFF'],
    ['Тёмная', '#26313F', '#E6EEF8'],
  ];
  for (const [name, bg, fg] of presets) {
    prow.appendChild(btn(name, () => {
      l.color = bg; l.text_color = fg;
      l.shape = 'rounded'; l.radius = 12;
      renderCanvas(); renderInspector(); snapshotSoon();
    }));
  }
  pr.appendChild(prow);
  inspector.appendChild(pr);
}

function renderActuatorInspector(l) {
  const g = group('Исполнитель');
  g.appendChild(row('Канал', inpSelect(ACTUATORS.map((n, i) => ({ value: i, label: (i + ': ') + n })),
    l.channel == null ? 0 : l.channel, v => {
      l.channel = parseInt(v, 10);
      l.name = ACTUATORS[l.channel];
      l.text = l.name;
      renderCanvas(); renderInspector();
    })));
  if (!l.name) l.name = ACTUATORS[l.channel || 0];
  g.appendChild(rowCheck('Подтверждать', l.confirm !== false,
    v => { l.confirm = v; snapshotSoon(); }));
  g.appendChild(row('Текст', inpText(l.text || l.name, v => { l.text = v; commit(l, false); })));
  g.appendChild(row('Цвет', inpColor(l.color || '#26313F', v => { l.color = v; commit(l, false); })));
  g.appendChild(row('Цвет текста', inpColor(l.text_color || '#FFFFFF', v => { l.text_color = v; commit(l, false); })));
  g.appendChild(row('Шрифт', fontSelect(l.font || 16, v => { l.font = v; commit(l, false); })));
  g.appendChild(row('Форма', inpSelect(SHAPES, l.shape || 'rounded',
    v => { l.shape = v; renderCanvas(); renderInspector(); })));
  g.appendChild(rowRange('Фон, %', l.bg_opacity == null ? 100 : l.bg_opacity,
    v => { l.bg_opacity = v; renderCanvas(); }));
  g.appendChild(rowRange('Текст, %', l.text_opacity == null ? 100 : l.text_opacity,
    v => { l.text_opacity = v; renderCanvas(); }));
  inspector.appendChild(g);
}

function renderImageInspector(l) {
  const g = group('Картинка');
  const opts = [{ value: '', label: '— выберите —' }];
  for (const base of state.assets.keys()) opts.push({ value: 'assets/' + base + '.png', label: base });
  g.appendChild(row('Файл', inpSelect(opts, l.asset || '',
    v => { l.asset = v; renderCanvas(); snapshotSoon(); })));
  g.appendChild(rowCheck('Отразить ↔', l.flip_x === true,
    v => { l.flip_x = v; commit(l, false); }));
  g.appendChild(rowCheck('Отразить ↕', l.flip_y === true,
    v => { l.flip_y = v; commit(l, false); }));
  const note = document.createElement('div');
  note.style.cssText = 'color:#8FA3BF;font-size:11px;line-height:1.5';
  note.textContent = 'SVG при сохранении растеризуется в PNG. Слои копятся: корпус, колонна, трубки — отдельные картинки друг над другом.';
  g.appendChild(note);
  inspector.appendChild(g);
}

function renderTextInspector(l) {
  const g = group('Текст');
  g.appendChild(row('Текст', inpArea(l.text, v => { l.text = v; commit(l, false); })));
  g.appendChild(row('Шрифт', fontSelect(l.font || 16, v => { l.font = v; commit(l, false); })));
  g.appendChild(row('Цвет', inpColor(l.color || '#E6EEF8', v => { l.color = v; commit(l, false); })));
  g.appendChild(row('Выравн.', inpSelect([
    { value: 'left', label: 'слева' }, { value: 'center', label: 'центр' }, { value: 'right', label: 'справа' },
  ], l.align || 'left', v => { l.align = v; commit(l, false); })));
  g.appendChild(row('По вертикали', inpSelect([
    { value: 'top', label: 'сверху' }, { value: 'middle', label: 'центр' }, { value: 'bottom', label: 'снизу' },
  ], l.valign || 'middle', v => { l.valign = v; commit(l, false); })));
  g.appendChild(row('Перенос', inpSelect([
    { value: 'clip', label: 'обрезать' }, { value: 'wrap', label: 'переносить' }, { value: 'dots', label: 'многоточие' },
  ], l.wrap || 'clip', v => { l.wrap = v; commit(l, false); })));
  g.appendChild(row('Интерлиньяж, px', inpNum(l.line_space == null ? 0 : l.line_space,
    v => { l.line_space = v || 0; commit(l, false); }, { min: -10, max: 40, step: 1 })));
  g.appendChild(rowRange('Текст, %', l.text_opacity == null ? 100 : l.text_opacity,
    v => { l.text_opacity = v; renderCanvas(); }));
  inspector.appendChild(g);
}

function renderRectInspector(l) {
  const g = group('Панель');
  g.appendChild(row('Цвет', inpColor(l.color || '#121D2A', v => { l.color = v; commit(l, false); })));
  g.appendChild(row('Форма', inpSelect(SHAPES, l.shape || 'rounded',
    v => { l.shape = v; renderCanvas(); renderInspector(); })));
  if ((l.shape || 'rounded') === 'rounded')
    g.appendChild(row('Радиус', inpNum(l.radius == null ? 12 : l.radius,
      v => { l.radius = Math.max(0, v || 0); commit(l, false); }, { min: 0, max: 120 })));
  g.appendChild(rowRange('Фон, %', l.bg_opacity == null ? 100 : l.bg_opacity,
    v => { l.bg_opacity = v; renderCanvas(); }));
  g.appendChild(row('Рамка', inpColor(l.border_color || '#223247', v => { l.border_color = v; commit(l, false); })));
  g.appendChild(row('Толщина', inpNum(l.border_width == null ? 0 : l.border_width,
    v => { l.border_width = Math.max(0, v || 0); commit(l, false); }, { min: 0, max: 8 })));
  inspector.appendChild(g);
}

function renderBarInspector(l) {
  const g = group('Шкала');
  g.appendChild(row('Датчик', inpSelect(SENSORS.map(s => ({ value: s.id, label: s.name })),
    l.sensor, v => {
      l.sensor = v;
      const s = findSensor(v);
      l.min = s.min; l.max = s.max;
      l.format = s.def;
      renderCanvas(); renderInspector();
    })));
  g.appendChild(row('Мин', inpNum(l.min == null ? findSensor(l.sensor).min : l.min,
    v => { l.min = v; commit(l, false); }, { step: 0.1 })));
  g.appendChild(row('Макс', inpNum(l.max == null ? findSensor(l.sensor).max : l.max,
    v => { l.max = v; commit(l, false); }, { step: 0.1 })));
  g.appendChild(row('Подпись', inpText(l.label, v => { l.label = v; commit(l, false); })));
  g.appendChild(rowCheck('Показывать значение', l.show_value !== false,
    v => { l.show_value = v; commit(l, false); }));
  g.appendChild(row('Цвет', inpColor(l.color || '#1E90FF', v => { l.color = v; commit(l, false); })));
  g.appendChild(row('Фон', inpColor(l.bg_color || '#121D2A', v => { l.bg_color = v; commit(l, false); })));
  g.appendChild(row('Форма', inpSelect(SHAPES, l.shape || 'rounded',
    v => { l.shape = v; renderCanvas(); renderInspector(); })));
  inspector.appendChild(g);
  const t = group('Пороги'); clientThresholds(t, l); inspector.appendChild(t);
}

function renderChartInspector(l) {
  const series = chartSeries(l);
  const g = group('Серии (до 4)');
  for (let i = 0; i < series.length; i++) {
    const s = series[i];
    const box = document.createElement('div');
    box.className = 'series-row';
    const sel = inpSelect(SENSORS.map(x => ({ value: x.id, label: x.name })),
      s.sensor, v => {
        const list = Array.isArray(l.series) ? l.series : (l.series = chartSeries(l));
        list[i].sensor = v;
        list[i].label = findSensor(v).name;
        l.sensor = list[0].sensor;
        renderCanvas(); renderInspector(); snapshotSoon();
      });
    sel.title = 'Датчик серии';
    const col = inpColor(s.color, v => {
      const list = Array.isArray(l.series) ? l.series : (l.series = chartSeries(l));
      list[i].color = v;
      if (i === 0) l.color = v;
      renderCanvas(); snapshotSoon();
    });
    const name = inpText(s.label, v => {
      const list = Array.isArray(l.series) ? l.series : (l.series = chartSeries(l));
      list[i].label = v;
      renderCanvas(); snapshotSoon();
    });
    name.title = 'Подпись в легенде';
    box.appendChild(sel); box.appendChild(col); box.appendChild(name);
    if (series.length > 1) {
      box.appendChild(btn('×', () => {
        l.series = chartSeries(l).filter((_, k) => k !== i);
        l.sensor = l.series[0].sensor;
        l.color = l.series[0].color;
        renderCanvas(); renderInspector(); snapshotSoon();
      }, 'danger'));
    }
    g.appendChild(box);
  }
  if (series.length < 4) {
    g.appendChild(btn('+ Добавить серию', () => {
      l.series = chartSeries(l);
      const used = new Set(l.series.map(s => s.sensor));
      const next = SENSORS.find(x => !used.has(x.id)) || SENSORS[0];
      l.series.push({
        sensor: next.id, color: ['#22D3EE', '#F59E0B', '#22C55E', '#A78BFA'][l.series.length % 4],
        label: next.name,
      });
      renderCanvas(); renderInspector(); snapshotSoon();
    }));
  }
  inspector.appendChild(g);

  const r = group('Диапазон');
  r.appendChild(row('Мин', inpNum(l.min == null ? findSensor(series[0].sensor).min : l.min,
    v => { l.min = v; commit(l, false); }, { step: 1 })));
  r.appendChild(row('Макс', inpNum(l.max == null ? findSensor(series[0].sensor).max : l.max,
    v => { l.max = v; commit(l, false); }, { step: 1 })));
  r.appendChild(row('Точек', inpNum(l.points || 60,
    v => { l.points = clamp(parseInt(v, 10) || 60, 10, 120); commit(l, false); },
    { min: 10, max: 120 })));
  r.appendChild(row('Фон', inpColor(l.bg_color || '#0B1118', v => { l.bg_color = v; commit(l, false); })));
  inspector.appendChild(r);

  const st = group('Этапы');
  st.appendChild(rowCheck('Метки стадий', l.show_stages === true,
    v => { l.show_stages = v; renderCanvas(); snapshotSoon(); }));
  st.appendChild(row('Цвет меток', inpColor(l.stage_color || '#F59E0B',
    v => { l.stage_color = v; renderCanvas(); snapshotSoon(); })));
  st.appendChild(rowCheck('Легенда', l.legend !== false,
    v => { l.legend = v; renderCanvas(); snapshotSoon(); }));
  inspector.appendChild(st);
}

function renderSliderInspector(l) {
  const g = group('Слайдер');
  g.appendChild(row('Действие', inpSelect([
    { value: 'power', label: 'Мощность, %' },
    { value: 'setpoint', label: 'Уставка режима' },
  ], l.action || 'power', v => { l.action = v; renderCanvas(); renderInspector(); })));
  g.appendChild(row('Мин', inpNum(l.min == null ? 0 : l.min,
    v => { l.min = v; commit(l, false); }, { step: 1 })));
  g.appendChild(row('Макс', inpNum(l.max == null ? 100 : l.max,
    v => { l.max = v; commit(l, false); }, { step: 1 })));
  g.appendChild(row('Значение', inpNum(l.value == null ? 0 : l.value,
    v => { l.value = v; commit(l, false); }, {
      min: l.min == null ? 0 : l.min, max: l.max == null ? 100 : l.max, step: 1 })));
  g.appendChild(row('Подпись', inpText(l.label, v => { l.label = v; commit(l, false); })));
  g.appendChild(row('Формат', inpText(l.format || '%.0f', v => { l.format = v; commit(l, false); })));
  g.appendChild(row('Цвет', inpColor(l.color || '#1E90FF', v => { l.color = v; commit(l, false); })));
  if (l.action === 'setpoint') {
    g.appendChild(row('Режим', inpSelect(MODES.map(m => ({ value: m.id, label: m.name })),
      l.mode == null ? 0 : l.mode, v => { l.mode = parseInt(v, 10); snapshotSoon(); })));
    g.appendChild(row('Параметр', inpSelect(FIELDS.map(f => ({ value: f.id, label: f.name })),
      l.field == null ? 0 : l.field, v => { l.field = parseInt(v, 10); renderInspector(); })));
  }
  g.appendChild(rowCheck('Подтверждать', l.confirm === true,
    v => { l.confirm = v; snapshotSoon(); }));
  inspector.appendChild(g);
}

function renderInputInspector(l) {
  const g = group('Поле ввода');
  g.appendChild(row('Действие', inpSelect([
    { value: 'power', label: 'Мощность, %' },
    { value: 'setpoint', label: 'Уставка режима' },
  ], l.action || 'power', v => { l.action = v; renderCanvas(); renderInspector(); })));
  g.appendChild(row('Мин', inpNum(l.min == null ? 0 : l.min,
    v => { l.min = v; commit(l, false); }, { step: 1 })));
  g.appendChild(row('Макс', inpNum(l.max == null ? 100 : l.max,
    v => { l.max = v; commit(l, false); }, { step: 1 })));
  g.appendChild(row('Начальное', inpNum(l.value == null ? 0 : l.value,
    v => { l.value = v; commit(l, false); }, { step: 1 })));
  g.appendChild(row('Подпись', inpText(l.label, v => { l.label = v; commit(l, false); })));
  g.appendChild(row('Формат', inpText(l.format || '%.0f', v => { l.format = v; commit(l, false); })));
  g.appendChild(row('Фон', inpColor(l.color || '#121D2A', v => { l.color = v; commit(l, false); })));
  if (l.action === 'setpoint') {
    g.appendChild(row('Режим', inpSelect(MODES.map(m => ({ value: m.id, label: m.name })),
      l.mode == null ? 0 : l.mode, v => { l.mode = parseInt(v, 10); snapshotSoon(); })));
    g.appendChild(row('Параметр', inpSelect(FIELDS.map(f => ({ value: f.id, label: f.name })),
      l.field == null ? 0 : l.field, v => { l.field = parseInt(v, 10); renderInspector(); })));
  }
  g.appendChild(rowCheck('Подтверждать', l.confirm === true,
    v => { l.confirm = v; snapshotSoon(); }));
  inspector.appendChild(g);
}

function renderAlarmInspector(l) {
  const g = group('Баннер аварий');
  g.appendChild(row('Текст', inpText(l.text || 'АВАРИИ: {}', v => { l.text = v; commit(l, false); })));
  g.appendChild(row('Норма', inpText(l.normal_text || 'Норма', v => { l.normal_text = v; commit(l, false); })));
  g.appendChild(row('Цвет аварии', inpColor(l.color || '#7F1D1D', v => { l.color = v; commit(l, false); })));
  g.appendChild(row('Цвет нормы', inpColor(l.normal_color || '#14532D', v => { l.normal_color = v; commit(l, false); })));
  g.appendChild(row('Шрифт', fontSelect(l.font || 16, v => { l.font = v; commit(l, false); })));
  g.appendChild(row('Форма', inpSelect(SHAPES, l.shape || 'rounded',
    v => { l.shape = v; renderCanvas(); renderInspector(); })));
  inspector.appendChild(g);
}

function renderConditionInspector(l) {
  const g = group('Показывать, если');
  const c = l.show_if || {};
  g.appendChild(row('Условие', inpSelect([
    { value: '', label: 'всегда' },
    { value: 'status', label: 'статус' },
    { value: 'sensor', label: 'датчик' },
  ], c.kind || '', v => {
    if (!v) l.show_if = null;
    else l.show_if = v === 'status'
      ? { kind: 'status', id: 'run', on: true }
      : { kind: 'sensor', id: 'tc', op: '>', value: 80 };
    renderCanvas(); renderInspector(); snapshotSoon();
  })));
  if (c.kind === 'status') {
    g.appendChild(row('Статус', inpSelect(STATUSES.map(s => ({ value: s.id, label: s.name })),
      c.id || 'run', v => { c.id = v; renderCanvas(); snapshotSoon(); })));
    g.appendChild(row('Когда', inpSelect([
      { value: 'on', label: 'включён' }, { value: 'off', label: 'выключен' },
    ], c.on === false ? 'off' : 'on', v => { c.on = v !== 'off'; renderCanvas(); snapshotSoon(); })));
  } else if (c.kind === 'sensor') {
    g.appendChild(row('Датчик', inpSelect(SENSORS.map(s => ({ value: s.id, label: s.name })),
      c.id || 'tc', v => { c.id = v; renderCanvas(); snapshotSoon(); })));
    g.appendChild(row('Оператор', inpSelect([
      { value: '>', label: '>' }, { value: '<', label: '<' },
      { value: '>=', label: '≥' }, { value: '<=', label: '≤' },
    ], c.op || '>', v => { c.op = v; renderCanvas(); snapshotSoon(); })));
    g.appendChild(row('Значение', inpNum(c.value == null ? 0 : c.value,
      v => { c.value = v; renderCanvas(); snapshotSoon(); }, { step: 0.1 })));
  }
  inspector.appendChild(g);
}

function alignCanvas(kind) {
  const list = selectedLayers();
  if (!list.length) return;
  for (const l of list) {
    if (kind === 'left') l.x = 0;
    if (kind === 'right') l.x = 800 - l.w;
    if (kind === 'hcenter') l.x = Math.round((800 - l.w) / 2);
    if (kind === 'top') l.y = 0;
    if (kind === 'bottom') l.y = 480 - l.h;
    if (kind === 'vcenter') l.y = Math.round((480 - l.h) / 2);
  }
  renderCanvas(); renderLayers(); renderInspector(); snapshotSoon();
}

function fitSelectionToCanvas() {
  const list = selectedLayers();
  if (!list.length) return;
  for (const l of list) {
    const k = Math.min(800 / Math.max(1, l.w), 480 / Math.max(1, l.h));
    if (k < 1) { l.w = Math.round(l.w * k); l.h = Math.round(l.h * k); }
    l.x = Math.round((800 - l.w) / 2);
    l.y = Math.round((480 - l.h) / 2);
  }
  renderCanvas(); renderLayers(); renderInspector(); snapshotSoon();
}

function centerSelection() {
  const list = selectedLayers();
  if (!list.length) return;
  const xs = list.map(l => l.x), ys = list.map(l => l.y);
  const x1 = Math.min(...xs), y1 = Math.min(...ys);
  const x2 = Math.max(...list.map(l => l.x + l.w));
  const y2 = Math.max(...list.map(l => l.y + l.h));
  const dx = Math.round((800 - (x2 - x1)) / 2 - x1);
  const dy = Math.round((480 - (y2 - y1)) / 2 - y1);
  for (const l of list) { l.x += dx; l.y += dy; }
  renderCanvas(); renderLayers(); renderInspector(); snapshotSoon();
}

function renderLayerActions(l) {
  const acts = group('Слой');
  const nameInput = inpText(l.name || '', v => {
    l.name = v;
    renderLayers(); snapshotSoon();
  });
  acts.appendChild(row('Имя', nameInput));
  acts.appendChild(row('Метка', inpSelect(TAGS.map(c => ({
    value: c, label: c ? c : 'нет',
  })), l.tag || '', v => {
    l.tag = v; renderLayers(); snapshotSoon();
  })));

  const al = group('На холсте');
  const a1 = document.createElement('div');
  a1.className = 'actions-row icons';
  a1.appendChild(btn('⇤', () => alignCanvas('left')));
  a1.appendChild(btn('↔', () => alignCanvas('hcenter')));
  a1.appendChild(btn('⇥', () => alignCanvas('right')));
  a1.appendChild(btn('⤒', () => alignCanvas('top')));
  a1.appendChild(btn('↕', () => alignCanvas('vcenter')));
  a1.appendChild(btn('⤓', () => alignCanvas('bottom')));
  al.appendChild(a1);
  const a2 = document.createElement('div');
  a2.className = 'actions-row';
  a2.appendChild(btn('По центру', centerSelection));
  a2.appendChild(btn('Вписать', fitSelectionToCanvas));
  al.appendChild(a2);
  acts.appendChild(al);

  const ar = document.createElement('div');
  ar.className = 'actions-row';
  ar.appendChild(btn('Выше', () => moveLayer(l, +1)));
  ar.appendChild(btn('Ниже', () => moveLayer(l, -1)));
  ar.appendChild(btn('Копия', () => duplicateLayer(l)));
  acts.appendChild(ar);

  const ar2 = document.createElement('div');
  ar2.className = 'actions-row';
  ar2.appendChild(btn('Копировать', () => copySelection()));
  if (state.clip.length) ar2.appendChild(btn('Вставить', () => pasteClipboard()));
  if (l.group) ar2.appendChild(btn('Группа', () => selectGroup(l.group)));
  acts.appendChild(ar2);

  const ar3 = document.createElement('div');
  ar3.className = 'actions-row';
  const del = btn('Удалить', () => deleteLayer(l), 'danger');
  ar3.appendChild(del);
  acts.appendChild(ar3);
  inspector.appendChild(acts);
}

function moveLayer(l, dir) {
  const arr = state.layout.layers;
  const i = arr.indexOf(l);
  const j = i + dir;
  if (i < 0 || j < 0 || j >= arr.length) return;
  [arr[i], arr[j]] = [arr[j], arr[i]];
  renderCanvas(); renderLayers(); snapshotSoon();
}
function duplicateLayer(l) {
  const c = JSON.parse(JSON.stringify(l));
  c.id = uid(); c.x += 16; c.y += 16; c.locked = false;
  state.layout.layers.push(c);
  select(c.id); renderCanvas(); snapshotSoon();
}
function duplicateSelection() {
  const list = selectedLayers();
  const ids = [];
  for (const l of list) {
    const c = JSON.parse(JSON.stringify(l));
    c.id = uid(); c.x += 16; c.y += 16; c.locked = false;
    state.layout.layers.push(c);
    ids.push(c.id);
  }
  state.selSet = new Set(ids);
  state.sel = ids[0] || null;
  renderCanvas(); renderLayers(); renderInspector(); snapshotSoon();
}
function deleteLayer(l) {
  state.layout.layers = state.layout.layers.filter(x => x !== l);
  state.sel = null;
  state.selSet.delete(l.id);
  renderCanvas(); renderLayers(); renderInspector();
  snapshotSoon();
}
function deleteSelection() {
  const ids = new Set(selectedLayers().map(l => l.id));
  state.layout.layers = state.layout.layers.filter(l => !ids.has(l.id));
  state.sel = null; state.selSet = new Set();
  renderCanvas(); renderLayers(); renderInspector(); snapshotSoon();
}
function copySelection() {
  state.clip = selectedLayers().map(l => JSON.parse(JSON.stringify(l)));
  setStatus('Скопировано слоёв: ' + state.clip.length, 'ok');
  renderInspector();
}

function copyStyle() {
  const l = getSel();
  if (!l) return;
  const keys = ['color', 'text_color', 'font', 'shape', 'radius', 'bg_opacity',
    'text_opacity', 'align', 'valign', 'wrap', 'line_space',
    'warn_above', 'alarm_above', 'warn_below', 'alarm_below',
    'warn_color', 'alarm_color', 'stage_color', 'tag'];
  const style = {};
  for (const k of keys) if (l[k] != null) style[k] = l[k];
  state.styleClip = style;
  setStatus('Оформление скопировано: ' + layerTitle(l), 'ok');
}

function pasteStyle() {
  if (!state.styleClip) return;
  for (const l of selectedLayers()) Object.assign(l, state.styleClip);
  renderCanvas(); renderLayers(); renderInspector(); snapshotSoon();
  setStatus('Оформление применено к ' + selectedLayers().length + ' слоям', 'ok');
}

function selectSimilar() {
  const l = getSel();
  if (!l) return;
  state.selSet = new Set(state.layout.layers.filter(x => x.type === l.type).map(x => x.id));
  state.sel = l.id;
  renderCanvas(); renderLayers(); renderInspector();
  setStatus('Выбрано слоёв того же типа: ' + state.selSet.size, 'ok');
}

function groupSelection() {
  const list = selectedLayers();
  if (!list.length) return;
  const name = prompt('Имя группы:', list[0].group || 'Группа 1');
  if (!name) return;
  for (const l of list) l.group = name.slice(0, 40);
  state.collapsed.delete(name);
  renderLayers(); renderInspector(); snapshotSoon();
}

function ungroupSelection() {
  const list = selectedLayers();
  if (!list.length) return;
  for (const l of list) l.group = '';
  renderLayers(); renderInspector(); snapshotSoon();
}

function hideSelection() {
  for (const l of selectedLayers()) l.hidden = true;
  renderCanvas(); renderLayers(); snapshotSoon();
}

function hideGroup(g) {
  const rows = state.layout.layers.filter(l => l.group === g);
  const hide = rows.some(l => !l.hidden);
  for (const l of rows) l.hidden = hide;
  renderCanvas(); renderLayers(); snapshotSoon();
}

function showCtxMenu(x, y, items) {
  const m = $('ctxMenu');
  m.innerHTML = '';
  for (const it of items) {
    if (it.sep) {
      const d = document.createElement('div');
      d.className = 'sep';
      m.appendChild(d);
      continue;
    }
    const b = document.createElement('button');
    b.textContent = it.label;
    if (it.danger) b.className = 'danger';
    b.disabled = !!it.disabled;
    b.onclick = () => { closeCtxMenu(); it.action(); };
    m.appendChild(b);
  }
  m.hidden = false;
  m.style.left = Math.min(x, window.innerWidth - 230) + 'px';
  m.style.top = Math.min(y, window.innerHeight - m.offsetHeight - 10) + 'px';
}

function closeCtxMenu() {
  const m = $('ctxMenu');
  if (m) m.hidden = true;
}

function layerMenu(l) {
  const one = state.selSet.size <= 1;
  return [
    { label: 'Копия', action: () => duplicateSelection() },
    { label: 'Копировать', action: copySelection },
    { label: 'Вставить', action: pasteClipboard, disabled: !state.clip.length },
    { sep: true },
    { label: 'Копировать оформление', action: copyStyle },
    { label: 'Вставить оформление', action: pasteStyle, disabled: !state.styleClip },
    { label: 'Выбрать похожие', action: selectSimilar },
    { sep: true },
    { label: 'Выше', action: () => moveLayer(l, +1), disabled: !one },
    { label: 'Ниже', action: () => moveLayer(l, -1), disabled: !one },
    { label: 'В группу…', action: groupSelection },
    { label: 'Из группы', action: ungroupSelection },
    { sep: true },
    { label: l.hidden ? 'Показать' : 'Скрыть', action: () => {
      for (const x of selectedLayers()) x.hidden = !l.hidden;
      renderCanvas(); renderLayers(); snapshotSoon();
    } },
    { label: l.locked ? 'Разрешить' : 'Закрепить', action: () => {
      for (const x of selectedLayers()) x.locked = !l.locked;
      renderLayers(); snapshotSoon();
    } },
    { label: 'Удалить', danger: true, action: deleteSelection },
  ];
}

function groupMenu(g) {
  return [
    { label: 'Выбрать группу', action: () => selectGroup(g) },
    { label: 'Переименовать…', action: () => {
      const n = prompt('Имя группы:', g);
      if (!n) return;
      for (const l of state.layout.layers) if (l.group === g) l.group = n;
      renderLayers(); snapshotSoon();
    } },
    { label: 'Скрыть/показать', action: () => hideGroup(g) },
    { label: 'Разгруппировать', action: () => {
      for (const l of state.layout.layers) if (l.group === g) l.group = '';
      renderLayers(); snapshotSoon();
    } },
    { sep: true },
    { label: 'Удалить группу', danger: true, action: () => {
      if (!confirm('Удалить все слои группы «' + g + '»?')) return;
      state.layout.layers = state.layout.layers.filter(l => l.group !== g);
      renderCanvas(); renderLayers(); renderInspector(); snapshotSoon();
    } },
  ];
}

function canvasMenu() {
  return [
    { label: 'Выделить все', action: () => {
      state.selSet = new Set(state.layout.layers.map(l => l.id));
      state.sel = state.layout.layers[0] ? state.layout.layers[0].id : null;
      renderCanvas(); renderLayers(); renderInspector();
    } },
    { label: 'Вставить', action: pasteClipboard, disabled: !state.clip.length },
    { sep: true },
    { label: 'Вписать холст (F)', action: fitZoom },
    { label: '100%', action: () => applyZoom(1) },
    { label: '300%', action: () => applyZoom(3) },
  ];
}

function pasteClipboard() {
  if (!state.clip.length) return;
  const ids = [];
  for (const c of state.clip) {
    const l = JSON.parse(JSON.stringify(c));
    l.id = uid(); l.x += 16; l.y += 16; l.locked = false;
    state.layout.layers.push(l);
    ids.push(l.id);
  }
  state.selSet = new Set(ids);
  state.sel = ids[0] || null;
  renderCanvas(); renderLayers(); renderInspector(); snapshotSoon();
}

/* ============================================================
 * Добавление слоёв
 * ============================================================ */

function addLayer(type) {
  const n = state.layout.layers.length;
  const l = {
    id: uid(), type,
    x: 260 + (n % 5) * 24, y: 160 + (n % 5) * 24, w: 220, h: 56,
    rot: 0, opacity: 100,
  };
  const s = findSensor('tc');
  if (type === 'sensor') {
    Object.assign(l, { sensor: 'tc', format: s.def, label: 'T куба', font: 24,
      color: '#FFFFFF', align: 'center', text_opacity: 100 });
  } else if (type === 'status') {
    const st = STATUSES[0];
    Object.assign(l, { source: st.id, on_text: st.on, off_text: st.off,
      on_color: '#22C55E', off_color: '#F97316', font: 14, align: 'center', h: 40 });
  } else if (type === 'button') {
    Object.assign(l, { action: 'power', value: 60, text: 'МОЩНОСТЬ 60%',
      color: '#1E90FF', text_color: '#FFFFFF', font: 18, radius: 12,
      shape: 'rounded', bg_opacity: 100, text_opacity: 100 });
  } else if (type === 'actuator') {
    Object.assign(l, { channel: 3, name: ACTUATORS[3], text: ACTUATORS[3],
      confirm: true, color: '#26313F', text_color: '#FFFFFF', font: 16,
      radius: 12, shape: 'rounded', bg_opacity: 100, text_opacity: 100, w: 240 });
  } else if (type === 'image') {
    Object.assign(l, { asset: '', w: 240, h: 160 });
  } else if (type === 'text') {
    Object.assign(l, { text: 'Подпись', font: 16, color: '#8FA3BF',
      align: 'left', valign: 'middle', wrap: 'clip', line_space: 0, text_opacity: 100 });
  } else if (type === 'rect') {
    Object.assign(l, { color: '#121D2A', radius: 12, shape: 'rounded',
      bg_opacity: 100, w: 260, h: 120 });
  } else if (type === 'bar') {
    Object.assign(l, { sensor: 'lv', min: 0, max: 100, label: 'Уровень',
      show_value: true, color: '#22D3EE', bg_color: '#121D2A',
      format: findSensor('lv').def,
      font: 14, shape: 'rounded', radius: 10, bg_opacity: 100, w: 240, h: 34 });
  } else if (type === 'chart') {
    Object.assign(l, { sensor: 'tc', min: 0, max: 150, points: 60,
      series: [
        { sensor: 'tc', color: '#22D3EE', label: 'T куба' },
        { sensor: 'm', color: '#F59E0B', label: 'Доп. температура' },
      ],
      show_stages: true, stage_color: '#F59E0B',
      legend: true,
      color: '#22D3EE', bg_color: '#0B1118', bg_opacity: 100,
      shape: 'rounded', radius: 10, w: 360, h: 140 });
  } else if (type === 'slider') {
    Object.assign(l, { action: 'power', min: 0, max: 100, value: 60,
      label: 'Мощность', format: '%.0f %%', color: '#1E90FF',
      w: 300, h: 64 });
  } else if (type === 'input') {
    Object.assign(l, { action: 'power', min: 0, max: 100, value: 60,
      label: 'Мощность, %', format: '%.0f', color: '#121D2A', radius: 10,
      shape: 'rounded', w: 200, h: 56 });
  } else if (type === 'alarm') {
    Object.assign(l, { text: 'АВАРИИ: {}', normal_text: 'Норма',
      color: '#7F1D1D', normal_color: '#14532D', font: 16,
      shape: 'rounded', radius: 10, w: 260, h: 44 });
  }
  state.layout.layers.push(l);
  select(l.id);
  renderCanvas();
  snapshotSoon();
}

function addImageLayer(base) {
  const a = state.assets.get(base);
  const natW = a ? (a.w || 300) : 300, natH = a ? (a.h || 150) : 150;
  const k = Math.min(300 / natW, 300 / natH, 1);
  const l = {
    id: uid(), type: 'image', asset: 'assets/' + base + '.png',
    x: Math.max(0, Math.round((800 - natW * k) / 2)),
    y: Math.max(0, Math.round((480 - natH * k) / 2)),
    w: Math.round(natW * k), h: Math.round(natH * k), rot: 0, opacity: 100,
  };
  state.layout.layers.push(l);
  select(l.id);
  renderCanvas();
  snapshotSoon();
}

/* ============================================================
 * Drag / resize / rotate / мультиперемещение
 * ============================================================ */

let drag = null;
let spaceDown = false;
let panDrag = null;

function canvasPoint(e) {
  const r = canvas.getBoundingClientRect();
  return { x: (e.clientX - r.left) / state.zoom, y: (e.clientY - r.top) / state.zoom };
}

canvas.addEventListener('contextmenu', (e) => {
  e.preventDefault();
  const el = e.target.closest('.layer');
  if (el) {
    const l = state.layout.layers.find(x => x.id === el.dataset.id);
    if (!l) return;
    if (!isSelected(l)) select(l.id);
    showCtxMenu(e.clientX, e.clientY, layerMenu(l));
  } else {
    showCtxMenu(e.clientX, e.clientY, canvasMenu());
  }
});

document.addEventListener('pointerdown', (e) => {
  if (!e.target.closest('#ctxMenu')) closeCtxMenu();
}, true);

canvas.addEventListener('pointermove', (e) => {
  if (drag) return;
  const p = canvasPoint(e);
  showCoords(p.x, p.y);
});
canvas.addEventListener('pointerleave', () => showCoords(null));

stageWrap.addEventListener('wheel', (e) => {
  if (!e.ctrlKey) return;
  e.preventDefault();
  const factor = e.deltaY < 0 ? 1.2 : 1 / 1.2;
  zoomAt(e.clientX, e.clientY, clamp(state.zoom * factor, 0.4, 3));
}, { passive: false });

stageWrap.addEventListener('pointerdown', (e) => {
  if (!(spaceDown || e.button === 1)) return;
  e.preventDefault();
  e.stopPropagation();
  panDrag = {
    x: e.clientX, y: e.clientY,
    sl: stageWrap.scrollLeft, st: stageWrap.scrollTop,
  };
  stageWrap.classList.add('panning');
  const move = (ev) => {
    if (!panDrag) return;
    stageWrap.scrollLeft = panDrag.sl - (ev.clientX - panDrag.x);
    stageWrap.scrollTop = panDrag.st - (ev.clientY - panDrag.y);
  };
  const up = () => {
    panDrag = null;
    stageWrap.classList.remove('panning');
    window.removeEventListener('pointermove', move);
  };
  window.addEventListener('pointermove', move);
  window.addEventListener('pointerup', up, { once: true });
}, true);

canvas.addEventListener('pointerdown', (e) => {
  if (state.preview) {
    const el = e.target.closest('.layer');
    if (el) previewClick(state.layout.layers.find(x => x.id === el.dataset.id));
    return;
  }
  const el = e.target.closest('.layer');
  if (!el) { startMarquee(e); return; }
  const l = state.layout.layers.find(x => x.id === el.dataset.id);
  if (!l) return;

  if (e.shiftKey || e.ctrlKey || e.metaKey) {
    select(l.id, true);
    return;
  }
  if (!isSelected(l)) select(l.id);
  if (l.locked) return;

  let primary = l;
  if (e.altKey) {
    pushHistory();
    const copies = selectedLayers().map(src => {
      const c = JSON.parse(JSON.stringify(src));
      c.id = uid();
      c.locked = false;
      state.layout.layers.push(c);
      return c;
    });
    state.selSet = new Set(copies.map(c => c.id));
    state.sel = copies[0] ? copies[0].id : null;
    primary = copies[0] || l;
    renderCanvas();
    renderLayers();
  }
  const items = selectedLayers().filter(x => !x.locked)
    .map(x => ({ l: x, ox: x.x, oy: x.y }));
  document.body.classList.add('dragging');
  drag = {
    mode: 'move', primary, items,
    sx: e.clientX, sy: e.clientY,
  };
  e.preventDefault();
  window.addEventListener('pointermove', onDrag);
  window.addEventListener('pointerup', endDrag, { once: true });
});

sel.addEventListener('pointerdown', (e) => {
  const h = e.target.dataset.h;
  const l = getSel();
  if (!h || !l) return;
  e.preventDefault(); e.stopPropagation();
  document.body.classList.add('dragging');
  if (h === 'rot') {
    const p = canvasPoint(e);
    const cx = l.x + l.w / 2, cy = l.y + l.h / 2;
    drag = {
      mode: 'rot', l, cx, cy,
      start: Math.atan2(p.y - cy, p.x - cx) * 180 / Math.PI - (l.rot || 0),
    };
  } else {
    drag = { mode: 'size', h, l, sx: e.clientX, sy: e.clientY,
      ox: l.x, oy: l.y, ow: l.w, oh: l.h, rot: l.rot || 0 };
  }
  window.addEventListener('pointermove', onDrag);
  window.addEventListener('pointerup', endDrag, { once: true });
});

function onDrag(e) {
  if (!drag) return;
  const l = drag.l;
  const sn = (v) => state.snap ? Math.round(v / state.snap) * state.snap : v;

  if (drag.mode === 'move') {
    let nx = drag.primary.x + (e.clientX - drag.sx) / state.zoom;
    let ny = drag.primary.y + (e.clientY - drag.sy) / state.zoom;
    if (state.snap && !e.altKey) { nx = sn(nx); ny = sn(ny); }
    if (!e.ctrlKey) {
      const others = state.layout.layers.filter(x => !isSelected(x) && !x.hidden);
      const r = smartSnap(drag.primary, nx, ny, others);
      nx = r.x; ny = r.y;
    }
    const dx = nx - drag.primary.x;
    const dy = ny - drag.primary.y;
    for (const it of drag.items) {
      it.l.x = Math.round(it.ox + dx);
      it.l.y = Math.round(it.oy + dy);
      updateLayerEl(it.l);
    }
    updateSel();
    showCoords(drag.primary.x, drag.primary.y, drag.primary.w, drag.primary.h);
  } else if (drag.mode === 'rot') {
    const p = canvasPoint(e);
    let deg = Math.atan2(p.y - drag.cy, p.x - drag.cx) * 180 / Math.PI - drag.start;
    if (e.shiftKey) deg = Math.round(deg / 15) * 15;
    l.rot = Math.round(deg);
    updateLayerEl(l); updateSel();
    showCoords(l.x, l.y, l.w, l.h);
  } else if (drag.mode === 'size') {
    const dx = (e.clientX - drag.sx) / state.zoom;
    const dy = (e.clientY - drag.sy) / state.zoom;
    const rad = drag.rot * Math.PI / 180;
    const lx = dx * Math.cos(rad) + dy * Math.sin(rad);
    const ly = -dx * Math.sin(rad) + dy * Math.cos(rad);

    let w = drag.ow, h = drag.oh, cdx = 0, cdy = 0;
    if (drag.h.includes('e')) { w = drag.ow + lx; cdx = lx / 2; }
    if (drag.h.includes('w')) { w = drag.ow - lx; cdx = lx / 2; }
    if (drag.h.includes('s')) { h = drag.oh + ly; cdy = ly / 2; }
    if (drag.h.includes('n')) { h = drag.oh - ly; cdy = ly / 2; }
    w = Math.max(8, w); h = Math.max(8, h);
    if (e.shiftKey) {
      const ratio = drag.ow / Math.max(1, drag.oh);
      if (Math.abs(w / Math.max(1, h) - ratio) > 0.001) {
        if (drag.h === 'n' || drag.h === 's') w = h * ratio;
        else h = w / ratio;
      }
    }

    const gx = cdx * Math.cos(rad) - cdy * Math.sin(rad);
    const gy = cdx * Math.sin(rad) + cdy * Math.cos(rad);
    l.w = Math.max(8, sn(w)); l.h = Math.max(8, sn(h));
    l.x = sn(drag.ox + (drag.ow - l.w) / 2 + gx);
    l.y = sn(drag.oy + (drag.oh - l.h) / 2 + gy);
    updateLayerEl(l); updateSel();
    showCoords(l.x, l.y, l.w, l.h);
  }
}

function endDrag() {
  if (drag) {
    renderCanvas();
    renderLayers();
    renderInspector();
    snapshotSoon();
  }
  drag = null;
  window.removeEventListener('pointermove', onDrag);
  document.body.classList.remove('dragging');
  clearGuides();
}

function updateLayerEl(l) {
  const el = canvas.querySelector('.layer[data-id="' + l.id + '"]');
  if (!el) return;
  el.style.left = l.x + 'px';
  el.style.top = l.y + 'px';
  el.style.width = l.w + 'px';
  el.style.height = l.h + 'px';
  el.style.transform = l.rot ? 'rotate(' + l.rot + 'deg)' : '';
}

/* ============================================================
 * Горячие клавиши
 * ============================================================ */

document.addEventListener('keyup', (e) => {
  if (e.code === 'Space') {
    spaceDown = false;
    document.body.classList.remove('space-pan');
  }
});

document.addEventListener('keydown', (e) => {
  if (document.body.classList.contains('apparatus-view')) return;
  const t = e.target;
  const typing = t && (t.tagName === 'INPUT' || t.tagName === 'SELECT' || t.tagName === 'TEXTAREA');

  if ((e.ctrlKey || e.metaKey) && !typing) {
    const k = e.key.toLowerCase();
    if (k === 'z') { e.preventDefault(); e.shiftKey ? redo() : undo(); return; }
    if (k === 'y') { e.preventDefault(); redo(); return; }
    if (k === 's') { e.preventDefault(); saveLayout(); return; }
    if (k === 'g') {
      e.preventDefault();
      if (e.shiftKey) ungroupSelection(); else groupSelection();
      return;
    }
    if (k === '[') {
      e.preventDefault();
      const l = getSel(); if (l) moveLayer(l, -1);
      return;
    }
    if (k === ']') {
      e.preventDefault();
      const l = getSel(); if (l) moveLayer(l, +1);
      return;
    }
    if (e.altKey && k === 'c') { e.preventDefault(); copyStyle(); return; }
    if (e.altKey && k === 'v') { e.preventDefault(); pasteStyle(); return; }
    if (k === 'c') { if (selectedLayers().length) copySelection(); return; }
    if (k === 'v') {
      if (!state.clip.length) return;
      e.preventDefault();
      pasteClipboard();
      return;
    }
    if (k === 'd') {
      e.preventDefault();
      if (selectedLayers().length > 1) duplicateSelection();
      else if (getSel()) duplicateLayer(getSel());
      return;
    }
    if (k === 'a') {
      e.preventDefault();
      state.selSet = new Set(state.layout.layers.map(l => l.id));
      state.sel = state.layout.layers[0] ? state.layout.layers[0].id : null;
      renderCanvas(); renderLayers(); renderInspector();
      return;
    }
    if (k === 's') return;
  }

  if (typing) return;
  if (e.code === 'Space') {
    spaceDown = true;
    document.body.classList.add('space-pan');
    e.preventDefault();
    return;
  }
  if (!e.ctrlKey && !e.metaKey && !e.altKey) {
    if (e.key === 'f' || e.key === 'F') { e.preventDefault(); fitZoom(); return; }
    if (e.key === '1') { e.preventDefault(); applyZoom(1); return; }
    if (e.key === '3') { e.preventDefault(); applyZoom(3); return; }
    if (e.key === 'F1') { e.preventDefault(); $('helpModal').hidden = false; return; }
    if (e.key === 'F2') {
      const l = getSel();
      if (l) { e.preventDefault(); const row = document.querySelector('#layers li.active'); if (row) startRename(row, l); }
      return;
    }
  }
  if (e.key === 'Escape') {
    closeCtxMenu();
    if (!$('helpModal').hidden) { $('helpModal').hidden = true; return; }
    select(null); return;
  }
  const list = selectedLayers();
  if (!list.length) return;
  if (e.key === 'Delete' || e.key === 'Backspace') {
    e.preventDefault();
    if (list.length > 1) deleteSelection(); else deleteLayer(list[0]);
    return;
  }
  const step = e.shiftKey ? 10 : 1;
  let moved = false;
  if (e.key === 'ArrowLeft')  { list.forEach(l => l.x -= step); moved = true; }
  if (e.key === 'ArrowRight') { list.forEach(l => l.x += step); moved = true; }
  if (e.key === 'ArrowUp')    { list.forEach(l => l.y -= step); moved = true; }
  if (e.key === 'ArrowDown')  { list.forEach(l => l.y += step); moved = true; }
  if (moved) {
    e.preventDefault();
    list.forEach(updateLayerEl);
    updateSel();
  }
});

/* ============================================================
 * Ассеты
 * ============================================================ */

$('fileAssets').addEventListener('change', async (e) => {
  const files = Array.from(e.target.files || []);
  for (const f of files) {
    try { await importAsset(f); } catch (err) {
      setStatus('Не удалось импортировать ' + f.name + ': ' + err.message, 'err');
    }
  }
  e.target.value = '';
  renderAssets();
});

async function importAsset(file) {
  const name = file.name;
  const lower = name.toLowerCase();
  const baseRaw = name.replace(/\.[^.]+$/, '').replace(/[^A-Za-z0-9_-]+/g, '_').slice(0, 40) || 'image';
  let base = baseRaw;
  let n = 2;
  while (state.assets.has(base)) base = baseRaw + '_' + (n++);

  if (lower.endsWith('.png')) {
    const buf = await file.arrayBuffer();
    const sig = new Uint8Array(buf.slice(0, 8));
    const png = sig[0] === 0x89 && sig[1] === 0x50 && sig[2] === 0x4E && sig[3] === 0x47;
    if (!png) throw new Error('это не PNG');
    if (file.size > 4 * 1024 * 1024) throw new Error('PNG больше 4 МБ');
    const blob = new Blob([buf], { type: 'image/png' });
    const url = URL.createObjectURL(blob);
    const img = await loadImage(url);
    state.assets.set(base, { kind: 'png', blob, url, w: img.naturalWidth, h: img.naturalHeight });
    setStatus('Импортировано: ' + base + '.png (' + img.naturalWidth + '×' + img.naturalHeight + ')', 'ok');
  } else if (lower.endsWith('.svg')) {
    const text = await file.text();
    if (!/<svg[\s>]/i.test(text)) throw new Error('это не SVG');
    if (text.length > 2 * 1024 * 1024) throw new Error('SVG больше 2 МБ');
    const url = 'data:image/svg+xml;charset=utf-8,' + encodeURIComponent(text);
    const img = await loadImage(url);
    const w = img.naturalWidth || parseSvgSize(text, 'width') || 300;
    const h = img.naturalHeight || parseSvgSize(text, 'height') || 150;
    state.assets.set(base, { kind: 'svg', text, url, w, h });
    setStatus('Импортировано: ' + base + '.svg → при сохранении станет PNG', 'ok');
  } else {
    throw new Error('поддерживаются PNG и SVG');
  }
  scheduleAutosave();
}

function parseSvgSize(text, attr) {
  const m = text.match(new RegExp(attr + '\\s*=\\s*["\']([0-9.]+)', 'i'));
  return m ? Math.round(parseFloat(m[1])) : 0;
}
function loadImage(url) {
  return new Promise((res, rej) => {
    const img = new Image();
    img.onload = () => res(img);
    img.onerror = () => rej(new Error('не читается как изображение'));
    img.src = url;
  });
}

function renderAssets() {
  const bar = $('assetsBar');
  bar.innerHTML = '';
  for (const [base, a] of state.assets) {
    const d = document.createElement('div');
    d.className = 'asset';
    d.title = base + ' — нажмите, чтобы добавить на холст';
    d.innerHTML = '<img src="' + a.url + '" alt="">' +
      '<span class="x" title="Удалить">×</span>';
    d.onclick = (e) => {
      if (e.target.classList.contains('x')) {
        state.assets.delete(base);
        renderAssets(); renderCanvas(); scheduleAutosave();
        return;
      }
      addImageLayer(base);
    };
    bar.appendChild(d);
  }
}

/* ============================================================
 * Проверка схемы
 * ============================================================ */

function localValidate() {
  const issues = [];
  const ids = new Set();
  const used = new Set();
  const layers = state.layout.layers;
  if (layers.length > 64) issues.push({ level: 'error', message: 'слоёв больше 64' });
  layers.forEach((l, i) => {
    const tag = '#' + (i + 1) + ' ' + layerTitle(l);
    if (!l.id) issues.push({ level: 'error', message: tag + ': нет id', layer: l.id });
    if (ids.has(l.id)) issues.push({ level: 'error', message: tag + ': повтор id', layer: l.id });
    ids.add(l.id);
    if (l.type === 'image') {
      if (!l.asset) issues.push({ level: 'error', message: tag + ': не выбрана картинка', layer: l.id });
      else {
        used.add(l.asset);
        if (!assetUrl(l.asset))
          issues.push({ level: 'error', message: tag + ': нет файла ' + l.asset, layer: l.id });
      }
    }
    if (l.type === 'sensor' && !SENSORS.some(s => s.id === l.sensor))
      issues.push({ level: 'error', message: tag + ': неизвестный датчик', layer: l.id });
    if (l.type === 'button') {
      const a = ACTIONS.find(x => x.id === l.action);
      if (!a) issues.push({ level: 'error', message: tag + ': неизвестное действие', layer: l.id });
      if (l.action === 'screen' && !l.target)
        issues.push({ level: 'error', message: tag + ': не выбран экран', layer: l.id });
    }
    if (l.w > 0 && l.h > 0 && (l.x + l.w <= 0 || l.y + l.h <= 0 || l.x >= 800 || l.y >= 480))
      issues.push({ level: 'warning', message: tag + ': полностью за холстом', layer: l.id });
    if (l.font && !FONTS.includes(+l.font))
      issues.push({ level: 'warning', message: tag + ': шрифт ' + l.font + ' px не встроен', layer: l.id });
    if (l.type === 'text' && !String(l.text || '').trim())
      issues.push({ level: 'warning', message: tag + ': пустой текст', layer: l.id });
  });
  if (!layers.length) issues.push({ level: 'warning', message: 'схема пустая — будет штатный дашборд' });
  return issues;
}

async function validateNow() {
  stashTab();
  const issues = localValidate();
  showValidation(issues, 'локальная проверка');
  try {
    const r = await fetch('/api/validate', {
      method: 'POST', headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ layout: state.layout }),
    });
    const j = await r.json().catch(() => ({}));
    if (r.ok && Array.isArray(j.issues)) {
      showValidation(j.issues, 'проверка сервера');
    }
  } catch (e) { /* offline — остаётся локальная */ }
}

function showValidation(issues, source) {
  const m = $('validateModal');
  const list = $('validateList');
  m.hidden = false;
  list.innerHTML = '';
  const errors = issues.filter(i => i.level === 'error').length;
  const warns = issues.length - errors;
  $('validateTitle').textContent = 'Проверка схемы · ' + source +
    ' · ошибок ' + errors + ', предупреждений ' + warns;
  if (!issues.length) {
    list.innerHTML = '<div class="ok-note">Всё в порядке: схема сохранится и отрисуется на панели.</div>';
    return;
  }
  for (const it of issues) {
    const d = document.createElement('div');
    d.className = 'issue ' + it.level;
    d.innerHTML = '<span class="lvl">' + (it.level === 'error' ? '✕' : '!') + '</span>' +
      '<span>' + esc(it.message) + '</span>';
    if (it.layer) d.onclick = () => {
      const l = state.layout.layers.find(x => x.id === it.layer);
      if (l) { m.hidden = true; select(l.id); }
    };
    list.appendChild(d);
  }
}

/* ============================================================
 * Сохранение / загрузка / публикация
 * ============================================================ */

function collectUsedAssets(layout) {
  const used = new Set();
  for (const l of (layout || state.layout).layers) {
    if (l.type === 'image' && l.asset) {
      used.add(l.asset.replace(/^assets\//, '').replace(/\.(png|svg)$/i, ''));
    }
  }
  return used;
}
function blobToBase64(blob) {
  return new Promise((res, rej) => {
    const r = new FileReader();
    r.onload = () => res(String(r.result).split(',')[1] || '');
    r.onerror = () => rej(new Error('read error'));
    r.readAsDataURL(blob);
  });
}
async function urlToBase64(url) {
  const r = await fetch(url);
  if (!r.ok) throw new Error('не читается картинка');
  return blobToBase64(await r.blob());
}
async function svgToPngBase64(a) {
  const img = await loadImage(a.url);
  const w = Math.max(1, Math.round(a.w || 300));
  const h = Math.max(1, Math.round(a.h || 150));
  const c = document.createElement('canvas');
  c.width = w; c.height = h;
  const ctx = c.getContext('2d');
  ctx.clearRect(0, 0, w, h);
  ctx.drawImage(img, 0, 0, w, h);
  const blob = await new Promise((res) => c.toBlob(res, 'image/png'));
  if (!blob) throw new Error('SVG не растеризуется');
  return blobToBase64(blob);
}

async function flippedAsset(a, fx, fy) {
  const img = await loadImage(a.url);
  const w = Math.max(1, img.naturalWidth || a.w || 1);
  const h = Math.max(1, img.naturalHeight || a.h || 1);
  const c = document.createElement('canvas');
  c.width = w; c.height = h;
  const ctx = c.getContext('2d');
  ctx.translate(fx ? w : 0, fy ? h : 0);
  ctx.scale(fx ? -1 : 1, fy ? -1 : 1);
  ctx.drawImage(img, 0, 0, w, h);
  return new Promise(res => c.toBlob(res, 'image/png'));
}

async function buildPayloadFor(name, layout) {
  if (!name) throw new Error('имя схемы: латиница, цифры, _ и -');
  layout = JSON.parse(JSON.stringify(layout));
  layout.name = name;
  for (const l of layout.layers) {
    if (l.type !== 'image' || (!l.flip_x && !l.flip_y)) continue;
    const base = (l.asset || '').replace(/^assets\//, '').replace(/\.(png|svg)$/i, '');
    const a = state.assets.get(base);
    if (!a) continue;
    const nb = (base.slice(0, 28) + '_f_' + String(l.id).slice(-6)).slice(0, 40);
    const blob = await flippedAsset(a, l.flip_x, l.flip_y);
    if (!blob) continue;
    state.assets.set(nb, {
      kind: 'png', blob, url: URL.createObjectURL(blob),
      w: a.w, h: a.h,
    });
    l.asset = 'assets/' + nb + '.png';
    l.flip_x = false;
    l.flip_y = false;
  }
  const used = collectUsedAssets(layout);
  for (const base of used) {
    if (!state.assets.has(base))
      throw new Error('нет картинки assets/' + base + '.png — импортируйте её заново');
  }
  const assets = [];
  for (const base of used) {
    const a = state.assets.get(base);
    if (!a) continue;
    const b64 = a.kind === 'png'
      ? (a.blob ? await blobToBase64(a.blob) : await urlToBase64(a.url))
      : await svgToPngBase64(a);
    assets.push({ path: 'assets/' + base + '.png', b64 });
  }
  return { name, layout, assets };
}

async function postJson(url, body) {
  const r = await fetch(url, {
    method: 'POST', headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify(body),
  });
  const j = await r.json().catch(() => ({}));
  if (!r.ok) {
    const err = new Error(j.error || ('HTTP ' + r.status));
    err.issues = j.issues;
    throw err;
  }
  return j;
}

async function saveLayout() {
  try {
    stashTab();
    syncNames();
    setStatus('Сохранение…');
    const t = currentTab();
    const payload = await buildPayloadFor(t.name, state.layout);
    const j = await postJson('/api/save', payload);
    const warns = (j.issues || []).filter(i => i.level !== 'error').length;
    setStatus('Сохранено: sdcard_src/layouts/' + payload.name + '/layout.json (' +
      payload.assets.length + ' картинок' + (warns ? ', предупреждений: ' + warns : '') + ')', 'ok');
    updateModeBar();
    fetchLayouts();
    dirty = false;
    updateTitle();
    return true;
  } catch (e) {
    setStatus('Ошибка сохранения: ' + e.message, 'err');
    if (e.issues) showValidation(e.issues, 'сервер отклонил сохранение');
    return false;
  }
}

async function saveAll(quiet) {
  stashTab();
  syncNames();
  const modes = {};
  let saved = 0;
  try {
    for (let i = 0; i < state.tabs.length; i++) {
      const t = state.tabs[i];
      if (!t.layout || !t.layout.layers.length) continue;
      if (!quiet) setStatus('Сохранение: ' + MODE_TABS[i].name + '…');
      const payload = await buildPayloadFor(t.name, t.layout);
      await postJson('/api/save', payload);
      modes[i] = t.name;
      saved++;
    }
    if (saved) {
      await postJson('/api/save_index', { modes, replace: true });
    }
    if (!quiet) setStatus('Сохранено режимов: ' + saved + ' · index.json обновлён', 'ok');
    updateModeBar();
    fetchLayouts();
    dirty = false;
    updateTitle();
    return modes;
  } catch (e) {
    setStatus('Ошибка сохранения всех: ' + e.message, 'err');
    if (e.issues) showValidation(e.issues, 'сервер отклонил сохранение');
    return null;
  }
}

function askDrive() {
  return (prompt('Буква диска SD (например G):', 'G') || '')
    .replace(':', '').trim().toUpperCase();
}

async function exportToCard() {
  stashTab(); syncNames();
  const t = currentTab();
  if (!t || !t.name) { setStatus('Сначала задайте имя проекта', 'err'); return; }
  const drive = askDrive();
  if (!drive) return;
  try {
    setStatus('Экспорт на ' + drive + ':…');
    if (!await saveLayout()) throw new Error('схема не сохранена');
    const j = await postJson('/api/export', { name: t.name, drive });
    setStatus('Скопировано на ' + drive + ':\\layouts\\' + t.name + ' — можно вставлять карту', 'ok');
  } catch (e) {
    setStatus('Экспорт не удался: ' + e.message, 'err');
  }
}

async function exportAllToCard() {
  const drive = askDrive();
  if (!drive) return;
  const modes = await saveAll(true);
  if (!modes) return;
  try {
    const j = await postJson('/api/export_all', { modes, drive });
    setStatus('На ' + drive + ': скопировано схем: ' + (j.copied || []).length + ' + index.json', 'ok');
  } catch (e) {
    setStatus('Публикация всех не удалась: ' + e.message, 'err');
  }
}

async function downloadJson() {
  let payload = null;
  try { payload = await buildPayload(); } catch (e) { /* не блокируем скачивание */ }
  const blob = new Blob([JSON.stringify(payload ? payload.layout : state.layout, null, 2)],
    { type: 'application/json' });
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = sanitizeName($('layoutName').value) + '.json';
  a.click();
  URL.revokeObjectURL(a.href);
}

async function buildPayload() {
  const t = currentTab();
  if (!t) throw new Error('нет вкладки');
  return buildPayloadFor(t.name, state.layout);
}

async function openLayout(name) {
  try {
    const r = await fetch('/api/layout?name=' + encodeURIComponent(name));
    const j = await r.json();
    if (!r.ok) throw new Error(j.error || ('HTTP ' + r.status));
    state.sel = null;
    for (const a of (j.assets || [])) {
      const url = 'data:image/png;base64,' + a.b64;
      const img = await loadImage(url);
      state.assets.set(a.name.replace(/\.png$/i, ''), {
        kind: 'png', url, w: img.naturalWidth || 300, h: img.naturalHeight || 150,
      });
    }
    const t = currentTab();
    if (t) {
      t.name = name; t.auto = false; t.layout = normalizeLayout(j.layout);
      t.undo = []; t.redo = [];
      t.undoTimes = []; t.redoTimes = [];
    }
    state.layout = t.layout;
    state.layout.name = name;
    state.sel = null;
    state.selSet = new Set();
    renderAll();
    updateModeBar();
    pushHistory();
    dirty = false;
    updateTitle();
    setStatus('Открыта схема «' + name + '» в режиме ' + MODE_TABS[state.mode].name, 'ok');
    scheduleAutosave();
    if (j.issues && j.issues.some(i => i.level === 'error')) {
      showValidation(j.issues, 'файл схемы');
    }
  } catch (e) {
    setStatus('Не удалось открыть: ' + e.message, 'err');
  }
}

async function deleteLayout(name) {
  if (!confirm('Удалить схему «' + name + '»? Бэкап останется в sdcard_src/layout_backups/.')) return;
  try {
    await postJson('/api/delete', { name });
    setStatus('Схема «' + name + '» удалена (бэкап сохранён)', 'ok');
    showOpen();
  } catch (e) {
    setStatus('Удалить не удалось: ' + e.message, 'err');
  }
}

async function showOpen() {
  $('openModal').hidden = false;
  const list = $('openList');
  list.innerHTML = '<div style="color:#8FA3BF">Загрузка…</div>';
  try {
    const r = await fetch('/api/layouts');
    const j = await r.json();
    LAYOUTS = j.layouts || [];
    LAYOUT_INDEX = j.index || { modes: {} };
    list.innerHTML = '';
    if (!j.items || !j.items.length) {
      list.innerHTML = '<div style="color:#8FA3BF">Пока нет сохранённых схем</div>';
      return;
    }
    for (const item of j.items) {
      const row = document.createElement('div');
      row.className = 'open-row';
      const b = document.createElement('button');
      b.innerHTML = '<span>' + esc(item.name) + '</span>' +
        '<em>' + item.layers + ' слоёв · ' +
        new Date(item.mtime * 1000).toLocaleString('ru-RU') + '</em>';
      b.onclick = () => { $('openModal').hidden = true; openLayout(item.name); };
      const del = document.createElement('button');
      del.className = 'danger';
      del.textContent = '×';
      del.title = 'Удалить схему';
      del.onclick = () => deleteLayout(item.name);
      row.appendChild(b);
      row.appendChild(del);
      list.appendChild(row);
    }
  } catch (e) {
    list.innerHTML = '<div style="color:#ffb4be">' + esc(e.message) + '</div>';
  }
}

/* ============================================================
 * Шаблоны и проект
 * ============================================================ */

function templateDistill() {
  const l = newLayout('template_distill');
  l.layers = [
    { id: uid(), type: 'text', text: 'ДИСТИЛЛЯЦИЯ', font: 20, color: '#22D3EE',
      x: 24, y: 16, w: 260, h: 32, align: 'left', valign: 'middle', wrap: 'clip' },
    { id: uid(), type: 'status', source: 'link', on_text: 'СВЯЗЬ ЕСТЬ', off_text: 'НЕТ СВЯЗИ',
      x: 600, y: 16, w: 176, h: 32, font: 14, align: 'center' },
    { id: uid(), type: 'rect', color: '#121D2A', radius: 12, shape: 'rounded',
      x: 24, y: 70, w: 240, h: 100, bg_opacity: 100 },
    { id: uid(), type: 'sensor', sensor: 'tc', format: '%.1f °C', label: 'T куба',
      x: 36, y: 82, w: 216, h: 76, font: 28, color: '#FFFFFF', align: 'center' },
    { id: uid(), type: 'rect', color: '#121D2A', radius: 12, shape: 'rounded',
      x: 280, y: 70, w: 240, h: 100, bg_opacity: 100 },
    { id: uid(), type: 'sensor', sensor: 'ts', format: '%.1f °C', label: 'Уставка',
      x: 292, y: 82, w: 216, h: 76, font: 28, color: '#FFFFFF', align: 'center' },
    { id: uid(), type: 'rect', color: '#121D2A', radius: 12, shape: 'rounded',
      x: 536, y: 70, w: 240, h: 100, bg_opacity: 100 },
    { id: uid(), type: 'sensor', sensor: 'p', format: '%.0f %%', label: 'Мощность',
      x: 548, y: 82, w: 216, h: 76, font: 28, color: '#FFFFFF', align: 'center' },
    { id: uid(), type: 'bar', sensor: 'lv', min: 0, max: 100, label: 'Уровень',
      show_value: true, color: '#22D3EE', bg_color: '#121D2A', radius: 10,
      x: 24, y: 190, w: 360, h: 34 },
    { id: uid(), type: 'chart', sensor: 'tc', min: 60, max: 100, points: 60,
      color: '#22D3EE', bg_color: '#0B1118', radius: 10,
      x: 404, y: 180, w: 372, h: 120 },
    { id: uid(), type: 'button', action: 'start', text: 'ПУСК', confirm: true,
      color: '#22C55E', text_color: '#052E16', font: 18, radius: 12,
      x: 24, y: 340, w: 170, h: 56 },
    { id: uid(), type: 'button', action: 'stop', text: 'СТОП', confirm: true,
      color: '#EF4444', text_color: '#FFFFFF', font: 18, radius: 12,
      x: 210, y: 340, w: 170, h: 56 },
    { id: uid(), type: 'actuator', channel: 3, name: ACTUATORS[3], text: 'КЛАПАН ТЕЛО',
      confirm: true, color: '#26313F', text_color: '#FFFFFF', font: 16, radius: 12,
      x: 404, y: 340, w: 200, h: 56 },
    { id: uid(), type: 'sensor', sensor: 'heads', format: '%lu мл', label: 'Головы',
      x: 24, y: 410, w: 170, h: 48, font: 18, color: '#FFFFFF', align: 'center' },
    { id: uid(), type: 'sensor', sensor: 'body', format: '%lu мл', label: 'Тело',
      x: 204, y: 410, w: 170, h: 48, font: 18, color: '#FFFFFF', align: 'center' },
    { id: uid(), type: 'sensor', sensor: 'tails', format: '%lu мл', label: 'Хвосты',
      x: 384, y: 410, w: 170, h: 48, font: 18, color: '#FFFFFF', align: 'center' },
  ];
  return l;
}

function templateBeer() {
  const l = newLayout('template_beer');
  l.layers = [
    { id: uid(), type: 'text', text: 'ПИВОВАРНЯ', font: 20, color: '#F59E0B',
      x: 24, y: 16, w: 260, h: 32, align: 'left', valign: 'middle', wrap: 'clip' },
    { id: uid(), type: 'sensor', sensor: 'tc', format: '%.1f °C', label: 'Температура',
      x: 24, y: 70, w: 230, h: 84, font: 28, color: '#FFFFFF', align: 'center' },
    { id: uid(), type: 'sensor', sensor: 'p', format: '%.0f %%', label: 'Мощность',
      x: 284, y: 70, w: 230, h: 84, font: 28, color: '#FFFFFF', align: 'center' },
    { id: uid(), type: 'alarm', text: 'АВАРИИ: {}', normal_text: 'НОРМА',
      x: 544, y: 70, w: 232, h: 56, font: 16, color: '#7F1D1D', normal_color: '#14532D' },
    { id: uid(), type: 'slider', action: 'power', min: 0, max: 100, value: 60,
      label: 'Мощность ТЭН', format: '%.0f %%', color: '#1E90FF',
      x: 24, y: 190, w: 360, h: 64 },
    { id: uid(), type: 'button', action: 'start', text: 'СТАРТ', confirm: true,
      color: '#22C55E', text_color: '#052E16', font: 18, radius: 12,
      x: 24, y: 300, w: 170, h: 56 },
    { id: uid(), type: 'button', action: 'stop', text: 'СТОП', confirm: true,
      color: '#EF4444', text_color: '#FFFFFF', font: 18, radius: 12,
      x: 210, y: 300, w: 170, h: 56 },
    { id: uid(), type: 'actuator', channel: 5, name: ACTUATORS[5], text: 'МЕШАЛКА',
      confirm: true, color: '#26313F', text_color: '#FFFFFF', font: 16, radius: 12,
      x: 404, y: 300, w: 200, h: 56 },
  ];
  return l;
}

function showTemplates() { $('templatesModal').hidden = false; }

function applyTemplate(which) {
  const tpl = which === 'beer' ? templateBeer() : templateDistill();
  if (!confirm('Заменить текущий режим шаблоном «' +
    (which === 'beer' ? 'Пивоварня' : 'Дистилляция') + '»?')) return;
  pushHistory();
  tpl.name = currentTab().name;
  state.layout.canvas = tpl.canvas;
  state.layout.layers = tpl.layers;
  state.sel = null; state.selSet = new Set();
  $('templatesModal').hidden = true;
  renderAll(); pushHistory(); scheduleAutosave();
  setStatus('Шаблон применён к режиму ' + MODE_TABS[state.mode].name, 'ok');
}

function showProject() {
  $('projectModal').hidden = false;
  const sel = $('dupTarget');
  sel.innerHTML = '';
  MODE_TABS.forEach((m, i) => {
    if (i === state.mode) return;
    const op = document.createElement('option');
    op.value = i; op.textContent = m.name;
    sel.appendChild(op);
  });
  const info = $('projectInfo');
  info.textContent = 'Проект «' + projectBase() + '» · режимов с содержимым: ' +
    state.tabs.filter(t => t.layout && t.layout.layers.length).length +
    ' · схем на сервере: ' + LAYOUTS.length;
}

function duplicateMode() {
  const i = parseInt($('dupTarget').value, 10);
  if (!state.tabs[i]) return;
  stashTab();
  const base = projectBase();
  const copy = normalizeLayout(JSON.parse(JSON.stringify(state.layout)));
  copy.name = base + '_' + MODE_TABS[i].key;
  copy.layers = copy.layers.map(l => Object.assign({}, l, { id: uid() }));
  state.tabs[i].layout = copy;
  state.tabs[i].auto = true;
  state.tabs[i].name = copy.name;
  state.tabs[i].undo = []; state.tabs[i].redo = [];
  state.tabs[i].undoTimes = []; state.tabs[i].redoTimes = [];
  switchMode(i);
  $('projectModal').hidden = true;
  setStatus('Режим «' + MODE_TABS[i].name + '» получил копию текущей схемы', 'ok');
}

async function assignCurrentAsMode() {
  try {
    if (!await saveLayout()) return;
    const t = currentTab();
    const r = await fetch('/api/index');
    const j = await r.json();
    const modes = Object.assign({}, j.modes || {}, { [state.mode]: t.name });
    await postJson('/api/save_index', { modes });
    setStatus('Схема «' + t.name + '» назначена экраном режима ' +
      MODE_TABS[state.mode].name, 'ok');
  } catch (e) {
    setStatus('Назначить экран не удалось: ' + e.message, 'err');
  }
}

async function downloadZip() {
  stashTab(); syncNames();
  const modes = await saveAll(true);
  if (!modes) return;
  try {
    const names = state.tabs.filter(t => t.layout && t.layout.layers.length)
      .map(t => t.name).join(',');
    const url = '/api/zip' + (names ? '?names=' + encodeURIComponent(names) : '');
    const r = await fetch(url);
    if (!r.ok) {
      const j = await r.json().catch(() => ({}));
      throw new Error(j.error || ('HTTP ' + r.status));
    }
    const blob = await r.blob();
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = projectBase() + '_layouts.zip';
    a.click();
    URL.revokeObjectURL(a.href);
    setStatus('ZIP со схемами скачан', 'ok');
  } catch (e) {
    setStatus('ZIP не скачался: ' + e.message, 'err');
  }
}

async function importZip(file) {
  try {
    const buf = await file.arrayBuffer();
    const b64 = await new Promise((res, rej) => {
      const r = new FileReader();
      r.onload = () => res(String(r.result).split(',')[1] || '');
      r.onerror = () => rej(new Error('read error'));
      r.readAsDataURL(new Blob([buf]));
    });
    const j = await postJson('/api/import_zip', { b64 });
    setStatus('Импортировано схем: ' + (j.imported || []).join(', '), 'ok');
    fetchLayouts();
  } catch (e) {
    setStatus('Импорт ZIP: ' + e.message, 'err');
    if (e.issues) showValidation(e.issues, 'ZIP отклонён');
  }
}

/* ============================================================
 * Режим просмотра
 * ============================================================ */

function togglePreview() {
  state.preview = !state.preview;
  $('btnPreview').classList.toggle('active', state.preview);
  document.body.classList.toggle('preview', state.preview);
  if (state.preview) {
    simStart = Date.now();
    previewTimer = setInterval(simTick, 900);
    select(null);
    setStatus('Просмотр: данные имитируются, нажатия кнопок показывают отклик', 'ok');
  } else {
    if (previewTimer) { clearInterval(previewTimer); previewTimer = null; }
    Object.assign(SIM, SAMPLE);
    renderAll();
    setStatus('Редактирование');
  }
  renderCanvas();
}

function previewClick(l) {
  if (!l) return;
  let msg = '';
  if (l.type === 'button') {
    const a = ACTIONS.find(x => x.id === l.action);
    msg = 'Команда: ' + (a ? a.name : l.action);
  } else if (l.type === 'actuator') {
    msg = 'Проверка: ' + (l.name || 'канал');
  } else if (l.type === 'slider') {
    msg = 'Слайдер: ' + printfValue(l.format || '%.0f', l.value) +
      (l.action === 'power' ? ' %' : '');
  } else if (l.type === 'input') {
    msg = 'Ввод: ' + printfValue(l.format || '%.0f', l.value);
  } else {
    return;
  }
  const d = document.createElement('div');
  d.className = 'preview-toast';
  d.textContent = msg;
  stage.appendChild(d);
  setTimeout(() => d.remove(), 1500);
}

/* ============================================================
 * Линейки
 * ============================================================ */

function drawRulers() {
  const h = $('rulerH'), v = $('rulerV');
  if (!h || !v) return;
  const z = state.zoom || 1;
  const W = Math.max(1, Math.round(800 * z));
  const H = Math.max(1, Math.round(480 * z));
  const hc = h.getContext('2d'), vc = v.getContext('2d');
  h.width = W; h.height = 20;
  v.width = 20; v.height = H;
  hc.clearRect(0, 0, W, 20);
  vc.clearRect(0, 0, 20, H);
  hc.fillStyle = '#0E1722'; hc.fillRect(0, 0, W, 20);
  vc.fillStyle = '#0E1722'; vc.fillRect(0, 0, 20, H);
  hc.strokeStyle = '#33507a'; vc.strokeStyle = '#33507a';
  hc.fillStyle = '#8FA3BF'; vc.fillStyle = '#8FA3BF';
  hc.font = '10px Segoe UI'; vc.font = '10px Segoe UI';
  for (let x = 0; x <= 800; x += 10) {
    const big = x % 100 === 0;
    const px = Math.round(x * z) + 0.5;
    hc.beginPath();
    hc.moveTo(px, big ? 6 : 14);
    hc.lineTo(px, 20);
    hc.stroke();
    if (big && x) hc.fillText(String(x), px + 2, 11);
  }
  for (let y = 0; y <= 480; y += 10) {
    const big = y % 100 === 0;
    const py = Math.round(y * z) + 0.5;
    vc.beginPath();
    vc.moveTo(big ? 6 : 14, py);
    vc.lineTo(20, py);
    vc.stroke();
    if (big && y) {
      vc.save();
      vc.translate(9, py - 2);
      vc.rotate(-Math.PI / 2);
      vc.fillText(String(y), 0, 0);
      vc.restore();
    }
  }
}

/* ============================================================
 * Масштаб / палитра / запуск
 * ============================================================ */

function applyZoom(z) {
  z = clamp(z, 0.4, 3);
  state.zoom = z;
  stage.style.transform = 'scale(' + z + ')';
  const box = $('stageBox');
  box.style.width = Math.round(800 * z) + 'px';
  box.style.height = Math.round(480 * z) + 'px';
  const wrap = document.querySelector('.stage-wrap');
  if (wrap) wrap.classList.toggle('zoomed', z > 1);
  canvas.classList.toggle('pixel', z >= 2 && state.grid && !state.preview);
  const rh = $('rulerH'), rv = $('rulerV');
  if (rh) { rh.style.width = Math.round(800 * z) + 'px'; rh.style.height = '20px'; }
  if (rv) { rv.style.height = Math.round(480 * z) + 'px'; rv.style.width = '20px'; }
  document.querySelectorAll('#zoomBar button').forEach(b => {
    b.classList.toggle('active', Math.abs(parseFloat(b.dataset.zoom) - z) < 0.001);
  });
  drawRulers();
}

function zoomAt(clientX, clientY, z) {
  const before = canvas.getBoundingClientRect();
  const cx = (clientX - before.left) / state.zoom;
  const cy = (clientY - before.top) / state.zoom;
  applyZoom(z);
  const after = canvas.getBoundingClientRect();
  stageWrap.scrollLeft += after.left + cx * state.zoom - clientX;
  stageWrap.scrollTop += after.top + cy * state.zoom - clientY;
}

function fitZoom() {
  const wrap = document.querySelector('.stage-wrap');
  if (!wrap) return 1;
  const w = wrap.clientWidth - 124;
  const h = wrap.clientHeight - 190;
  const z = Math.min(w / 800, h / 480, 1);
  applyZoom(Math.max(0.4, Math.round(z * 20) / 20));
  return z;
}

function buildPalette() {
  const p = $('palette');
  p.innerHTML = '';
  for (const b of PALETTE) {
    const el = document.createElement('button');
    el.className = 'pal-btn';
    el.innerHTML = '<span class="ico">' + b.ico + '</span>' +
      '<span class="cap">' + b.cap + '</span>' +
      '<span class="sub">' + b.sub + '</span>';
    el.onclick = () => addLayer(b.type);
    p.appendChild(el);
  }
}

function renderAll() {
  renderCanvas();
  renderAssets();
  renderLayers();
  renderInspector();
  updateHistoryButtons();
}

async function fetchScreens() {
  try {
    const r = await fetch('/api/screens');
    const j = await r.json();
    SCREENS = j.screens || [];
  } catch (e) { SCREENS = []; }
}
async function fetchLayouts() {
  try {
    const r = await fetch('/api/layouts');
    const j = await r.json();
    LAYOUTS = j.layouts || [];
    LAYOUT_INDEX = j.index || { modes: {} };
  } catch (e) { LAYOUTS = []; }
}

window.addEventListener('resize', () => { drawRulers(); });

$('zoomBar').onclick = (e) => {
  const z = e.target.dataset.zoom;
  if (z) applyZoom(parseFloat(z));
};

function addGuideFromRuler(axis, e) {
  if (e.button !== 0) return;
  const r = canvas.getBoundingClientRect();
  const pos = clamp(axis === 'x'
    ? (e.clientX - r.left) / state.zoom
    : (e.clientY - r.top) / state.zoom, 0, axis === 'x' ? 800 : 480);
  state.customGuides.push({ axis, pos });
  renderCustomGuides();
  e.preventDefault();
}
$('rulerH').addEventListener('pointerdown', (e) => addGuideFromRuler('x', e));
$('rulerV').addEventListener('pointerdown', (e) => addGuideFromRuler('y', e));

$('btnSave').onclick = saveLayout;
$('btnSaveAll').onclick = () => saveAll(false);
$('btnExport').onclick = exportToCard;
$('btnDownload').onclick = downloadJson;
$('btnOpen').onclick = showOpen;
$('openCancel').onclick = () => { $('openModal').hidden = true; };
$('btnTemplates').onclick = showTemplates;
$('tplCancel').onclick = () => { $('templatesModal').hidden = true; };
$('tplDistill').onclick = () => applyTemplate('distill');
$('tplBeer').onclick = () => applyTemplate('beer');
$('btnProject').onclick = showProject;
$('projectClose').onclick = () => { $('projectModal').hidden = true; };
$('btnPublishAll').onclick = exportAllToCard;
$('btnAssignMode').onclick = assignCurrentAsMode;
$('btnZipDown').onclick = downloadZip;
$('zipFile').onchange = (e) => {
  const f = e.target.files && e.target.files[0];
  if (f) importZip(f);
  e.target.value = '';
};
$('btnDupMode').onclick = duplicateMode;
$('btnUndo').onclick = undo;
$('btnRedo').onclick = redo;
$('btnCheck').onclick = validateNow;
$('validateClose').onclick = () => { $('validateModal').hidden = true; };
$('btnPreview').onclick = togglePreview;
$('btnHelp').onclick = () => { $('helpModal').hidden = false; };
$('helpClose').onclick = () => { $('helpModal').hidden = true; };
$('btnHistory').onclick = showHistory;
$('historyClose').onclick = () => { $('historyModal').hidden = true; };
$('layerSearch').oninput = () => {
  state.layerFilter = $('layerSearch').value;
  renderLayers();
};

$('btnGrid').onclick = () => {
  state.grid = !state.grid;
  $('btnGrid').classList.toggle('active', state.grid);
  canvas.classList.toggle('grid', state.grid);
};
$('btnSnap').onclick = () => {
  state.snap = state.snap ? 0 : 10;
  $('btnSnap').classList.toggle('active', !!state.snap);
  setStatus(state.snap ? 'Привязка к сетке 10 px включена' : 'Привязка к сетке выключена');
};
$('btnSafe').onclick = () => {
  state.safeArea = !state.safeArea;
  state.layout.canvas.safe = state.safeArea;
  $('btnSafe').classList.toggle('active', state.safeArea);
  renderCanvas(); snapshotSoon();
};

$('btnNew').onclick = () => {
  if (!confirm('Создать новый проект? Несохранённое и автосохранение будут потеряны.')) return;
  state.assets = new Map();
  state.safeArea = false;
  $('btnSafe').classList.remove('active');
  $('layoutName').value = 'my';
  try { localStorage.removeItem(AUTOSAVE_KEY); } catch (e) { /* ignore */ }
  resetTabs();
  renderAll();
  pushHistory();
  setStatus('Новый проект: ' + projectBase() + ' (файлы ' + projectBase() + '_<режим>)');
};
$('layoutName').oninput = () => {
  syncNames();
  updateModeBar();
  scheduleAutosave();
};

async function boot() {
  $('layoutName').value = 'my';
  resetTabs();
  buildPalette();

  const restored = await restoreAutosave();
  if (restored) {
    pushHistory();
    setStatus('Восстановлено автосохранение. «Новая» — чистый проект, Ctrl+S — записать на сервер.', 'ok');
  } else {
    pushHistory();
    setStatus('Готово. Вкладки — режимы; «Все» сохраняет каждый режим в свой файл. Ctrl+Z — отмена, Ctrl+S — сохранить.', 'ok');
  }

  booting = false;
  renderAll();
  fitZoom();
  drawRulers();
  renderRecentPalette();
  $('btnGrid').classList.toggle('active', state.grid);
  $('btnSnap').classList.toggle('active', !!state.snap);
  $('btnSafe').classList.toggle('active', state.safeArea || !!state.layout.canvas.safe);
  fetchScreens();
  fetchLayouts();
}

boot();
