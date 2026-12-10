'use strict';

/* ============================================================
 * HMI · Конструктор экранов
 * Локальное веб-приложение (без сборки). Сохраняет схему в
 * sdcard_src/layouts/<имя>/layout.json + assets/*.png через serve.py.
 * ============================================================ */

const SENSORS = [
  { id: 'tc',         name: 'T куба, °C',           def: '%.1f °C' },
  { id: 'ts',         name: 'Уставка, °C',          def: '%.1f °C' },
  { id: 'm',          name: 'Доп. температура, °C', def: '%.1f °C' },
  { id: 'p',          name: 'Мощность, %',          def: '%.0f %%' },
  { id: 'lv',         name: 'Уровень, %',           def: '%u %%' },
  { id: 'stg',        name: 'Стадия',               def: '%s' },
  { id: 'heads',      name: 'Головы, мл',           def: '%lu мл' },
  { id: 'body',       name: 'Тело, мл',             def: '%lu мл' },
  { id: 'tails',      name: 'Хвосты, мл',           def: '%lu мл' },
  { id: 'flow',       name: 'Поток, л/мин',         def: '%.1f л/мин' },
  { id: 'baro',       name: 'Давление, мбар',       def: '%.0f мбар' },
  { id: 'pt506_bar',  name: 'PT-506, бар',          def: '%.2f бар' },
  { id: 'elapsed',    name: 'Наработка',            def: '%s' },
  { id: 'frac',       name: 'Фракция',              def: '%s' },
  { id: 'alarm_count',name: 'Аварии, шт',           def: '%u' },
];

const STATUSES = [
  { id: 'link',        name: 'Связь CAN',    on: 'СВЯЗЬ ЕСТЬ', off: 'НЕТ СВЯЗИ' },
  { id: 'run',         name: 'Работа',       on: 'РАБОТА',     off: 'ОСТАНОВ' },
  { id: 'pause',       name: 'Пауза',        on: 'ПАУЗА',      off: '—' },
  { id: 'estop',       name: 'E-STOP',       on: 'E-STOP',     off: 'НОРМА' },
  { id: 'alarm_count', name: 'Аварии',       on: 'Аварий: {}', off: 'Норма' },
];

const ACTIONS = [
  { id: 'start',    name: 'Пуск режима' },
  { id: 'stop',     name: 'Стоп' },
  { id: 'power',    name: 'Мощность, %' },
  { id: 'setpoint', name: 'Уставка режима' },
  { id: 'mode',     name: 'Выбрать режим' },
  { id: 'screen',   name: 'Открыть экран' },
];

const MODES = [
  { id: 0, name: 'Дистилляция' }, { id: 1, name: 'Ректификация' },
  { id: 2, name: 'Пивоварня' },   { id: 3, name: 'ПВК' },
  { id: 4, name: 'НБК' },         { id: 5, name: 'Вакуум' },
  { id: 6, name: 'Двойная' },     { id: 8, name: 'Брожение' },
];

const FIELDS = [
  { id: 0, name: 'Мощность, %' },   { id: 1, name: 'Отбор, мл/мин' },
  { id: 2, name: 'T куба, °C' },    { id: 3, name: 'T колонны, °C' },
  { id: 4, name: 'ΔT, °C' },        { id: 5, name: 'Стабилизация, с' },
  { id: 8, name: 'Тело, мл' },      { id: 9, name: 'Конец, °C' },
  { id: 10, name: 'Автопереход' },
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

let SCREENS = [];   /* [{idname,title}] из ui_generated.c */
let LAYOUTS = [];   /* имена схем на сервере */

const COLORS = ['#0B1118', '#121D2A', '#1E90FF', '#22D3EE', '#22C55E', '#F59E0B', '#EF4444', '#FFFFFF', '#8FA3BF'];

/* ---------- state ---------- */
const state = {
  layout: null,
  sel: null,
  zoom: 1,
  grid: true,
  snap: 10,
  clip: null,
  mode: 0,
  tabs: [],
  assets: new Map(), /* base -> {kind:'png'|'svg', url, w, h, blob?, text?} */
};

const undoStack = [];
const redoStack = [];
let snapshotTimer = null;

const $ = (id) => document.getElementById(id);
const canvas = $('canvas');
const stage = $('stage');
const sel = $('sel');
const inspector = $('inspector');
const statusBar = $('status');

function newLayout(name) {
  return { version: 1, name: name || 'my_screen',
           canvas: { w: 800, h: 480, bg: '#0B1118' }, layers: [] };
}

function uid() { return 'l' + Math.random().toString(36).slice(2, 8); }

function setStatus(text, kind) {
  statusBar.textContent = text;
  statusBar.className = 'status' + (kind ? ' ' + kind : '');
}

function sanitizeName(s) {
  return String(s || '').toLowerCase().replace(/[^a-z0-9_-]+/g, '_').replace(/^_+|_+$/g, '').slice(0, 32);
}

/* ============================================================
 * Режимы: один проект — 8 вкладок, у каждой свой файл
 * layouts/<база>_<режим>/layout.json
 * ============================================================ */

function projectBase() {
  const el = $('layoutName');
  return sanitizeName(el ? el.value : '') || 'my';
}

function currentTab() { return state.tabs[state.mode] || null; }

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
  state.layout = state.tabs[i].layout;
  state.layout.name = state.tabs[i].name;
  undoStack.length = 0;
  redoStack.length = 0;
  renderCanvas();
  renderAssets();
  renderLayers();
  renderInspector();
  updateModeBar();
  pushHistory();
  setStatus('Режим: ' + MODE_TABS[i].name + ' · ' + state.tabs[i].name + '.json');
}

function resetTabs() {
  const base = projectBase();
  state.tabs = MODE_TABS.map((m, i) => ({
    key: m.key, auto: true, name: base + '_' + m.key,
    layout: newLayout(base + '_' + m.key),
  }));
  state.mode = 0;
  state.layout = state.tabs[0].layout;
  state.sel = null;
  undoStack.length = 0;
  redoStack.length = 0;
  updateModeBar();
}

/* ---------- preview sample values ---------- */
const SAMPLE = {
  tc: '78.4', ts: '78.5', m: '77.9', p: '60', lv: '45', stg: 'Тело',
  heads: '250', body: '1200', tails: '80', flow: '1.8', baro: '1013',
  pt506_bar: '0.35', elapsed: '02:14:07', frac: 'body', alarm_count: '1',
};

function fmtSample(l) {
  const s = SENSORS.find(x => x.id === l.sensor) || SENSORS[0];
  let v = SAMPLE[l.sensor] ?? '—';
  let f = l.format || s.def;
  if (f.indexOf('%d') >= 0) v = String(parseInt(v, 10) || 0);
  return f.replace(/%[-+0-9.]*[hl]*[dsuf]/g, v);
}

/* ============================================================
 * Rendering
 * ============================================================ */

function assetUrl(asset) {
  if (!asset) return '';
  const base = asset.replace(/^assets\//, '').replace(/\.(png|svg)$/i, '');
  const a = state.assets.get(base);
  return a ? a.url : '';
}

function makeLayerEl(l) {
  const el = document.createElement('div');
  el.className = 'layer ' + l.type;
  el.dataset.id = l.id;
  el.style.left = (l.x || 0) + 'px';
  el.style.top = (l.y || 0) + 'px';
  el.style.width = (l.w || 10) + 'px';
  el.style.height = (l.h || 10) + 'px';
  el.style.opacity = (l.opacity == null ? 100 : l.opacity) / 100;
  if (l.rot) el.style.transform = 'rotate(' + l.rot + 'deg)';
  if (l.hidden) el.style.display = 'none';

  if (l.type === 'image') {
    el.classList.add('img');
    const url = assetUrl(l.asset);
    el.innerHTML = url
      ? '<img src="' + url + '" alt="">'
      : '<div class="txt" style="color:#8FA3BF;font-size:12px">нет картинки<br>' +
        (l.asset || '') + '</div>';
  } else if (l.type === 'sensor') {
    const fs = l.font || 24;
    el.innerHTML =
      (l.label ? '<div class="cap">' + esc(l.label) + '</div>' : '') +
      '<div class="txt" style="font-size:' + fs + 'px;color:' + (l.color || '#fff') +
      ';justify-content:' + alignFlex(l.align) + '">' + esc(fmtSample(l)) + '</div>';
  } else if (l.type === 'status') {
    const st = STATUSES.find(x => x.id === l.source) || STATUSES[0];
    const on = st.id !== 'estop' && st.id !== 'alarm_count';
    const txt = on ? (l.on_text || st.on) : (l.off_text || st.off);
    const col = on ? (l.on_color || '#22C55E') : (l.off_color || '#F97316');
    el.innerHTML =
      '<div class="txt" style="font-size:' + (l.font || 14) + 'px;color:' + col +
      ';justify-content:' + alignFlex(l.align) + '">' + esc(txt) + '</div>';
  } else if (l.type === 'button' || l.type === 'actuator') {
    el.style.background = withAlpha(l.color || '#1E90FF',
      l.bg_opacity == null ? 100 : l.bg_opacity);
    el.style.borderRadius = cssRadius(l);
    const tcol = withAlpha(l.text_color || '#FFFFFF',
      l.text_opacity == null ? 100 : l.text_opacity);
    const cap = l.text || (l.type === 'actuator' ? l.name : 'Кнопка');
    if (l.bind_kind) {
      const val = l.bind_kind === 'status'
        ? esc(l.bind_on || 'ВКЛ')
        : esc(fmtSample({ sensor: l.bind_id || 'tc', format: l.bind_format || '%.1f' }));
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
    el.innerHTML = '<div class="txt" style="font-size:' + (l.font || 16) + 'px;color:' +
      withAlpha(l.color || '#E6EEF8', l.text_opacity == null ? 100 : l.text_opacity) +
      ';justify-content:' + alignFlex(l.align) + '">' +
      esc(l.text || 'Текст') + '</div>';
  } else if (l.type === 'rect') {
    el.style.background = withAlpha(l.color || '#121D2A',
      l.bg_opacity == null ? 100 : l.bg_opacity);
    el.style.borderRadius = cssRadius(l);
  }
  return el;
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
  const a = Math.max(0, Math.min(100, pct == null ? 100 : pct)) / 100;
  return 'rgba(' + r + ',' + g + ',' + b + ',' + a + ')';
}
function esc(s) {
  return String(s == null ? '' : s).replace(/[&<>"]/g, c =>
    ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
}

function renderCanvas() {
  canvas.innerHTML = '';
  canvas.style.backgroundColor = state.layout.canvas.bg || '#0B1118';
  canvas.classList.toggle('grid', !!state.grid);
  for (const l of state.layout.layers) canvas.appendChild(makeLayerEl(l));
  updateSel();
}

/* ---------- undo / redo ---------- */

function updateHistoryButtons() {
  const u = $('btnUndo'), r = $('btnRedo');
  if (u) u.disabled = undoStack.length === 0;
  if (r) r.disabled = redoStack.length === 0;
}

function pushHistory() {
  const s = JSON.stringify(state.layout);
  if (undoStack.length && undoStack[undoStack.length - 1] === s) return;
  undoStack.push(s);
  if (undoStack.length > 80) undoStack.shift();
  redoStack.length = 0;
  updateHistoryButtons();
}

function snapshotSoon() {
  if (snapshotTimer) clearTimeout(snapshotTimer);
  snapshotTimer = setTimeout(() => { snapshotTimer = null; pushHistory(); }, 350);
}

function restoreLayout(s) {
  state.layout = JSON.parse(s);
  state.sel = null;
  const nameEl = $('layoutName');
  if (nameEl) nameEl.value = state.layout.name || '';
  renderCanvas();
  renderAssets();
  renderLayers();
  renderInspector();
  updateHistoryButtons();
}

function undo() {
  if (snapshotTimer) { clearTimeout(snapshotTimer); snapshotTimer = null; }
  if (!undoStack.length) return;
  redoStack.push(JSON.stringify(state.layout));
  restoreLayout(undoStack.pop());
}

function redo() {
  if (snapshotTimer) { clearTimeout(snapshotTimer); snapshotTimer = null; }
  if (!redoStack.length) return;
  undoStack.push(JSON.stringify(state.layout));
  restoreLayout(redoStack.pop());
}

function renderLayers() {
  const ul = $('layers');
  ul.innerHTML = '';
  const list = state.layout.layers.slice().reverse();
  for (const l of list) {
    const li = document.createElement('li');
    li.className = (l.id === state.sel ? 'sel ' : '') + (l.hidden ? 'hidden' : '');
    li.innerHTML = '<span class="t">' + l.type.slice(0, 3) + '</span>' +
      '<span class="n">' + esc(layerTitle(l)) + '</span>' +
      '<span class="eye" title="Показать/скрыть">' + (l.hidden ? '○' : '●') + '</span>' +
      '<span class="lock" title="Закрепить">' + (l.locked ? '🔒' : '🔓') + '</span>';
    li.onclick = () => select(l.id);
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
    ul.appendChild(li);
  }
}

function layerTitle(l) {
  if (l.type === 'sensor') return (SENSORS.find(s => s.id === l.sensor) || {}).name || 'Датчик';
  if (l.type === 'status') return (STATUSES.find(s => s.id === l.source) || {}).name || 'Статус';
  if (l.type === 'button') return l.text || 'Кнопка';
  if (l.type === 'actuator') return l.name || 'Исполнитель';
  if (l.type === 'image') return (l.asset || '').replace(/^assets\//, '');
  if (l.type === 'text') return l.text || 'Текст';
  return l.type;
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
      if (e.target.classList.contains('x')) { state.assets.delete(base); renderAssets(); renderCanvas(); return; }
      addImageLayer(base);
    };
    bar.appendChild(d);
  }
}

function select(id) {
  state.sel = id;
  renderLayers();
  updateSel();
  renderInspector();
}

function getSel() { return state.layout.layers.find(l => l.id === state.sel) || null; }

function updateSel() {
  const l = getSel();
  if (!l) { sel.hidden = true; return; }
  sel.hidden = false;
  sel.style.left = l.x + 'px';
  sel.style.top = l.y + 'px';
  sel.style.width = l.w + 'px';
  sel.style.height = l.h + 'px';
  sel.style.transform = 'rotate(' + (l.rot || 0) + 'deg)';
}

/* ============================================================
 * Inspector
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
  r.appendChild(s);
  r.appendChild(v);
  return r;
}

function screenActionOptions() {
  const opts = [{ value: '', label: '— выберите —' }];
  for (const s of SCREENS) opts.push({ value: 'gen:' + s.idname, label: 'Экран: ' + s.title });
  for (const n of LAYOUTS) opts.push({ value: 'layout:' + n, label: 'Схема: ' + n });
  return opts;
}

function inpNum(value, onchange, opts) {
  const i = document.createElement('input');
  i.type = 'number';
  i.value = value;
  if (opts && opts.min != null) i.min = opts.min;
  if (opts && opts.max != null) i.max = opts.max;
  if (opts && opts.step != null) i.step = opts.step;
  i.oninput = () => onchange(parseFloat(i.value) || 0);
  return i;
}

function inpText(value, onchange) {
  const i = document.createElement('input');
  i.type = 'text';
  i.value = value == null ? '' : value;
  i.oninput = () => onchange(i.value);
  return i;
}

function inpColor(value, onchange) {
  const i = document.createElement('input');
  i.type = 'color';
  i.value = value || '#ffffff';
  i.oninput = () => onchange(i.value);
  return i;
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

function commit(l, listOnly) {
  if (!listOnly) renderCanvas();
  renderLayers();
  updateSel();
  snapshotSoon();
}

function renderInspector() {
  inspector.innerHTML = '';
  const l = getSel();

  if (!l) {
    const g = group('Холст');
    g.appendChild(row('Фон', inpColor(state.layout.canvas.bg, v => {
      state.layout.canvas.bg = v; renderCanvas(); snapshotSoon();
    })));
    const size = document.createElement('div');
    size.className = 'row';
    size.innerHTML = '<label>Размер</label><span style="color:#8FA3BF">800 × 480</span>';
    g.appendChild(size);
    inspector.appendChild(g);

    const g2 = group('Подсказка');
    g2.innerHTML += '<div style="color:#8FA3BF;font-size:12px;line-height:1.5">' +
      'Добавьте блоки из палитры слева. Картинки (корпус куба, колонна, трубки) ' +
      'импортируйте через «+ PNG / SVG», затем нажмите на миниатюру — слой появится на холсте.</div>';
    inspector.appendChild(g2);
    return;
  }

  /* --- общие свойства --- */
  const common = group('Положение');
  const posRow = document.createElement('div');
  posRow.className = 'row';
  const pair = document.createElement('div');
  pair.className = 'pair';
  pair.appendChild(inpNum(Math.round(l.x), v => { l.x = v; commit(l, false); }, { step: 1 }));
  pair.appendChild(inpNum(Math.round(l.y), v => { l.y = v; commit(l, false); }, { step: 1 }));
  posRow.appendChild(document.createElement('label')).textContent = 'X / Y';
  posRow.appendChild(pair);
  common.appendChild(posRow);

  const szRow = document.createElement('div');
  szRow.className = 'row';
  const pair2 = document.createElement('div');
  pair2.className = 'pair';
  pair2.appendChild(inpNum(Math.round(l.w), v => { l.w = Math.max(8, v); commit(l, false); }, { min: 8 }));
  pair2.appendChild(inpNum(Math.round(l.h), v => { l.h = Math.max(8, v); commit(l, false); }, { min: 8 }));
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
  opRow.appendChild(op); opRow.appendChild(opVal);
  common.appendChild(opRow);
  inspector.appendChild(common);

  /* --- свойства по типу --- */
  if (l.type === 'sensor') {
    const g = group('Датчик');
    g.appendChild(row('Датчик', inpSelect(SENSORS.map(s => ({ value: s.id, label: s.name })),
      l.sensor, v => {
        l.sensor = v;
        const s = SENSORS.find(x => x.id === v);
        if (s) l.format = s.def;
        renderCanvas(); renderInspector();
      })));
    g.appendChild(row('Формат', inpText(l.format, v => { l.format = v; commit(l, false); })));
    g.appendChild(row('Подпись', inpText(l.label, v => { l.label = v; commit(l, false); })));
    g.appendChild(row('Шрифт', inpNum(l.font || 24, v => { l.font = Math.max(8, v); commit(l, false); }, { min: 8, max: 96 })));
    g.appendChild(row('Цвет', inpColor(l.color || '#FFFFFF', v => { l.color = v; commit(l, false); })));
    g.appendChild(row('Выравн.', inpSelect([
      { value: 'left', label: 'слева' }, { value: 'center', label: 'центр' }, { value: 'right', label: 'справа' },
    ], l.align || 'center', v => { l.align = v; commit(l, false); })));
    inspector.appendChild(g);
  }

  if (l.type === 'status') {
    const g = group('Статус');
    g.appendChild(row('Источник', inpSelect(STATUSES.map(s => ({ value: s.id, label: s.name })),
      l.source, v => { l.source = v; renderCanvas(); renderInspector(); })));
    const st = STATUSES.find(s => s.id === l.source) || STATUSES[0];
    g.appendChild(row('Вкл. текст', inpText(l.on_text || st.on, v => { l.on_text = v; commit(l, false); })));
    g.appendChild(row('Выкл. текст', inpText(l.off_text || st.off, v => { l.off_text = v; commit(l, false); })));
    g.appendChild(row('Цвет вкл.', inpColor(l.on_color || '#22C55E', v => { l.on_color = v; commit(l, false); })));
    g.appendChild(row('Цвет выкл.', inpColor(l.off_color || '#F97316', v => { l.off_color = v; commit(l, false); })));
    g.appendChild(row('Шрифт', inpNum(l.font || 14, v => { l.font = Math.max(8, v); commit(l, false); }, { min: 8, max: 72 })));
    inspector.appendChild(g);
  }

  if (l.type === 'button') {
    const g = group('Команда');
    g.appendChild(row('Действие', inpSelect(ACTIONS.map(a => ({ value: a.id, label: a.name })),
      l.action, v => { l.action = v; renderCanvas(); renderInspector(); })));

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
    if (l.action === 'setpoint') {
      g.appendChild(row('Режим', inpSelect(MODES.map(m => ({ value: m.id, label: m.name })),
        l.mode == null ? 0 : l.mode, v => { l.mode = parseInt(v, 10); })));
      g.appendChild(row('Параметр', inpSelect(FIELDS.map(f => ({ value: f.id, label: f.name })),
        l.field == null ? 0 : l.field, v => { l.field = parseInt(v, 10); })));
      g.appendChild(row('Значение', inpNum(l.value == null ? 0 : l.value,
        v => { l.value = v; }, { step: 0.1 })));
    }
    if (l.action === 'mode') {
      g.appendChild(row('Режим', inpSelect(MODES.map(m => ({ value: m.id, label: m.name })),
        l.mode == null ? 0 : l.mode, v => { l.mode = parseInt(v, 10); })));
    }
    if (l.action === 'screen') {
      g.appendChild(row('Куда', inpSelect(screenActionOptions(), l.target || '',
        v2 => { l.target = v2; })));
    }

    const v = group('Вид');
    v.appendChild(row('Текст', inpText(l.text, v2 => { l.text = v2; commit(l, false); })));
    v.appendChild(row('Цвет', inpColor(l.color || '#1E90FF', v2 => { l.color = v2; commit(l, false); })));
    v.appendChild(row('Цвет текста', inpColor(l.text_color || '#FFFFFF', v2 => { l.text_color = v2; commit(l, false); })));
    v.appendChild(row('Шрифт', inpNum(l.font || 18, v2 => { l.font = Math.max(8, v2); commit(l, false); }, { min: 8, max: 72 })));
    v.appendChild(row('Форма', inpSelect(SHAPES, l.shape || 'rounded',
      v2 => { l.shape = v2; renderCanvas(); renderInspector(); })));
    if ((l.shape || 'rounded') === 'rounded')
      v.appendChild(row('Радиус', inpNum(l.radius == null ? 12 : l.radius,
        v2 => { l.radius = Math.max(0, v2); commit(l, false); }, { min: 0, max: 80 })));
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
      bnd.appendChild(row('Вкл.', inpText(l.bind_on || 'ВКЛ',
        v2 => { l.bind_on = v2; renderCanvas(); })));
      bnd.appendChild(row('Выкл.', inpText(l.bind_off || 'ВЫКЛ',
        v2 => { l.bind_off = v2; renderCanvas(); })));
    }
    inspector.appendChild(g);
    inspector.appendChild(v);
    inspector.appendChild(bnd);
  }

  if (l.type === 'actuator') {
    const g = group('Исполнитель');
    g.appendChild(row('Канал', inpSelect(ACTUATORS.map((n, i) => ({ value: i, label: (i + ': ') + n })),
      l.channel == null ? 0 : l.channel, v => {
        l.channel = parseInt(v, 10);
        l.name = ACTUATORS[l.channel];
        l.text = l.name;
        renderCanvas(); renderInspector();
      })));
    if (!l.name) l.name = ACTUATORS[l.channel || 0];
    const cf = document.createElement('input');
    cf.type = 'checkbox'; cf.checked = l.confirm !== false;
    cf.onchange = () => { l.confirm = cf.checked; };
    g.appendChild(row('Подтверждать', cf));
    g.appendChild(row('Текст', inpText(l.text || l.name, v => { l.text = v; commit(l, false); })));
    g.appendChild(row('Цвет', inpColor(l.color || '#26313F', v => { l.color = v; commit(l, false); })));
    g.appendChild(row('Шрифт', inpNum(l.font || 16, v => { l.font = Math.max(8, v); commit(l, false); }, { min: 8, max: 72 })));
    g.appendChild(row('Форма', inpSelect(SHAPES, l.shape || 'rounded',
      v => { l.shape = v; renderCanvas(); renderInspector(); })));
    g.appendChild(rowRange('Фон, %', l.bg_opacity == null ? 100 : l.bg_opacity,
      v => { l.bg_opacity = v; renderCanvas(); }));
    g.appendChild(rowRange('Текст, %', l.text_opacity == null ? 100 : l.text_opacity,
      v => { l.text_opacity = v; renderCanvas(); }));
    inspector.appendChild(g);
  }

  if (l.type === 'image') {
    const g = group('Картинка');
    const opts = [{ value: '', label: '— выберите —' }];
    for (const base of state.assets.keys()) opts.push({ value: 'assets/' + base + '.png', label: base });
    g.appendChild(row('Файл', inpSelect(opts, l.asset || '',
      v => { l.asset = v; renderCanvas(); })));
    const note = document.createElement('div');
    note.style.cssText = 'color:#8FA3BF;font-size:11px;line-height:1.5';
    note.textContent = 'SVG при сохранении растеризуется в PNG. Слои копятся: корпус, колонна, трубки — отдельные картинки друг над другом.';
    g.appendChild(note);
    inspector.appendChild(g);
  }

  if (l.type === 'text') {
    const g = group('Текст');
    g.appendChild(row('Текст', inpText(l.text, v => { l.text = v; commit(l, false); })));
    g.appendChild(row('Шрифт', inpNum(l.font || 16, v => { l.font = Math.max(8, v); commit(l, false); }, { min: 8, max: 120 })));
    g.appendChild(row('Цвет', inpColor(l.color || '#E6EEF8', v => { l.color = v; commit(l, false); })));
    g.appendChild(row('Выравн.', inpSelect([
      { value: 'left', label: 'слева' }, { value: 'center', label: 'центр' }, { value: 'right', label: 'справа' },
    ], l.align || 'center', v => { l.align = v; commit(l, false); })));
    g.appendChild(rowRange('Прозрачность', l.text_opacity == null ? 100 : l.text_opacity,
      v => { l.text_opacity = v; renderCanvas(); }));
    inspector.appendChild(g);
  }

  if (l.type === 'rect') {
    const g = group('Панель');
    g.appendChild(row('Цвет', inpColor(l.color || '#121D2A', v => { l.color = v; commit(l, false); })));
    g.appendChild(row('Форма', inpSelect(SHAPES, l.shape || 'rounded',
      v => { l.shape = v; renderCanvas(); renderInspector(); })));
    if ((l.shape || 'rounded') === 'rounded')
      g.appendChild(row('Радиус', inpNum(l.radius == null ? 12 : l.radius,
        v => { l.radius = Math.max(0, v); commit(l, false); }, { min: 0, max: 120 })));
    g.appendChild(rowRange('Прозрачность', l.bg_opacity == null ? 100 : l.bg_opacity,
      v => { l.bg_opacity = v; renderCanvas(); }));
    inspector.appendChild(g);
  }

  /* --- порядок и действия --- */
  const acts = group('Слой');
  const ar = document.createElement('div');
  ar.className = 'actions-row';
  const up = document.createElement('button'); up.textContent = 'Выше';
  up.onclick = () => moveLayer(l, +1);
  const dn = document.createElement('button'); dn.textContent = 'Ниже';
  dn.onclick = () => moveLayer(l, -1);
  const dup = document.createElement('button'); dup.textContent = 'Копия';
  dup.onclick = () => duplicateLayer(l);
  ar.appendChild(up); ar.appendChild(dn); ar.appendChild(dup);
  acts.appendChild(ar);
  const ar2 = document.createElement('div');
  ar2.className = 'actions-row';
  const del = document.createElement('button'); del.className = 'danger'; del.textContent = 'Удалить';
  del.onclick = () => deleteLayer(l);
  ar2.appendChild(del);
  acts.appendChild(ar2);
  inspector.appendChild(acts);
}

function moveLayer(l, dir) {
  const arr = state.layout.layers;
  const i = arr.indexOf(l);
  const j = i + dir;
  if (i < 0 || j < 0 || j >= arr.length) return;
  [arr[i], arr[j]] = [arr[j], arr[i]];
  renderCanvas(); renderLayers();
  snapshotSoon();
}

function duplicateLayer(l) {
  const c = JSON.parse(JSON.stringify(l));
  c.id = uid(); c.x += 16; c.y += 16; c.locked = false;
  state.layout.layers.push(c);
  select(c.id); renderCanvas();
  snapshotSoon();
}

function deleteLayer(l) {
  state.layout.layers = state.layout.layers.filter(x => x !== l);
  state.sel = null;
  renderCanvas(); renderLayers(); renderInspector();
  snapshotSoon();
}

/* ============================================================
 * Add layers
 * ============================================================ */

function addLayer(type) {
  const n = state.layout.layers.length;
  const l = {
    id: uid(), type,
    x: 260 + (n % 5) * 24, y: 160 + (n % 5) * 24, w: 220, h: 56, rot: 0, opacity: 100,
  };
  if (type === 'sensor') {
    Object.assign(l, { sensor: 'tc', format: '%.1f °C', label: 'T куба', font: 24, color: '#FFFFFF', align: 'center' });
  } else if (type === 'status') {
    const st = STATUSES[0];
    Object.assign(l, { source: st.id, on_text: st.on, off_text: st.off, on_color: '#22C55E', off_color: '#F97316', font: 14, align: 'center', h: 40 });
  } else if (type === 'button') {
    Object.assign(l, { action: 'power', value: 60, text: 'МОЩНОСТЬ 60%', color: '#1E90FF', text_color: '#FFFFFF', font: 18, radius: 12, shape: 'rounded', bg_opacity: 100, text_opacity: 100 });
  } else if (type === 'actuator') {
    Object.assign(l, { channel: 3, name: ACTUATORS[3], text: ACTUATORS[3], confirm: true, color: '#26313F', text_color: '#FFFFFF', font: 16, radius: 12, shape: 'rounded', bg_opacity: 100, text_opacity: 100, w: 240 });
  } else if (type === 'image') {
    Object.assign(l, { asset: '', w: 240, h: 160 });
  } else if (type === 'text') {
    Object.assign(l, { text: 'Подпись', font: 16, color: '#8FA3BF', align: 'left', text_opacity: 100 });
  } else if (type === 'rect') {
    Object.assign(l, { color: '#121D2A', radius: 12, shape: 'rounded', bg_opacity: 100, w: 260, h: 120 });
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
 * Drag / resize / rotate
 * ============================================================ */

let drag = null;

function canvasPoint(e) {
  const r = canvas.getBoundingClientRect();
  return { x: (e.clientX - r.left) / state.zoom, y: (e.clientY - r.top) / state.zoom };
}

canvas.addEventListener('pointerdown', (e) => {
  const el = e.target.closest('.layer');
  if (!el) { select(null); return; }
  const l = state.layout.layers.find(x => x.id === el.dataset.id);
  if (!l) return;
  select(l.id);
  if (l.locked) return;
  drag = { mode: 'move', l, sx: e.clientX, sy: e.clientY, ox: l.x, oy: l.y };
  e.preventDefault();
  window.addEventListener('pointermove', onDrag);
  window.addEventListener('pointerup', endDrag, { once: true });
});

sel.addEventListener('pointerdown', (e) => {
  const h = e.target.dataset.h;
  const l = getSel();
  if (!h || !l) return;
  e.preventDefault(); e.stopPropagation();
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
    l.x = sn(drag.ox + (e.clientX - drag.sx) / state.zoom);
    l.y = sn(drag.oy + (e.clientY - drag.sy) / state.zoom);
  } else if (drag.mode === 'rot') {
    const p = canvasPoint(e);
    let deg = Math.atan2(p.y - drag.cy, p.x - drag.cx) * 180 / Math.PI - drag.start;
    if (e.shiftKey) deg = Math.round(deg / 15) * 15;
    l.rot = Math.round(deg);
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

    const gx = cdx * Math.cos(rad) - cdy * Math.sin(rad);
    const gy = cdx * Math.sin(rad) + cdy * Math.cos(rad);
    l.w = Math.max(8, sn(w)); l.h = Math.max(8, sn(h));
    l.x = sn(drag.ox + (drag.ow - l.w) / 2 + gx);
    l.y = sn(drag.oy + (drag.oh - l.h) / 2 + gy);
  }

  updateLayerEl(l);
  updateSel();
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

document.addEventListener('keydown', (e) => {
  const t = e.target;
  const typing = t && (t.tagName === 'INPUT' || t.tagName === 'SELECT' || t.tagName === 'TEXTAREA');

  if ((e.ctrlKey || e.metaKey) && !typing) {
    const k = e.key.toLowerCase();
    if (k === 'z') { e.preventDefault(); e.shiftKey ? redo() : undo(); return; }
    if (k === 'y') { e.preventDefault(); redo(); return; }
    if (k === 's') { e.preventDefault(); saveLayout(); return; }
    if (k === 'c') {
      const l = getSel();
      if (l) { state.clip = JSON.parse(JSON.stringify(l)); setStatus('Скопировано: ' + layerTitle(l), 'ok'); }
      return;
    }
    if (k === 'v') {
      if (!state.clip) return;
      const c = JSON.parse(JSON.stringify(state.clip));
      c.id = uid(); c.x += 16; c.y += 16; c.locked = false;
      state.layout.layers.push(c);
      select(c.id); renderCanvas(); snapshotSoon();
      return;
    }
    if (k === 'd') {
      const l = getSel();
      if (l) { duplicateLayer(l); e.preventDefault(); }
      return;
    }
  }

  if (typing) return;
  const l = getSel();
  if (!l) return;
  if (e.key === 'Delete' || e.key === 'Backspace') { deleteLayer(l); e.preventDefault(); }
  if (e.key === 'ArrowLeft')  { l.x -= e.shiftKey ? 10 : 1; updateLayerEl(l); updateSel(); }
  if (e.key === 'ArrowRight') { l.x += e.shiftKey ? 10 : 1; updateLayerEl(l); updateSel(); }
  if (e.key === 'ArrowUp')    { l.y -= e.shiftKey ? 10 : 1; updateLayerEl(l); updateSel(); }
  if (e.key === 'ArrowDown')  { l.y += e.shiftKey ? 10 : 1; updateLayerEl(l); updateSel(); }
});

/* ============================================================
 * Assets
 * ============================================================ */

$('fileAssets').addEventListener('change', async (e) => {
  const files = Array.from(e.target.files || []);
  for (const f of files) {
    try { await importAsset(f); } catch (err) { setStatus('Не удалось импортировать ' + f.name + ': ' + err.message, 'err'); }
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

/* ============================================================
 * Save / load / export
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

async function buildPayloadFor(name, layout) {
  if (!name) throw new Error('имя схемы: латиница, цифры, _ и -');
  layout.name = name;
  const used = collectUsedAssets(layout);
  for (const base of used) {
    if (!state.assets.has(base))
      throw new Error('нет картинки assets/' + base + '.png — импортируйте её заново');
  }
  const assets = [];
  for (const base of used) {
    const a = state.assets.get(base);
    if (!a) continue;
    const b64 = a.kind === 'png' ? await blobToBase64(a.blob) : await svgToPngBase64(a);
    assets.push({ path: 'assets/' + base + '.png', b64 });
  }
  return { name, layout, assets };
}

async function buildPayload() {
  return buildPayloadFor(currentTab().name, state.layout);
}

async function saveLayout() {
  try {
    stashTab();
    syncNames();
    setStatus('Сохранение…');
    const t = currentTab();
    const payload = await buildPayloadFor(t.name, state.layout);
    const r = await fetch('/api/save', {
      method: 'POST', headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(payload),
    });
    const j = await r.json().catch(() => ({}));
    if (!r.ok) throw new Error(j.error || ('HTTP ' + r.status));
    setStatus('Сохранено: sdcard_src/layouts/' + payload.name + '/layout.json (' +
              payload.assets.length + ' картинок)', 'ok');
    updateModeBar();
  } catch (e) {
    setStatus('Ошибка сохранения: ' + e.message, 'err');
  }
}

async function saveAll() {
  try {
    stashTab();
    syncNames();
    const modes = {};
    let saved = 0;
    for (let i = 0; i < state.tabs.length; i++) {
      const t = state.tabs[i];
      if (!t.layout || !t.layout.layers.length) continue;
      setStatus('Сохранение: ' + MODE_TABS[i].name + '…');
      const payload = await buildPayloadFor(t.name, t.layout);
      const r = await fetch('/api/save', {
        method: 'POST', headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(payload),
      });
      const j = await r.json().catch(() => ({}));
      if (!r.ok) throw new Error(MODE_TABS[i].name + ': ' + (j.error || r.status));
      modes[i] = t.name;
      saved++;
    }
    const ri = await fetch('/api/save_index', {
      method: 'POST', headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ modes }),
    });
    if (!ri.ok) throw new Error('index.json: HTTP ' + ri.status);
    setStatus('Сохранено режимов: ' + saved + ' · index.json обновлён', 'ok');
    updateModeBar();
  } catch (e) {
    setStatus('Ошибка сохранения всех: ' + e.message, 'err');
  }
}

async function exportToCard() {
  stashTab();
  syncNames();
  const t = currentTab();
  const name = t ? t.name : '';
  if (!name) { setStatus('Сначала задайте имя проекта', 'err'); return; }
  const drive = (prompt('Буква диска SD (например G):', 'G') || '').replace(':', '').trim().toUpperCase();
  if (!drive) return;
  try {
    setStatus('Экспорт на ' + drive + ':…');
    const payload = await buildPayloadFor(name, state.layout);
    const r0 = await fetch('/api/save', {
      method: 'POST', headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(payload),
    });
    if (!r0.ok) throw new Error('save: HTTP ' + r0.status);
    const r = await fetch('/api/export', {
      method: 'POST', headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ name, drive }),
    });
    const j = await r.json().catch(() => ({}));
    if (!r.ok) throw new Error(j.error || ('HTTP ' + r.status));
    setStatus('Скопировано на ' + drive + ':\\layouts\\' + name + ' — можно вставлять карту в панель', 'ok');
  } catch (e) {
    setStatus('Экспорт не удался: ' + e.message + ' (можно запустить generate_sdcard.py)', 'err');
  }
}

async function downloadJson() {
  try {
    await buildPayload();
    const blob = new Blob([JSON.stringify(state.layout, null, 2)], { type: 'application/json' });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = sanitizeName($('layoutName').value) + '.json';
    a.click();
    URL.revokeObjectURL(a.href);
  } catch (e) { setStatus('Ошибка: ' + e.message, 'err'); }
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
    if (t) { t.name = name; t.auto = false; t.layout = j.layout; }
    j.layout.name = name;
    state.layout = j.layout;
    undoStack.length = 0;
    redoStack.length = 0;
    renderCanvas(); renderAssets(); renderLayers(); renderInspector();
    updateModeBar();
    pushHistory();
    setStatus('Открыта схема «' + name + '» в режиме ' + MODE_TABS[state.mode].name, 'ok');
  } catch (e) {
    setStatus('Не удалось открыть: ' + e.message, 'err');
  }
}

async function deleteLayout(name) {
  if (!confirm('Удалить схему «' + name + '» из sdcard_src/layouts?')) return;
  try {
    const r = await fetch('/api/delete', {
      method: 'POST', headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ name }),
    });
    const j = await r.json().catch(() => ({}));
    if (!r.ok) throw new Error(j.error || ('HTTP ' + r.status));
    setStatus('Схема «' + name + '» удалена', 'ok');
    showOpen();
  } catch (e) {
    setStatus('Удалить не удалось: ' + e.message, 'err');
  }
}

async function showOpen() {  $('openModal').hidden = false;
  const list = $('openList');
  list.innerHTML = '<div style="color:#8FA3BF">Загрузка…</div>';
  try {
    const r = await fetch('/api/layouts');
    const j = await r.json();
    LAYOUTS = j.layouts || [];
    list.innerHTML = '';
    if (!j.layouts || !j.layouts.length) {
      list.innerHTML = '<div style="color:#8FA3BF">Пока нет сохранённых схем</div>';
      return;
    }
    for (const n of j.layouts) {
      const row = document.createElement('div');
      row.className = 'open-row';
      const b = document.createElement('button');
      b.textContent = n;
      b.onclick = () => { $('openModal').hidden = true; openLayout(n); };
      const del = document.createElement('button');
      del.className = 'danger';
      del.textContent = '×';
      del.title = 'Удалить схему';
      del.onclick = () => deleteLayout(n);
      row.appendChild(b);
      row.appendChild(del);
      list.appendChild(row);
    }
  } catch (e) {
    list.innerHTML = '<div style="color:#ffb4be">' + e.message + '</div>';
  }
}

/* ============================================================
 * Toolbar / boot
 * ============================================================ */

function buildPalette() {
  const p = $('palette');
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

function applyZoom(z) {
  state.zoom = z;
  stage.style.transform = 'scale(' + z + ')';
  const box = $('stageBox');
  box.style.width = Math.round(800 * z) + 'px';
  box.style.height = Math.round(480 * z) + 'px';
  document.querySelectorAll('#zoomBar button').forEach(b => {
    b.classList.toggle('active', Math.abs(parseFloat(b.dataset.zoom) - z) < 0.001);
  });
}

function fitZoom() {
  const wrap = document.querySelector('.stage-wrap');
  if (!wrap) return 1;
  const w = wrap.clientWidth - 124;
  const h = wrap.clientHeight - 150;
  const z = Math.min(w / 800, h / 480, 1);
  applyZoom(Math.max(0.4, Math.round(z * 20) / 20));
  return z;
}

window.addEventListener('resize', () => { /* держим выбранный масштаб */ });

$('zoomBar').onclick = (e) => {
  const z = e.target.dataset.zoom;
  if (z) applyZoom(parseFloat(z));
};

$('btnSave').onclick = saveLayout;
$('btnSaveAll').onclick = saveAll;
$('btnExport').onclick = exportToCard;
$('btnDownload').onclick = downloadJson;
$('btnOpen').onclick = showOpen;
$('openCancel').onclick = () => { $('openModal').hidden = true; };

$('btnUndo').onclick = undo;
$('btnRedo').onclick = redo;
$('btnGrid').onclick = () => {
  state.grid = !state.grid;
  $('btnGrid').classList.toggle('active', state.grid);
  canvas.classList.toggle('grid', state.grid);
};
$('btnSnap').onclick = () => {
  state.snap = state.snap ? 0 : 10;
  $('btnSnap').classList.toggle('active', !!state.snap);
  setStatus(state.snap ? 'Привязка к 10 px включена' : 'Привязка выключена');
};

$('btnNew').onclick = () => {
  if (!confirm('Создать новый проект? Несохранённое будет потеряно.')) return;
  state.assets = new Map();
  resetTabs();
  renderCanvas(); renderAssets(); renderLayers(); renderInspector();
  pushHistory();
  setStatus('Новый проект: ' + projectBase() + ' (файлы ' + projectBase() + '_<режим>)');
};
$('layoutName').oninput = () => {
  syncNames();
  updateModeBar();
};

function boot() {
  $('layoutName').value = 'my';
  resetTabs();
  buildPalette();
  renderCanvas();
  renderAssets();
  renderLayers();
  renderInspector();
  fitZoom();
  $('btnGrid').classList.toggle('active', state.grid);
  $('btnSnap').classList.toggle('active', !!state.snap);
  pushHistory();
  setStatus('Готово. Вкладки — режимы; «Все» сохраняет каждый режим в свой файл. Ctrl+Z — отмена, Ctrl+S — сохранить.', 'ok');
  fetchScreens();
  fetchLayouts();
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
  } catch (e) { LAYOUTS = []; }
}

boot();
