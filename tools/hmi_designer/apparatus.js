'use strict';

/* ============================================================
 * Конструктор аппарата: сборка из библиотеки деталей.
 * Отдельная вкладка, документ хранится в sdcard_src/apparatus/.
 * ============================================================ */

const app = {
  doc: null,
  library: { installed: false, categories: [], parts: [] },
  sel: null,
  selKind: null,
  tool: 'select',
  pipeStart: null,
  zoom: 1,
  cat: 'all',
  search: '',
  layerFilter: '',
  undo: [],
  redo: [],
  undoTimes: [],
  redoTimes: [],
  dirty: false,
  fav: new Set(),
  recent: [],
  collapsed: new Set(),
  selGroup: null,
};
const APP_FAV = 'hmi.parts.fav.v1';
const APP_RECENT = 'hmi.parts.recent.v1';
try {
  app.fav = new Set(JSON.parse(localStorage.getItem(APP_FAV) || '[]'));
  app.recent = JSON.parse(localStorage.getItem(APP_RECENT) || '[]');
} catch (e) { /* ignore */ }

let appReady = false;
let appSaveTimer = null;
const APP_AUTOSAVE = 'hmi.apparatus.autosave.v1';
let appImgCache = new Map();
let appPartDragId = null;

function appParts() { return app.doc && Array.isArray(app.doc.parts) ? app.doc.parts : []; }
function appPipes() { return app.doc && Array.isArray(app.doc.pipes) ? app.doc.pipes : []; }
function appPartById(id) { return appParts().find(p => p.id === id) || null; }
function appPipeById(id) { return appPipes().find(p => p.id === id) || null; }
function appSelectedPart() { return app.selKind === 'part' ? appPartById(app.sel) : null; }
function appSelectedPipe() { return app.selKind === 'pipe' ? appPipeById(app.sel) : null; }

function appNewDoc(name) {
  return {
    version: 1,
    name: name || 'my_apparatus',
    canvas: { w: 800, h: 480, bg: 'transparent' },
    parts: [],
    pipes: [],
  };
}

function appPush() {
  if (!app.doc) return;
  app.undo.push(JSON.stringify(app.doc));
  app.undoTimes.push(Date.now());
  if (app.undo.length > 80) { app.undo.shift(); app.undoTimes.shift(); }
  app.redo.length = 0;
  app.redoTimes.length = 0;
  app.dirty = true;
}

function appUndo() {
  if (!app.undo.length) return;
  app.redo.push(JSON.stringify(app.doc));
  app.redoTimes.push(Date.now());
  app.undoTimes.pop();
  app.doc = JSON.parse(app.undo.pop());
  $('appName').value = app.doc.name || 'my_apparatus';
  app.sel = null; app.selKind = null; app.pipeStart = null;
  renderApp();
}

function appRedo() {
  if (!app.redo.length) return;
  app.undo.push(JSON.stringify(app.doc));
  app.undoTimes.push(Date.now());
  app.redoTimes.pop();
  app.doc = JSON.parse(app.redo.pop());
  $('appName').value = app.doc.name || 'my_apparatus';
  app.sel = null; app.selKind = null; app.pipeStart = null;
  renderApp();
}

function appSetDoc(doc) {
  app.doc = doc || appNewDoc();
  app.doc.canvas = app.doc.canvas || { w: 800, h: 480, bg: 'transparent' };
  app.doc.canvas.bg = app.doc.canvas.bg || 'transparent';
  app.doc.canvas.w = app.doc.canvas.w || 800;
  app.doc.canvas.h = app.doc.canvas.h || 480;
  app.doc.parts = Array.isArray(app.doc.parts) ? app.doc.parts : [];
  app.doc.pipes = Array.isArray(app.doc.pipes) ? app.doc.pipes : [];
  app.undo.length = 0; app.redo.length = 0;
  app.undoTimes.length = 0; app.redoTimes.length = 0;
  app.sel = null; app.selKind = null; app.pipeStart = null;
  app.tool = 'select';
  $('appName').value = app.doc.name || 'my_apparatus';
}

function showView(name) {
  const isApp = name === 'app';
  document.body.classList.toggle('apparatus-view', isApp);
  $('apparatusMain').hidden = !isApp;
  $('screensMain').hidden = isApp;
  $('modesBar').hidden = isApp;
  $('viewScreens').classList.toggle('active', !isApp);
  $('viewApparatus').classList.toggle('active', isApp);
  if (isApp) {
    if (!appReady) initApparatus();
    document.title = (app.dirty ? '* ' : '') + 'HMI · Аппарат';
    setTimeout(fitAppZoom, 30);
  } else {
    if (typeof updateTitle === 'function') updateTitle();
    renderAll();
  }
}

/* ---------------- точки подключения ---------------- */

function partCenter(p) { return { x: p.x + p.w / 2, y: p.y + p.h / 2 }; }

function rotPoint(p, lx, ly) {
  const c = partCenter(p);
  const r = (p.rot || 0) * Math.PI / 180;
  const dx = lx - c.x, dy = ly - c.y;
  return {
    x: c.x + dx * Math.cos(r) - dy * Math.sin(r),
    y: c.y + dx * Math.sin(r) + dy * Math.cos(r),
  };
}

function partPort(p, side) {
  let lx, ly;
  if (side === 'n') { lx = p.x + p.w / 2; ly = p.y; }
  else if (side === 's') { lx = p.x + p.w / 2; ly = p.y + p.h; }
  else if (side === 'w') { lx = p.x; ly = p.y + p.h / 2; }
  else { lx = p.x + p.w; ly = p.y + p.h / 2; }
  if (p.flipX) lx = p.x + p.w - (lx - p.x);
  if (p.flipY) ly = p.y + p.h - (ly - p.y);
  return rotPoint(p, lx, ly);
}

function sideDir(side) {
  if (side === 'n') return { x: 0, y: -1 };
  if (side === 's') return { x: 0, y: 1 };
  if (side === 'w') return { x: -1, y: 0 };
  return { x: 1, y: 0 };
}

function nearestPortPair(a, b) {
  const sides = ['n', 'e', 's', 'w'];
  let best = null;
  for (const sa of sides) {
    const pa = partPort(a, sa);
    for (const sb of sides) {
      const pb = partPort(b, sb);
      const d = Math.hypot(pa.x - pb.x, pa.y - pb.y);
      if (!best || d < best.d) best = { a: sa, b: sb, d };
    }
  }
  return best || { a: 'e', b: 'w' };
}

function pipePoints(pipe) {
  const a = appPartById(pipe.from.part);
  const b = appPartById(pipe.to.part);
  if (!a || !b) return [];
  const pa = partPort(a, pipe.from.side);
  const pb = partPort(b, pipe.to.side);
  const da = sideDir(pipe.from.side);
  const db = sideDir(pipe.to.side);
  const off = 18;
  const p1 = { x: pa.x + da.x * off, y: pa.y + da.y * off };
  const p2 = { x: pb.x + db.x * off, y: pb.y + db.y * off };
  const pts = [pa, p1];
  if (da.x && db.x) {
    const mx = (p1.x + p2.x) / 2;
    pts.push({ x: mx, y: p1.y }, { x: mx, y: p2.y });
  } else if (da.y && db.y) {
    const my = (p1.y + p2.y) / 2;
    pts.push({ x: p1.x, y: my }, { x: p2.x, y: my });
  } else {
    pts.push({ x: p2.x, y: p1.y });
  }
  pts.push(p2, pb);
  return pts;
}

function pipePathD(pipe) {
  const pts = pipePoints(pipe);
  if (!pts.length) return '';
  return 'M ' + pts.map(p => p.x.toFixed(1) + ' ' + p.y.toFixed(1)).join(' L ');
}

function pipeArrowPoints(pipe) {
  const pts = pipePoints(pipe);
  if (pts.length < 2) return null;
  const a = pts[pts.length - 2], b = pts[pts.length - 1];
  const ang = Math.atan2(b.y - a.y, b.x - a.x);
  const size = Math.max(6, (pipe.width || 5) * 2.2);
  const p1 = { x: b.x - Math.cos(ang - 0.45) * size, y: b.y - Math.sin(ang - 0.45) * size };
  const p2 = { x: b.x - Math.cos(ang + 0.45) * size, y: b.y - Math.sin(ang + 0.45) * size };
  return [b, p1, p2];
}

/* ---------------- библиотека ---------------- */

async function loadParts() {
  try {
    const r = await fetch('/api/parts');
    app.library = await r.json();
  } catch (e) {
    app.library = { installed: false, categories: [], parts: [] };
  }
  renderLibrary();
}

function renderLibrary() {
  const cats = $('appCats');
  const grid = $('appParts');
  const empty = $('appLibraryEmpty');
  cats.innerHTML = '';
  grid.innerHTML = '';
  const installed = !!app.library.installed;
  empty.hidden = installed;
  if (!installed) {
    $('appImportInfo').textContent = 'Ожидается папка ' + (app.library.source || 'с деталями');
    return;
  }
  const all = document.createElement('button');
  all.className = 'cat-chip' + (app.cat === 'all' ? ' active' : '');
  all.textContent = 'Все · ' + (app.library.parts || []).length;
  all.onclick = () => { app.cat = 'all'; renderLibrary(); };
  cats.appendChild(all);
  const fav = document.createElement('button');
  fav.className = 'cat-chip' + (app.cat === 'fav' ? ' active' : '');
  fav.textContent = '★ Избранное · ' + app.fav.size;
  fav.onclick = () => { app.cat = 'fav'; renderLibrary(); };
  cats.appendChild(fav);
  if (app.recent.length) {
    const rec = document.createElement('button');
    rec.className = 'cat-chip' + (app.cat === 'recent' ? ' active' : '');
    rec.textContent = 'Недавние';
    rec.onclick = () => { app.cat = 'recent'; renderLibrary(); };
    cats.appendChild(rec);
  }
  for (const c of app.library.categories || []) {
    const b = document.createElement('button');
    b.className = 'cat-chip' + (app.cat === c.id ? ' active' : '');
    b.textContent = c.name.replace(/^\d+_/, '').replace(/_/g, ' ') + ' · ' + c.count;
    b.onclick = () => { app.cat = c.id; renderLibrary(); };
    cats.appendChild(b);
  }
  const q = app.search.toLowerCase();
  let pool = (app.library.parts || []).slice();
  if (app.cat === 'fav') pool = pool.filter(p => app.fav.has(p.id));
  else if (app.cat === 'recent') {
    pool = app.recent.map(id => pool.find(p => p.id === id)).filter(Boolean);
  } else if (app.cat !== 'all') pool = pool.filter(p => p.cat === app.cat);
  const list = pool.filter(p => !q || (p.label || '').toLowerCase().includes(q));
  for (const p of list) {
    const b = document.createElement('button');
    b.className = 'app-part-card';
    b.title = p.label + ' · ' + p.w + '×' + p.h +
      ' — клик: добавить, двойной клик: заменить выбранную';
    b.innerHTML = '<img loading="lazy" src="/api/part?thumb=1&id=' +
      encodeURIComponent(p.id) + '" alt="">' +
      '<span>' + esc(p.label) + '</span>' +
      '<em class="star" title="В избранное">' + (app.fav.has(p.id) ? '★' : '☆') + '</em>';
    b.draggable = true;
    b.ondragstart = (ev) => {
      appPartDragId = p.id;
      ev.dataTransfer.effectAllowed = 'copy';
      ev.dataTransfer.setData('text/plain', p.id);
    };
    b.querySelector('.star').onclick = (ev) => {
      ev.stopPropagation();
      toggleFav(p.id);
      renderLibrary();
    };
    let clickTimer = null;
    b.onclick = () => {
      if (clickTimer) clearTimeout(clickTimer);
      clickTimer = setTimeout(() => { clickTimer = null; addPart(p.id); }, 180);
    };
    b.ondblclick = (ev) => {
      ev.preventDefault();
      if (clickTimer) { clearTimeout(clickTimer); clickTimer = null; }
      replaceSelectedPart(p.id);
    };
    grid.appendChild(b);
  }
  if (!list.length) grid.innerHTML = '<div class="hint-small">Ничего не найдено</div>';
}

function toggleFav(id) {
  if (app.fav.has(id)) app.fav.delete(id); else app.fav.add(id);
  try { localStorage.setItem(APP_FAV, JSON.stringify([...app.fav])); } catch (e) { /* ignore */ }
}

function rememberPart(id) {
  app.recent = [id, ...app.recent.filter(x => x !== id)].slice(0, 12);
  try { localStorage.setItem(APP_RECENT, JSON.stringify(app.recent)); } catch (e) { /* ignore */ }
}

async function importParts() {
  $('appImport').disabled = true;
  setStatus('Импорт деталей: уменьшаю PNG до 1024 px…');
  try {
    const j = await postJson('/api/parts_import', {});
    setStatus('База импортирована: ' + j.parts + ' деталей в ' + j.categories + ' категориях', 'ok');
    await loadParts();
  } catch (e) {
    setStatus('Импорт деталей: ' + e.message, 'err');
  } finally {
    $('appImport').disabled = false;
  }
}

/* ---------------- добавление/выбор ---------------- */

async function partImage(partId) {
  if (appImgCache.has(partId)) return appImgCache.get(partId);
  const url = '/api/part?id=' + encodeURIComponent(partId);
  const img = await loadImage(url);
  appImgCache.set(partId, img);
  return img;
}

function freeSpot(w, h) {
  const W = app.doc.canvas.w, H = app.doc.canvas.h;
  const boxes = appParts().map(p => ({
    x: p.x - 8, y: p.y - 8, w: p.w + 16, h: p.h + 16,
  }));
  for (let y = 20; y + h <= H - 10; y += 30) {
    for (let x = 20; x + w <= W - 10; x += 30) {
      if (!boxes.some(b => x < b.x + b.w && x + w > b.x &&
                           y < b.y + b.h && y + h > b.y)) {
        return { x, y };
      }
    }
  }
  const n = appParts().length;
  return { x: 30 + (n % 6) * 34, y: 30 + (n % 5) * 28 };
}

function addPart(partId) {
  addPartAt(partId, null);
}

function addPartAt(partId, at) {
  const meta = (app.library.parts || []).find(p => p.id === partId);
  if (!meta) return;
  appPush();
  const maxSide = 180;
  const k = Math.min(maxSide / Math.max(1, meta.w), maxSide / Math.max(1, meta.h), 1);
  const w = Math.max(24, Math.round(meta.w * k));
  const h = Math.max(24, Math.round(meta.h * k));
  const spot = at
    ? { x: Math.round(at.x - w / 2), y: Math.round(at.y - h / 2) }
    : freeSpot(w, h);
  const p = {
    id: 'p' + Date.now().toString(36) + Math.random().toString(36).slice(2, 5),
    partId, label: meta.label,
    x: spot.x, y: spot.y, w, h, rot: 0, opacity: 100,
    flipX: false, flipY: false, hidden: false,
  };
  app.doc.parts.push(p);
  app.sel = p.id; app.selKind = 'part';
  rememberPart(partId);
  renderApp();
  return p;
}

function replaceSelectedPart(partId) {
  const p = appSelectedPart();
  const meta = (app.library.parts || []).find(x => x.id === partId);
  if (!p || !meta) return;
  appPush();
  p.partId = partId;
  p.label = meta.label;
  p.flipX = false;
  p.flipY = false;
  setStatus('Деталь заменена: ' + meta.label, 'ok');
  renderApp();
}

function selectApp(kind, id) {
  app.selKind = kind;
  app.sel = id;
  if (kind === 'part') app.selGroup = null;
  renderApp();
}

function deleteAppSelection() {
  if (!app.sel) return;
  appPush();
  if (app.selKind === 'part') {
    app.doc.parts = app.doc.parts.filter(p => p.id !== app.sel);
    app.doc.pipes = app.doc.pipes.filter(p =>
      p.from.part !== app.sel && p.to.part !== app.sel);
  } else {
    app.doc.pipes = app.doc.pipes.filter(p => p.id !== app.sel);
  }
  app.sel = null; app.selKind = null;
  renderApp();
}

function duplicateAppPart() {
  const p = appSelectedPart();
  if (!p) return;
  appPush();
  const c = JSON.parse(JSON.stringify(p));
  c.id = 'p' + Date.now().toString(36) + Math.random().toString(36).slice(2, 5);
  c.x += 18; c.y += 18;
  app.doc.parts.push(c);
  app.sel = c.id;
  renderApp();
}

/* ---------------- рендер ---------------- */

function renderAppCanvasOnly() {
  if (!app.doc) return;
  const cv = $('appCanvas');
  const svg = $('appPipes');
  [...cv.querySelectorAll('.app-part')].forEach(e => e.remove());
  svg.innerHTML = '';
  svg.setAttribute('viewBox', '0 0 ' + app.doc.canvas.w + ' ' + app.doc.canvas.h);
  const bg = app.doc.canvas.bg;
  cv.style.background = bg === 'transparent' ? '' : bg;
  cv.classList.toggle('transparent', bg === 'transparent');
  cv.classList.toggle('pipe-mode', app.tool === 'pipe');

  for (const pipe of appPipes()) {
    const pa = appPartById(pipe.from.part), pb = appPartById(pipe.to.part);
    if ((pa && pa.hidden) || (pb && pb.hidden)) continue;
    const d = pipePathD(pipe);
    if (!d) continue;
    const hit = document.createElementNS('http://www.w3.org/2000/svg', 'path');
    hit.setAttribute('d', d);
    hit.setAttribute('class', 'app-pipe-hit');
    hit.setAttribute('stroke-width', '16');
    hit.dataset.id = pipe.id;
    hit.onpointerdown = (e) => {
      e.stopPropagation();
      selectApp('pipe', pipe.id);
    };
    svg.appendChild(hit);
    const path = document.createElementNS('http://www.w3.org/2000/svg', 'path');
    path.setAttribute('d', d);
    path.setAttribute('class', 'app-pipe' + (app.selKind === 'pipe' && app.sel === pipe.id ? ' selected' : ''));
    path.setAttribute('stroke', pipe.color || '#9AA7B8');
    path.setAttribute('stroke-width', String(pipe.width || 4));
    svg.appendChild(path);
    if (pipe.arrow !== false) {
      const ar = pipeArrowPoints(pipe);
      if (ar) {
        const poly = document.createElementNS('http://www.w3.org/2000/svg', 'polygon');
        poly.setAttribute('points', ar.map(p => p.x.toFixed(1) + ',' + p.y.toFixed(1)).join(' '));
        poly.setAttribute('fill', pipe.color || '#9AA7B8');
        poly.setAttribute('class', 'app-pipe-arrow');
        svg.appendChild(poly);
      }
    }
  }

  for (const p of appParts()) {
    if (p.hidden) continue;
    const el = document.createElement('div');
    el.className = 'app-part' + (app.selKind === 'part' && app.sel === p.id ? ' selected' : '');
    el.dataset.id = p.id;
    el.style.left = p.x + 'px';
    el.style.top = p.y + 'px';
    el.style.width = p.w + 'px';
    el.style.height = p.h + 'px';
    el.style.opacity = (p.opacity == null ? 100 : p.opacity) / 100;
    el.style.transform = 'rotate(' + (p.rot || 0) + 'deg)' +
      (p.flipX ? ' scaleX(-1)' : '') + (p.flipY ? ' scaleY(-1)' : '');
    const img = document.createElement('img');
    img.src = '/api/part?id=' + encodeURIComponent(p.partId);
    img.alt = p.label || '';
    img.draggable = false;
    el.appendChild(img);

    for (const side of ['n', 'e', 's', 'w']) {
      const dot = document.createElement('span');
      dot.className = 'app-port ' + side;
      dot.dataset.side = side;
      dot.title = 'Порт ' + side.toUpperCase();
      dot.onpointerdown = (e) => {
        e.stopPropagation();
        pipePortClick(p, side);
      };
      el.appendChild(dot);
    }
    if (app.selKind === 'part' && app.sel === p.id) {
      for (const h of ['nw', 'ne', 'sw', 'se']) {
        const s = document.createElement('span');
        s.className = 'app-handle ' + h;
        s.dataset.h = h;
        s.onpointerdown = (e) => {
          e.stopPropagation();
          startResize(e, p, h);
        };
        el.appendChild(s);
      }
      const rot = document.createElement('span');
      rot.className = 'app-rot';
      rot.textContent = '⟳';
      rot.title = 'Поворот';
      rot.onpointerdown = (e) => {
        e.stopPropagation();
        startRotate(e, p);
      };
      el.appendChild(rot);
    }
    el.onpointerdown = (e) => {
      if (e.target.classList.contains('app-port')) return;
      if (app.tool === 'pipe') {
        pipePartClick(p);
        return;
      }
      selectApp('part', p.id);
      startMove(e, p);
    };
    el.oncontextmenu = (ev) => {
      ev.preventDefault();
      selectApp('part', p.id);
      showCtxMenu(ev.clientX, ev.clientY, [
        { label: 'Копия', action: duplicateAppPart },
        { label: 'Отразить ↔', action: () => { appPush(); p.flipX = !p.flipX; renderApp(); } },
        { label: 'Отразить ↕', action: () => { appPush(); p.flipY = !p.flipY; renderApp(); } },
        { sep: true },
        { label: 'Удалить', danger: true, action: deleteAppSelection },
      ]);
    };
    cv.appendChild(el);
  }

  renderAppLayers();
  updateAppDirty();
  scheduleAppAutosave();
}

function scheduleAppAutosave() {
  if (!appReady) return;
  if (appSaveTimer) clearTimeout(appSaveTimer);
  appSaveTimer = setTimeout(() => {
    appSaveTimer = null;
    try { localStorage.setItem(APP_AUTOSAVE, JSON.stringify(app.doc)); } catch (e) { /* quota */ }
  }, 700);
}

function renderApp() {
  renderAppCanvasOnly();
  renderAppInspector();
}

let appLayerDragId = null;

function renderAppLayers() {
  const ul = $('appLayers');
  ul.innerHTML = '';
  const flt = (app.layerFilter || '').trim().toLowerCase();
  const parts = appParts().slice().reverse().filter(p =>
    !flt || (p.label || '').toLowerCase().includes(flt) ||
    (p.group || '').toLowerCase().includes(flt));
  const groups = new Map();
  const order = [];
  for (const p of parts) {
    const g = p.group || '';
    if (!groups.has(g)) { groups.set(g, []); order.push(g); }
    groups.get(g).push(p);
  }
  for (const g of order) {
    const list = groups.get(g);
    if (g) {
      const collapsed = app.collapsed.has(g) && !flt;
      const hdr = document.createElement('li');
      hdr.className = 'group-row' + (app.selGroup === g ? ' active' : '');
      hdr.innerHTML = '<span class="arrow">' + (collapsed ? '▸' : '▾') + '</span>' +
        '<span class="n">' + esc(g) + '</span><span class="cnt">' + list.length + '</span>';
      hdr.onclick = (ev) => {
        if (ev.target.classList.contains('arrow')) {
          if (app.collapsed.has(g)) app.collapsed.delete(g);
          else app.collapsed.add(g);
          renderAppLayers();
          return;
        }
        app.selGroup = g;
        app.sel = list[0] ? list[0].id : null;
        app.selKind = 'part';
        renderApp();
      };
      hdr.ondragover = (ev) => { ev.preventDefault(); hdr.classList.add('drop'); };
      hdr.ondragleave = () => hdr.classList.remove('drop');
      hdr.ondrop = (ev) => {
        ev.preventDefault(); hdr.classList.remove('drop');
        const id = appLayerDragId || ev.dataTransfer.getData('text/plain');
        if (id) assignAppGroup(id, g);
      };
      ul.appendChild(hdr);
      if (collapsed) continue;
    }
    for (const p of list) ul.appendChild(appLayerRow(p));
  }
  for (let i = appPipes().length - 1; i >= 0; i--) {
    const p = appPipes()[i];
    const title = 'Труба ' + (i + 1);
    if (flt && !title.toLowerCase().includes(flt)) continue;
    const li = document.createElement('li');
    li.className = app.sel === p.id ? 'active ' : '';
    li.innerHTML = '<span class="t">T</span><span class="n">' + esc(title) + '</span>';
    li.onclick = () => selectApp('pipe', p.id);
    li.oncontextmenu = (ev) => {
      ev.preventDefault(); selectApp('pipe', p.id);
      showCtxMenu(ev.clientX, ev.clientY, [
        { label: 'Удалить трубу', danger: true, action: deleteAppSelection },
      ]);
    };
    ul.appendChild(li);
  }
}

function appLayerRow(p) {
  const li = document.createElement('li');
  li.className = (app.sel === p.id ? 'active ' : '');
  li.dataset.id = p.id;
  li.draggable = true;
  li.title = 'Перетащите, чтобы изменить порядок';
  li.innerHTML = '<span class="t">P</span><span class="n">' + esc(p.label || '') +
    '</span><span class="eye" title="Показать/скрыть">' +
    (p.hidden ? '○' : '●') + '</span>';
  li.onclick = () => { app.selGroup = null; selectApp('part', p.id); };
  li.querySelector('.eye').onclick = (ev) => {
    ev.stopPropagation();
    p.hidden = !p.hidden;
    renderApp();
  };
  li.oncontextmenu = (ev) => {
    ev.preventDefault();
    selectApp('part', p.id);
    showCtxMenu(ev.clientX, ev.clientY, [
      { label: 'Копия', action: duplicateAppPart },
      { label: 'Отразить ↔', action: () => { appPush(); p.flipX = !p.flipX; renderApp(); } },
      { label: 'Отразить ↕', action: () => { appPush(); p.flipY = !p.flipY; renderApp(); } },
      { label: 'Выше', action: () => moveAppPart(p, +1) },
      { label: 'Ниже', action: () => moveAppPart(p, -1) },
      { sep: true },
      { label: 'Удалить', danger: true, action: deleteAppSelection },
    ]);
  };
  li.ondragstart = (ev) => {
    appLayerDragId = p.id;
    ev.dataTransfer.effectAllowed = 'move';
    ev.dataTransfer.setData('text/plain', p.id);
  };
  li.ondragover = (ev) => { ev.preventDefault(); li.classList.add('drop'); };
  li.ondragleave = () => li.classList.remove('drop');
  li.ondrop = (ev) => {
    ev.preventDefault(); li.classList.remove('drop');
    const id = appLayerDragId || ev.dataTransfer.getData('text/plain');
    if (!id || id === p.id) return;
    const box = li.getBoundingClientRect();
    const rows = [...document.querySelectorAll('#appLayers li[data-id]')];
    const fromRow = rows.findIndex(x => x.dataset.id === id);
    const toRow = rows.findIndex(x => x.dataset.id === p.id);
    let above = ev.clientY < box.top + box.height / 2;
    if (Math.abs(ev.clientY - (box.top + box.height / 2)) < 3)
      above = fromRow > toRow;
    reorderAppPart(id, p.id, above);
  };
  return li;
}

function assignAppGroup(id, g) {
  const p = appPartById(id);
  if (!p) return;
  appPush();
  p.group = g;
  renderApp();
}

function reorderAppPart(id, targetId, above) {
  const arr = app.doc.parts;
  const from = arr.findIndex(p => p.id === id);
  const target = arr.find(p => p.id === targetId);
  if (from < 0 || !target) return;
  appPush();
  const p = arr.splice(from, 1)[0];
  let idx = arr.indexOf(target);
  if (above) idx += 1;
  arr.splice(idx, 0, p);
  renderApp();
}

function updateAppDirty() {
  $('appSave').classList.toggle('primary', app.dirty);
  $('appUndo').disabled = app.undo.length === 0;
  $('appRedo').disabled = app.redo.length === 0;
  if (document.body.classList.contains('apparatus-view'))
    document.title = (app.dirty ? '* ' : '') + 'HMI · Аппарат';
}

/* ---------------- перемещение/ресайз ---------------- */

let appDrag = null;

function appPoint(e) {
  const r = $('appCanvas').getBoundingClientRect();
  return { x: (e.clientX - r.left) / app.zoom, y: (e.clientY - r.top) / app.zoom };
}

function startMove(e, p) {
  if (e.button !== 0) return;
  e.preventDefault();
  appPush();
  if (e.altKey) {
    const c = JSON.parse(JSON.stringify(p));
    c.id = 'p' + Date.now().toString(36) + Math.random().toString(36).slice(2, 5);
    app.doc.parts.push(c);
    app.sel = c.id;
    app.selKind = 'part';
    p = c;
    renderAppCanvasOnly();
  }
  $('appCanvas').classList.add('dragging');
  const items = (p.group ? app.doc.parts.filter(x => x.group === p.group) : [p])
    .map(x => ({ p: x, ox: x.x, oy: x.y }));
  appDrag = { mode: 'move', p, items, sx: e.clientX, sy: e.clientY, ox: p.x, oy: p.y };
  window.addEventListener('pointermove', appDragMove);
  window.addEventListener('pointerup', appDragEnd, { once: true });
}

function startResize(e, p, h) {
  if (e.button !== 0) return;
  e.preventDefault();
  appPush();
  $('appCanvas').classList.add('dragging');
  appDrag = { mode: 'resize', p, h, sx: e.clientX, sy: e.clientY,
    ox: p.x, oy: p.y, ow: p.w, oh: p.h, ratio: p.w / Math.max(1, p.h) };
  window.addEventListener('pointermove', appDragMove);
  window.addEventListener('pointerup', appDragEnd, { once: true });
}

function startRotate(e, p) {
  if (e.button !== 0) return;
  e.preventDefault();
  appPush();
  $('appCanvas').classList.add('dragging');
  const c = partCenter(p);
  const pt = appPoint(e);
  appDrag = {
    mode: 'rotate', p, cx: c.x, cy: c.y,
    start: Math.atan2(pt.y - c.y, pt.x - c.x) * 180 / Math.PI - (p.rot || 0),
  };
  window.addEventListener('pointermove', appDragMove);
  window.addEventListener('pointerup', appDragEnd, { once: true });
}

function appDragMove(e) {
  if (!appDrag) return;
  const dx = (e.clientX - appDrag.sx) / app.zoom;
  const dy = (e.clientY - appDrag.sy) / app.zoom;
  const p = appDrag.p;
  if (appDrag.mode === 'move') {
    const dx = (e.clientX - appDrag.sx) / app.zoom;
    const dy = (e.clientY - appDrag.sy) / app.zoom;
    for (const it of appDrag.items) {
      it.p.x = Math.round((it.ox + dx) / 5) * 5;
      it.p.y = Math.round((it.oy + dy) / 5) * 5;
    }
  } else if (appDrag.mode === 'rotate') {
    const pt = appPoint(e);
    let deg = Math.atan2(pt.y - appDrag.cy, pt.x - appDrag.cx) * 180 / Math.PI -
      appDrag.start;
    if (e.shiftKey) deg = Math.round(deg / 15) * 15;
    p.rot = Math.round(deg);
  } else {
    let w = appDrag.ow, h = appDrag.oh;
    if (appDrag.h.includes('e')) w = appDrag.ow + dx;
    if (appDrag.h.includes('w')) w = appDrag.ow - dx;
    if (appDrag.h.includes('s')) h = appDrag.oh + dy;
    if (appDrag.h.includes('n')) h = appDrag.oh - dy;
    w = Math.max(20, w); h = Math.max(20, h);
    if (!e.shiftKey) {
      if (w / Math.max(1, h) > appDrag.ratio) h = w / appDrag.ratio;
      else w = h * appDrag.ratio;
    }
    if (appDrag.h.includes('w')) p.x = appDrag.ox + appDrag.ow - w;
    if (appDrag.h.includes('n')) p.y = appDrag.oy + appDrag.oh - h;
    p.w = Math.round(w / 2) * 2;
    p.h = Math.round(h / 2) * 2;
  }
  renderAppCanvasOnly();
  showCoords(p.x, p.y, p.w, p.h);
}

function appDragEnd() {
  appDrag = null;
  window.removeEventListener('pointermove', appDragMove);
  $('appCanvas').classList.remove('dragging');
  renderApp();
  const p = appSelectedPart();
  if (p) showCoords(p.x, p.y, p.w, p.h);
}

/* ---------------- трубы ---------------- */

function pipePartClick(p) {
  if (!app.pipeStart) {
    app.pipeStart = { part: p.id, side: null };
    setStatus('Труба: выберите вторую деталь или порт', 'ok');
    return;
  }
  if (app.pipeStart.part === p.id) {
    app.pipeStart = null;
    return;
  }
  const a = appPartById(app.pipeStart.part);
  const pair = nearestPortPair(a, p);
  addPipe(app.pipeStart.part, app.pipeStart.side || pair.a, p.id, pair.b);
}

function pipePortClick(p, side) {
  if (!app.pipeStart) {
    app.pipeStart = { part: p.id, side };
    setStatus('Труба: выберите второй порт', 'ok');
    return;
  }
  if (app.pipeStart.part === p.id && app.pipeStart.side === side) {
    app.pipeStart = null;
    return;
  }
  addPipe(app.pipeStart.part, app.pipeStart.side, p.id, side);
}

function addPipe(aId, aSide, bId, bSide) {
  if (aId === bId) { app.pipeStart = null; return; }
  appPush();
  const a = appPartById(aId);
  const b = appPartById(bId);
  let sa = aSide, sb = bSide;
  if (!sa || !sb) {
    const pair = nearestPortPair(a, b);
    sa = sa || pair.a; sb = sb || pair.b;
  }
  const pipe = {
    id: 't' + Date.now().toString(36) + Math.random().toString(36).slice(2, 5),
    from: { part: aId, side: sa },
    to: { part: bId, side: sb },
    color: '#B8C4D6',
    width: 5,
    arrow: true,
  };
  app.doc.pipes.push(pipe);
  app.pipeStart = null;
  app.sel = pipe.id; app.selKind = 'pipe';
  setStatus('Труба добавлена: порты ' + sa.toUpperCase() + ' → ' + sb.toUpperCase(), 'ok');
  renderApp();
}

/* ---------------- инспектор ---------------- */

function renderAppInspector() {
  const ins = $('appInspector');
  ins.innerHTML = '';
  const part = appSelectedPart();
  const pipe = appSelectedPipe();

  if (part) {
    const g = group('Деталь');
    g.appendChild(row('Название', inpText(part.label || '', v => {
      part.label = v; renderAppLayers(); snapshotAppSoon();
    })));
    g.appendChild(row('Подсборка', inpText(part.group || '', v => {
      part.group = v; renderAppLayers(); snapshotAppSoon();
    })));
    const pos = document.createElement('div');
    pos.className = 'row';
    const pair = document.createElement('div');
    pair.className = 'pair';
    pair.appendChild(inpNum(Math.round(part.x), v => { part.x = v || 0; renderAppCanvasOnly(); }, { step: 5 }));
    pair.appendChild(inpNum(Math.round(part.y), v => { part.y = v || 0; renderAppCanvasOnly(); }, { step: 5 }));
    pos.appendChild(document.createElement('label')).textContent = 'X / Y';
    pos.appendChild(pair);
    g.appendChild(pos);
    const sz = document.createElement('div');
    sz.className = 'row';
    const pair2 = document.createElement('div');
    pair2.className = 'pair';
    pair2.appendChild(inpNum(Math.round(part.w), v => { part.w = Math.max(20, v || 20); renderAppCanvasOnly(); }, { min: 20 }));
    pair2.appendChild(inpNum(Math.round(part.h), v => { part.h = Math.max(20, v || 20); renderAppCanvasOnly(); }, { min: 20 }));
    sz.appendChild(document.createElement('label')).textContent = 'Ш / В';
    sz.appendChild(pair2);
    g.appendChild(sz);
    g.appendChild(row('Поворот', inpNum(part.rot || 0, v => { part.rot = clamp(v || 0, -180, 180); renderAppCanvasOnly(); },
      { min: -180, max: 180, step: 1 })));
    g.appendChild(rowRange('Прозрачность', part.opacity == null ? 100 : part.opacity,
      v => { part.opacity = v; renderAppCanvasOnly(); }));
    g.appendChild(rowCheck('Отразить ↔', part.flipX === true,
      v => { part.flipX = v; renderAppCanvasOnly(); }));
    g.appendChild(rowCheck('Отразить ↕', part.flipY === true,
      v => { part.flipY = v; renderAppCanvasOnly(); }));
    const ar = document.createElement('div');
    ar.className = 'actions-row';
    ar.appendChild(btn('Выше', () => moveAppPart(part, +1)));
    ar.appendChild(btn('Ниже', () => moveAppPart(part, -1)));
    ar.appendChild(btn('Копия', duplicateAppPart));
    g.appendChild(ar);
    const ports = document.createElement('div');
    ports.className = 'hint-small';
    ports.textContent = 'Порты: N/E/S/W — серые точки по краям. «Труба» соединяет ближайшие.';
    g.appendChild(ports);
    ins.appendChild(g);

    const act = group('Действия');
    act.appendChild(btn('Удалить деталь', deleteAppSelection, 'danger'));
    ins.appendChild(act);
    return;
  }

  if (pipe) {
    const g = group('Труба');
    g.appendChild(row('Цвет', inpColor(pipe.color || '#9AA7B8', v => {
      pipe.color = v; renderAppCanvasOnly();
    })));
    g.appendChild(rowRange('Толщина', Math.round((pipe.width || 4) * 4), v => {
      pipe.width = Math.max(1, v / 4); renderAppCanvasOnly();
    }));
    g.appendChild(row('От', inpSelect([
      { value: 'n', label: 'N' }, { value: 'e', label: 'E' },
      { value: 's', label: 'S' }, { value: 'w', label: 'W' },
    ], pipe.from.side, v => { pipe.from.side = v; renderAppCanvasOnly(); })));
    g.appendChild(row('До', inpSelect([
      { value: 'n', label: 'N' }, { value: 'e', label: 'E' },
      { value: 's', label: 'S' }, { value: 'w', label: 'W' },
    ], pipe.to.side, v => { pipe.to.side = v; renderAppCanvasOnly(); })));
    g.appendChild(rowCheck('Стрелка потока', pipe.arrow !== false,
      v => { pipe.arrow = v; renderAppCanvasOnly(); }));
    ins.appendChild(g);
    const act = group('Действия');
    act.appendChild(btn('Удалить трубу', deleteAppSelection, 'danger'));
    ins.appendChild(act);
    return;
  }

  const g = group('Аппарат');
  g.appendChild(row('Имя', inpText(app.doc.name || '', v => {
    app.doc.name = v; $('appName').value = v; app.dirty = true; updateAppDirty();
  })));
  g.appendChild(row('Фон', inpSelect([
    { value: 'transparent', label: 'прозрачный' },
    { value: '#0B1118', label: 'тёмный HMI' },
    { value: '#121D2A', label: 'панель' },
  ], app.doc.canvas.bg || 'transparent', v => {
    app.doc.canvas.bg = v; renderApp();
  })));
  const info = document.createElement('div');
  info.className = 'hint-small';
  info.textContent = 'Деталей: ' + appParts().length + ' · труб: ' + appPipes().length +
    '. Холст 800×480, как экран панели.';
  g.appendChild(info);
  ins.appendChild(g);

  const insBtn = group('Вставить в экран');
  const r = document.createElement('div');
  r.className = 'actions-row';
  r.appendChild(btn('PNG', insertAppPng));
  r.appendChild(btn('Группа', insertAppGroup));
  insBtn.appendChild(r);
  insBtn.appendChild(btn('Сохранить аппарат', saveApp));
  ins.appendChild(insBtn);
}

let appSnapTimer = null;
function snapshotAppSoon() {
  app.dirty = true;
  if (appSnapTimer) clearTimeout(appSnapTimer);
  appSnapTimer = setTimeout(() => { appSnapTimer = null; updateAppDirty(); }, 250);
}

function moveAppPart(p, dir) {
  const arr = app.doc.parts;
  const i = arr.indexOf(p);
  const j = i + dir;
  if (i < 0 || j < 0 || j >= arr.length) return;
  appPush();
  [arr[i], arr[j]] = [arr[j], arr[i]];
  renderApp();
}

/* ---------------- масштаб ---------------- */

function applyAppZoom(z) {
  z = clamp(z, 0.4, 3);
  app.zoom = z;
  $('appStage').style.transform = 'scale(' + z + ')';
  $('appStageBox').style.width = Math.round(800 * z) + 'px';
  $('appStageBox').style.height = Math.round(480 * z) + 'px';
  const wrap = document.querySelector('.app-stage-wrap');
  if (wrap) wrap.classList.toggle('zoomed', z > 1);
  document.querySelectorAll('#appZoomBar button').forEach(b => {
    b.classList.toggle('active', Math.abs(parseFloat(b.dataset.azoom) - z) < 0.001);
  });
}

function fitAppZoom() {
  const wrap = document.querySelector('.app-stage-wrap');
  if (!wrap) return;
  const w = wrap.clientWidth - 60;
  const h = wrap.clientHeight - 90;
  const z = Math.min(w / 800, h / 480, 1);
  applyAppZoom(Math.max(0.4, Math.round(z * 20) / 20));
}

function appZoomAt(clientX, clientY, z) {
  const before = $('appCanvas').getBoundingClientRect();
  const cx = (clientX - before.left) / app.zoom;
  const cy = (clientY - before.top) / app.zoom;
  applyAppZoom(z);
  const after = $('appCanvas').getBoundingClientRect();
  const wrap = document.querySelector('.app-stage-wrap');
  wrap.scrollLeft += after.left + cx * app.zoom - clientX;
  wrap.scrollTop += after.top + cy * app.zoom - clientY;
}

/* ---------------- сохранение/открытие ---------------- */

async function saveApp() {
  const name = sanitizeName($('appName').value) || 'my_apparatus';
  app.doc.name = name;
  $('appName').value = name;
  try {
    await postJson('/api/apparatus/save', { name, doc: app.doc });
    app.dirty = false;
    updateAppDirty();
    setStatus('Аппарат сохранён: sdcard_src/apparatus/' + name + '/apparatus.json', 'ok');
    loadApparatusList();
  } catch (e) {
    setStatus('Аппарат не сохранён: ' + e.message, 'err');
  }
}

async function loadApparatusList() {
  const list = $('appOpenList');
  if (!list) return;
  try {
    const r = await fetch('/api/apparatus');
    const j = await r.json();
    list.innerHTML = '';
    if (!j.items || !j.items.length) {
      list.innerHTML = '<div class="hint-small">Пока нет сохранённых аппаратов</div>';
      return;
    }
    for (const it of j.items) {
      const row = document.createElement('div');
      row.className = 'open-row';
      const b = document.createElement('button');
      b.innerHTML = '<span>' + esc(it.name) + '</span><em>' + it.parts + ' деталей</em>';
      b.onclick = () => { $('appOpenModal').hidden = true; openApp(it.name); };
      const del = document.createElement('button');
      del.className = 'danger';
      del.textContent = '×';
      del.onclick = () => deleteApp(it.name);
      row.appendChild(b); row.appendChild(del);
      list.appendChild(row);
    }
  } catch (e) {
    list.innerHTML = '<div class="hint-small">' + esc(e.message) + '</div>';
  }
}

async function openApp(name) {
  try {
    const r = await fetch('/api/apparatus?name=' + encodeURIComponent(name));
    const j = await r.json();
    if (!r.ok) throw new Error(j.error || ('HTTP ' + r.status));
    appSetDoc(j.doc);
    renderApp();
    setStatus('Открыт аппарат «' + name + '»', 'ok');
  } catch (e) {
    setStatus('Не удалось открыть аппарат: ' + e.message, 'err');
  }
}

async function deleteApp(name) {
  if (!confirm('Удалить аппарат «' + name + '»?')) return;
  try {
    await postJson('/api/apparatus/delete', { name });
    setStatus('Аппарат «' + name + '» удалён', 'ok');
    loadApparatusList();
  } catch (e) {
    setStatus('Удалить аппарат: ' + e.message, 'err');
  }
}

function newApp() {
  if (appParts().length && !confirm('Создать новый аппарат? Несохранённое будет потеряно.')) return;
  appSetDoc(appNewDoc());
  renderApp();
}

/* ---------------- вставка в экран ---------------- */

async function flattenBlob() {
  const W = app.doc.canvas.w, H = app.doc.canvas.h;
  const c = document.createElement('canvas');
  c.width = W; c.height = H;
  const ctx = c.getContext('2d');
  if (app.doc.canvas.bg && app.doc.canvas.bg !== 'transparent') {
    ctx.fillStyle = app.doc.canvas.bg;
    ctx.fillRect(0, 0, W, H);
  }
  ctx.lineCap = 'round';
  ctx.lineJoin = 'round';
  for (const pipe of appPipes()) {
    if (appPartById(pipe.from.part)?.hidden || appPartById(pipe.to.part)?.hidden) continue;
    const pts = pipePoints(pipe);
    if (!pts.length) continue;
    ctx.strokeStyle = pipe.color || '#9AA7B8';
    ctx.lineWidth = pipe.width || 4;
    ctx.beginPath();
    ctx.moveTo(pts[0].x, pts[0].y);
    for (let i = 1; i < pts.length; i++) ctx.lineTo(pts[i].x, pts[i].y);
    ctx.stroke();
    if (pipe.arrow !== false) {
      const ar = pipeArrowPoints(pipe);
      if (ar) {
        ctx.fillStyle = pipe.color || '#9AA7B8';
        ctx.beginPath();
        ctx.moveTo(ar[0].x, ar[0].y);
        ctx.lineTo(ar[1].x, ar[1].y);
        ctx.lineTo(ar[2].x, ar[2].y);
        ctx.closePath();
        ctx.fill();
      }
    }
  }
  for (const p of appParts()) {
    if (p.hidden) continue;
    let img;
    try { img = await partImage(p.partId); } catch (e) { continue; }
    ctx.save();
    ctx.globalAlpha = (p.opacity == null ? 100 : p.opacity) / 100;
    const cx = p.x + p.w / 2, cy = p.y + p.h / 2;
    ctx.translate(cx, cy);
    ctx.rotate((p.rot || 0) * Math.PI / 180);
    if (p.flipX) ctx.scale(-1, 1);
    if (p.flipY) ctx.scale(1, -1);
    ctx.drawImage(img, -p.w / 2, -p.h / 2, p.w, p.h);
    ctx.restore();
  }
  return new Promise(res => c.toBlob(res, 'image/png'));
}

async function insertAppPng() {
  try {
    setStatus('Сборка PNG аппарата…');
    const blob = await flattenBlob();
    if (!blob) throw new Error('PNG не создался');
    const base = 'app_' + sanitizeName(app.doc.name || 'apparatus') + '_' +
      Date.now().toString(36);
    const url = URL.createObjectURL(blob);
    state.assets.set(base, { kind: 'png', blob, url, w: 800, h: 480 });
    addImageLayer(base);
    const l = state.layout.layers[state.layout.layers.length - 1];
    l.name = 'Аппарат: ' + (app.doc.name || '');
    l.group = 'apparatus_' + sanitizeName(app.doc.name || 'apparatus');
    l.w = 800; l.h = 480; l.x = 0; l.y = 0;
    pushHistory();
    showView('screens');
    renderAll();
    setStatus('PNG аппарата вставлен в экран', 'ok');
  } catch (e) {
    setStatus('Вставка PNG: ' + e.message, 'err');
  }
}

async function insertAppGroup() {
  try {
    setStatus('Вставка группы деталей…');
    const groupName = 'apparatus_' + sanitizeName(app.doc.name || 'apparatus');
    const used = new Map();
    for (const p of appParts()) {
      if (p.hidden) continue;
      let img;
      try { img = await partImage(p.partId); } catch (e) { continue; }
      let base = used.get(p.partId + (p.flipX || p.flipY ? '|flip' : ''));
      let blob = null;
      if (!base) {
        if (p.flipX || p.flipY) {
          blob = await partBlob(p);
          base = 'libflip_' + p.id;
        } else {
          blob = await fetch('/api/part?id=' + encodeURIComponent(p.partId))
            .then(r => r.blob());
          base = 'lib_' + sanitizeName(p.partId.replace('/', '_'));
        }
        const url = URL.createObjectURL(blob);
        state.assets.set(base, { kind: 'png', blob, url,
          w: img.naturalWidth, h: img.naturalHeight });
        used.set(p.partId + (p.flipX || p.flipY ? '|flip' : ''), base);
      }
      state.layout.layers.push({
        id: uid(), type: 'image', asset: 'assets/' + base + '.png',
        x: p.x, y: p.y, w: p.w, h: p.h, rot: p.rot || 0,
        opacity: p.opacity == null ? 100 : p.opacity,
        name: p.label, group: groupName,
      });
    }
    for (const pipe of appPipes()) {
      if (appPartById(pipe.from.part)?.hidden || appPartById(pipe.to.part)?.hidden) continue;
      const blob = await pipeBlob(pipe);
      if (!blob) continue;
      const img = await loadImage(URL.createObjectURL(blob));
      const base = 'pipe_' + pipe.id;
      state.assets.set(base, {
        kind: 'png', blob, url: URL.createObjectURL(blob),
        w: img.naturalWidth, h: img.naturalHeight,
      });
      const bb = pipeBBox(pipe);
      state.layout.layers.push({
        id: uid(), type: 'image', asset: 'assets/' + base + '.png',
        x: bb.x, y: bb.y, w: bb.w, h: bb.h, rot: 0, opacity: 100,
        name: 'Труба', group: groupName,
      });
    }
    pushHistory();
    showView('screens');
    renderAll();
    setStatus('Группа аппарата вставлена: ' + appParts().length + ' деталей + ' +
      appPipes().length + ' труб', 'ok');
  } catch (e) {
    setStatus('Вставка группы: ' + e.message, 'err');
  }
}

function pipeBBox(pipe) {
  const pts = pipePoints(pipe);
  if (!pts.length) return { x: 0, y: 0, w: 1, h: 1 };
  const xs = pts.map(p => p.x), ys = pts.map(p => p.y);
  const pad = Math.max(8, (pipe.width || 5) * 2.5 + 4);
  const x = Math.min(...xs) - pad, y = Math.min(...ys) - pad;
  return {
    x: Math.round(x), y: Math.round(y),
    w: Math.max(1, Math.round(Math.max(...xs) + pad - x)),
    h: Math.max(1, Math.round(Math.max(...ys) + pad - y)),
  };
}

async function partBlob(p) {
  const img = await partImage(p.partId);
  const c = document.createElement('canvas');
  c.width = Math.max(1, img.naturalWidth || 1);
  c.height = Math.max(1, img.naturalHeight || 1);
  const ctx = c.getContext('2d');
  ctx.translate(p.flipX ? c.width : 0, p.flipY ? c.height : 0);
  ctx.scale(p.flipX ? -1 : 1, p.flipY ? -1 : 1);
  ctx.drawImage(img, 0, 0, c.width, c.height);
  return new Promise(res => c.toBlob(res, 'image/png'));
}

async function pipeBlob(pipe) {  const bb = pipeBBox(pipe);
  const c = document.createElement('canvas');
  c.width = bb.w; c.height = bb.h;
  const ctx = c.getContext('2d');
  ctx.lineCap = 'round'; ctx.lineJoin = 'round';
  ctx.strokeStyle = pipe.color || '#9AA7B8';
  ctx.lineWidth = pipe.width || 4;
  const pts = pipePoints(pipe);
  ctx.beginPath();
  ctx.moveTo(pts[0].x - bb.x, pts[0].y - bb.y);
  for (let i = 1; i < pts.length; i++) ctx.lineTo(pts[i].x - bb.x, pts[i].y - bb.y);
  ctx.stroke();
  if (pipe.arrow !== false) {
    const ar = pipeArrowPoints(pipe);
    if (ar) {
      ctx.fillStyle = pipe.color || '#9AA7B8';
      ctx.beginPath();
      ctx.moveTo(ar[0].x - bb.x, ar[0].y - bb.y);
      ctx.lineTo(ar[1].x - bb.x, ar[1].y - bb.y);
      ctx.lineTo(ar[2].x - bb.x, ar[2].y - bb.y);
      ctx.closePath();
      ctx.fill();
    }
  }
  return new Promise(res => c.toBlob(res, 'image/png'));
}

/* ---------------- запуск ---------------- */

function initApparatus() {
  appReady = true;
  appSetDoc(appNewDoc());
  try {
    const saved = JSON.parse(localStorage.getItem(APP_AUTOSAVE) || 'null');
    if (saved && Array.isArray(saved.parts) && saved.parts.length)
      appSetDoc(saved);
  } catch (e) { /* ignore */ }
  renderApp();

  $('viewScreens').onclick = () => showView('screens');
  $('viewApparatus').onclick = () => showView('app');
  $('appNew').onclick = newApp;
  $('appSave').onclick = saveApp;
  $('appUndo').onclick = appUndo;
  $('appRedo').onclick = appRedo;
  $('appHistory').onclick = showHistory;
  $('appOpen').onclick = () => { $('appOpenModal').hidden = false; loadApparatusList(); };
  $('appOpenClose').onclick = () => { $('appOpenModal').hidden = true; };
  $('appImport').onclick = importParts;
  $('appRefresh').onclick = () => {
    if (confirm('Переимпортировать библиотеку деталей? Файлы будут перезаписаны.'))
      importParts();
  };
  $('appSearch').oninput = () => { app.search = $('appSearch').value; renderLibrary(); };
  $('appPipe').onclick = () => {
    app.tool = app.tool === 'pipe' ? 'select' : 'pipe';
    $('appPipe').classList.toggle('active', app.tool === 'pipe');
    app.pipeStart = null;
    setStatus(app.tool === 'pipe'
      ? 'Труба: нажмите первую деталь/порт, затем вторую'
      : 'Выбор');
    renderApp();
  };
  $('appFlat').onclick = insertAppPng;
  $('appGroup').onclick = insertAppGroup;
  $('appName').oninput = () => {
    app.doc.name = $('appName').value;
    app.dirty = true;
    updateAppDirty();
  };
  $('appLayerSearch').oninput = () => {
    app.layerFilter = $('appLayerSearch').value;
    renderAppLayers();
  };
  const acv = $('appCanvas');
  acv.addEventListener('dragover', (e) => { e.preventDefault(); e.dataTransfer.dropEffect = 'copy'; });
  acv.addEventListener('drop', (e) => {
    e.preventDefault();
    const id = appPartDragId || e.dataTransfer.getData('text/plain');
    if (!id) return;
    const pt = appPoint(e);
    addPartAt(id, pt);
    appPartDragId = null;
  });
  acv.addEventListener('pointermove', (e) => {
    if (appDrag) return;
    const p = appPoint(e);
    showCoords(p.x, p.y);
  });
  acv.addEventListener('pointerleave', () => showCoords(null));
  const appWrap = document.querySelector('.app-stage-wrap');
  appWrap.addEventListener('wheel', (e) => {
    if (!e.ctrlKey) return;
    e.preventDefault();
    const factor = e.deltaY < 0 ? 1.2 : 1 / 1.2;
    appZoomAt(e.clientX, e.clientY, clamp(app.zoom * factor, 0.4, 3));
  }, { passive: false });
  appWrap.addEventListener('pointerdown', (e) => {
    if (!(spaceDown || e.button === 1)) return;
    e.preventDefault(); e.stopPropagation();
    const sl = appWrap.scrollLeft, st = appWrap.scrollTop;
    const sx = e.clientX, sy = e.clientY;
    appWrap.classList.add('panning');
    const move = (ev) => {
      appWrap.scrollLeft = sl - (ev.clientX - sx);
      appWrap.scrollTop = st - (ev.clientY - sy);
    };
    const up = () => {
      appWrap.classList.remove('panning');
      window.removeEventListener('pointermove', move);
    };
    window.addEventListener('pointermove', move);
    window.addEventListener('pointerup', up, { once: true });
  }, true);
  $('appZoomBar').onclick = (e) => {
    const z = e.target.dataset.azoom;
    if (z) applyAppZoom(parseFloat(z));
  };
  document.addEventListener('keydown', (e) => {
    if ($('apparatusMain').hidden) return;
    const t = e.target;
    if (t && (t.tagName === 'INPUT' || t.tagName === 'SELECT' || t.tagName === 'TEXTAREA')) return;
    if (e.code === 'Space') {
      spaceDown = true;
      document.body.classList.add('space-pan');
      e.preventDefault();
      return;
    }
    if (!e.ctrlKey && !e.metaKey && !e.altKey) {
      if (e.key === 'f' || e.key === 'F') { e.preventDefault(); fitAppZoom(); return; }
      if (e.key === '1') { e.preventDefault(); applyAppZoom(1); return; }
      if (e.key === '3') { e.preventDefault(); applyAppZoom(3); return; }
      if (e.key === 'F1') { e.preventDefault(); $('helpModal').hidden = false; return; }
      if (e.key === 'F2') {
        const p = appSelectedPart();
        if (p) {
          e.preventDefault();
          const v = prompt('Имя детали:', p.label || '');
          if (v != null) { p.label = v.slice(0, 40); renderApp(); }
        }
        return;
      }
    }
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'z') {
      e.preventDefault(); e.shiftKey ? appRedo() : appUndo(); return;
    }
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 's') {
      e.preventDefault(); saveApp(); return;
    }
    if (e.key === 'Escape') {
      closeCtxMenu();
      app.pipeStart = null; app.tool = 'select';
      $('appPipe').classList.remove('active');
      selectApp(null, null); return;
    }
    if (e.key === 'Delete' || e.key === 'Backspace') {
      e.preventDefault(); deleteAppSelection();
    }
  });
  window.addEventListener('keyup', (e) => {
    if (e.code === 'Space') {
      spaceDown = false;
      document.body.classList.remove('space-pan');
    }
  });
  window.addEventListener('resize', () => { if (!$('apparatusMain').hidden) fitAppZoom(); });
  loadParts();
  loadApparatusList();
}

initApparatus();
