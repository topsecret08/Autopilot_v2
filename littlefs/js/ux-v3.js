// Automatika PWA — UX-слой v3.
//
// Перенесённые идеи из прототипа v3, но только на реальных данных:
//   * «Почему не стартует» — /api/preflight, /api/hardware и /api/state;
//   * будильник этапа и напоминание об уровне — локальные таймеры, процесс
//     должен быть запущен и не стоять на паузе;
//   * QR-этикетка — встроенный кодировщик (js/qr.js), без внешних запросов;
//   * «Проверить всё» — health/preflight/hardware/wifi;
//   * мастер калибровки весов — реальные /api/calib/scale/*;
//   * сравнение прогонов — /api/history/processes;
//   * подсказка на дашборде по текущему этапу и защитам.
//
// Модуль не импортирует app.js: всё необходимое приходит через init().

const V3_KEYS = {
  alarm: 'automatika.v3.alarm',
  level: 'automatika.v3.level'
};

const MODE_CODE = {
  rectify: 'RECT', distill: 'DIST', nbk: 'NBK', vacuum: 'VAC',
  double: 'DBL', gabriel: 'GABR', beer: 'BEER', pvk: 'PVK', ferment: 'FERM'
};

const MODE_TITLE = {
  rectify: 'Ректификация', distill: 'Перегон', nbk: 'НБК', vacuum: 'Вакуум',
  double: 'Двойная', gabriel: 'Габриэль', beer: 'Пивоварение', pvk: 'ПВК',
  ferment: 'Брожение'
};

let ctx = null;
let timer = null;
let alarmEnabled = false;
let alarmMin = 5;
let alarmLeft = 0;
let levelEnabled = false;
let levelMin = 15;
let levelLeft = 0;
let lastStage = null;
let knownOnline = null;
let runsCache = [];
let printBound = false;

function read(key, fallback) {
  try {
    const raw = localStorage.getItem(key);
    if (raw === null) return fallback;
    return JSON.parse(raw);
  } catch (_) {
    return fallback;
  }
}

function write(key, value) {
  try { localStorage.setItem(key, JSON.stringify(value)); } catch (_) { /* private mode */ }
}

function esc(value) {
  return ctx && ctx.escapeHtml ? ctx.escapeHtml(String(value)) : String(value);
}

function state() {
  return (ctx && ctx.state) || {};
}

function isRunning(s) {
  return !!s.running && !s.paused;
}

// ------------------------------------------------------------------
// Контекстная подсказка
// ------------------------------------------------------------------
function contextText(s) {
  if (!s.httpOnline) {
    return 'Нет связи с платой. Показания устарели, команды не дойдут — проверьте Wi-Fi и питание.';
  }
  if (s.estop) {
    return 'E-STOP разорвал цепь нагрева. Это защита, а не поломка: отпустите кнопку и сбросьте аварию.';
  }
  if (!s.safety) {
    return 'Сработала защита. Нагрев снят, пока авария не сброшена вручную. Проверьте причину.';
  }
  if (s.overflow) {
    return 'Переполнение приёмной ёмкости: клапаны отбора закрыты. Проверьте уровень и снимите защёлку.';
  }
  if (s.paused) {
    return 'Процесс на паузе: нагрев и отбор приостановлены. Можно проверить аппарат, затем продолжить.';
  }
  if (!s.running) {
    return 'Процесс не запущен. Проверьте готовность и выберите режим на плитках ниже.';
  }
  const stage = Number(s.stage);
  if (stage <= 1) {
    return 'Идёт разгон: куб греется. Убедитесь, что охлаждение включено, и не открывайте отбор.';
  }
  if (stage === 2) {
    return 'Колонна выходит на режим. Держите нагрев стабильным и не открывайте отбор.';
  }
  if (stage === 3) {
    return 'Отбор голов. Отбирайте медленно, каплями: будильник этапа предупредит перед телом.';
  }
  if (stage === 4) {
    return 'Отбор тела — самая долгая часть. Следите за температурой и уровнем в приёмнике.';
  }
  if (stage === 5) {
    return 'Пошли хвосты. Можно добрать остаток или остановиться — решайте по крепости.';
  }
  if (stage >= 7) {
    return 'Завершение: нагрев снят, клапаны закрыты. Сохраните отчёт и QR-этикетку партии.';
  }
  return 'Процесс работает. Следите за температурой колонны и уровнем в приёмной ёмкости.';
}

export function hintMarkup() {
  return '<p id="v3-context-hint" class="hint v3-context-hint" role="status"></p>';
}

function updateHint() {
  const node = document.getElementById('v3-context-hint');
  if (node) node.textContent = contextText(state());
}

// ------------------------------------------------------------------
// Готовность к запуску / «почему не стартует»
// ------------------------------------------------------------------
function readinessRows(pre, hw) {
  const s = state();
  const rows = [];
  const checks = (pre && pre.checks) || {};
  const keyMissing = !!(ctx && ctx.hasApiKey && !ctx.hasApiKey());

  if (!s.httpOnline && !keyMissing) {
    rows.push({ title: 'Нет связи', text: 'Показания устарели, команды не дойдут.', action: 'retry', label: 'Повторить связь' });
  }
  if (s.estop) {
    rows.push({ title: 'E-STOP нажат', text: 'Физически разорвана цепь нагрева. Это защита, а не поломка.', action: 'estop', label: 'Я отпустил кнопку' });
  }
  if (!s.safety) {
    rows.push({ title: 'Авария не сброшена', text: 'Защита остаётся включённой, пока её не снимут вручную.', action: 'safety', label: 'Сбросить аварию' });
  }
  if (s.overflow) {
    rows.push({ title: 'Переполнение', text: 'Клапаны отбора закрыты, нагрев ограничен.', action: 'overflow', label: 'Снять блокировку' });
  }
  if (s.levelRequiredFault) {
    rows.push({ title: 'Мало жидкости', text: 'Работать «на сухую» нельзя: ТЭН и датчик перегреются.', action: 'sensors', label: 'Проверить уровень' });
  }
  if (pre && checks.cube_sensor === false) {
    rows.push({ title: 'Нет датчика куба', text: 'Без показаний куба контроллер не начнёт нагрев.', action: 'sensors', label: 'Проверить датчики' });
  }
  if (pre && checks.column_sensor === false) {
    rows.push({ title: 'Нет датчика колонны', text: 'Без показаний колонны невозможно вести отбор.', action: 'sensors', label: 'Проверить датчики' });
  }
  if (pre && checks.estop_clear === false && !s.estop) {
    rows.push({ title: 'Цепь E-STOP не готова', text: 'Проверьте кнопку и линию аварийного останова.', action: 'sensors', label: 'Проверить датчики' });
  }

  const modes = (hw && Array.isArray(hw.modes)) ? hw.modes : [];
  const mode = modes.find((m) => m && m.id === s.mode);
  if (mode && !mode.ready) {
    rows.push({
      title: 'Не хватает оборудования',
      text: mode.reason ? String(mode.reason) : ('Режим «' + (MODE_TITLE[s.mode] || s.mode) + '» не готов.'),
      action: 'hardware', label: 'Что не хватает'
    });
  }

  if (!s.httpOnline && rows.length === 0) {
    rows.push({ title: 'Нет связи', text: 'Не удалось получить состояние платы.', action: 'retry', label: 'Повторить связь' });
  }
  if (s.actionsBlocked && s.actionsBlockReason && rows.length === 0) {
    rows.push({ title: 'Команды заблокированы', text: String(s.actionsBlockReason), action: 'recheck', label: 'Проверить снова' });
  }
  if (!pre && !hw && !keyMissing) {
    rows.push({ title: 'Проверка недоступна', text: 'Не удалось получить /api/preflight.', action: 'recheck', label: 'Повторить' });
  }
  if (keyMissing) {
    rows.push({ title: 'Нет ключа доступа', text: 'Плата не принимает команды без ключа.', action: 'key', label: 'Ввести ключ' });
  }
  return rows;
}

function renderReadiness(rows) {
  const root = document.getElementById('v3-readiness');
  if (!root) return;
  if (!rows.length) {
    root.innerHTML = `
      <div class="v3-ready">
        <strong>Всё готово — можно запускать</strong>
        <span class="hint">Проверьте E-STOP, датчики и уровень в приёмной ёмкости.</span>
      </div>
      <div class="btn-row mt-8">
        <button class="btn btn-primary" type="button" data-v3-action="start">Пуск</button>
      </div>`;
    return;
  }
  root.innerHTML = rows.map((row) => `
    <div class="v3-blocker">
      <div class="card-row-main">
        <div class="card-row-title">${esc(row.title)}</div>
        <div class="card-row-sub">${esc(row.text)}</div>
      </div>
      <button class="btn btn-secondary v3-blocker-action" type="button"
              data-v3-action="${esc(row.action)}">${esc(row.label)}</button>
    </div>
  `).join('');
}

export async function loadReadiness() {
  const root = document.getElementById('v3-readiness');
  if (!root || !ctx) return;
  if (!ctx.hasApiKey || !ctx.hasApiKey()) {
    renderReadiness(readinessRows(null, null));
    return;
  }
  root.innerHTML = '<div class="empty">Проверка…</div>';

  const [preR, hwR] = await Promise.allSettled([
    ctx.api('/api/preflight').then((r) => (r.ok ? r.json() : null)),
    ctx.api('/api/hardware').then((r) => (r.ok ? r.json() : null))
  ]);
  const pre = preR.status === 'fulfilled' ? preR.value : null;
  const hw = hwR.status === 'fulfilled' ? hwR.value : null;
  renderReadiness(readinessRows(pre, hw));
}

export function showStartBlock(reason) {
  const text = String(reason || '').trim();
  if (text) {
    const human = /estop/i.test(text)
      ? 'E-STOP активен: отпустите кнопку.'
      : (/safety/i.test(text) ? 'Сработала защита: авария не сброшена.' : text);
    ctx.toast(human);
  }
  if (document.getElementById('v3-readiness')) {
    loadReadiness();
    const root = document.getElementById('v3-readiness');
    if (root) root.scrollIntoView({ behavior: 'smooth', block: 'center' });
  }
}

function readinessSection(title) {
  return `
    <section class="section">
      <div class="section-title">${title}</div>
      <div id="v3-readiness" class="card"><div class="empty">Проверка…</div></div>
      <div class="btn-row mt-8">
        <button class="btn btn-secondary btn-block" type="button" data-v3-action="recheck">Проверить снова</button>
      </div>
    </section>`;
}

// ------------------------------------------------------------------
// Будильник этапа и напоминание об уровне
// ------------------------------------------------------------------
function remindersMarkup() {
  return `
    <section class="section">
      <div class="section-title">Напоминания</div>
      <div class="card">
        <div class="v3-reminder-row">
          <label class="v3-check" for="v3-alarm-enabled">
            <input id="v3-alarm-enabled" type="checkbox">
            <span>Будильник этапа</span>
          </label>
          <select id="v3-alarm-min" class="input v3-select" aria-label="Интервал будильника">
            <option value="3">3 мин</option>
            <option value="5">5 мин</option>
            <option value="10">10 мин</option>
            <option value="15">15 мин</option>
          </select>
        </div>
        <div id="v3-alarm-countdown" class="hint">Выключено</div>

        <div class="v3-reminder-row mt-8">
          <label class="v3-check" for="v3-level-enabled">
            <input id="v3-level-enabled" type="checkbox">
            <span>Проверить уровень</span>
          </label>
          <select id="v3-level-min" class="input v3-select" aria-label="Интервал проверки уровня">
            <option value="10">10 мин</option>
            <option value="15">15 мин</option>
            <option value="20">20 мин</option>
            <option value="30">30 мин</option>
          </select>
        </div>
        <div id="v3-level-countdown" class="hint">Выключено</div>
        <div class="btn-row mt-8">
          <button class="btn btn-secondary" type="button" data-v3-action="level-done">Проверил(а)</button>
          <button class="btn btn-secondary" type="button" data-v3-action="level-snooze">+5 минут</button>
        </div>
      </div>
    </section>`;
}

function fmtLeft(seconds) {
  const total = Math.max(0, Math.round(seconds));
  const m = Math.floor(total / 60);
  const s = total % 60;
  return String(m).padStart(2, '0') + ':' + String(s).padStart(2, '0');
}

function fireAlarm() {
  const stageName = (ctx && ctx.stageName) ? ctx.stageName(state().stage) : 'этап';
  ctx.toast('Будильник этапа: ' + stageName);
  if (ctx.ux && ctx.ux.beep) ctx.ux.beep(880, 500);
  if (ctx.ux && ctx.ux.notify) {
    ctx.ux.notify('Automatika', 'Пора проверить этап: ' + stageName, { critical: false });
  }
}

function fireLevel() {
  ctx.toast('Пора проверить уровень в приёмной ёмкости');
  if (ctx.ux && ctx.ux.beep) ctx.ux.beep(660, 400);
  if (ctx.ux && ctx.ux.notify) {
    ctx.ux.notify('Automatika', 'Проверьте уровень в приёмной ёмкости');
  }
}

function tick() {
  const alarmNode = document.getElementById('v3-alarm-countdown');
  const levelNode = document.getElementById('v3-level-countdown');
  if (!alarmNode && !levelNode) return;

  const s = state();

  if (lastStage !== null && s.stage !== lastStage && isRunning(s) && alarmEnabled) {
    alarmLeft = alarmMin * 60;
  }
  lastStage = s.stage;

  if (alarmNode) {
    if (!alarmEnabled) {
      alarmNode.textContent = 'Выключено';
    } else if (!isRunning(s)) {
      alarmNode.textContent = 'Ждёт запуска процесса';
    } else {
      alarmLeft -= 1;
      if (alarmLeft <= 0) {
        fireAlarm();
        alarmLeft = alarmMin * 60;
      }
      alarmNode.textContent = 'До напоминания: ' + fmtLeft(alarmLeft);
    }
  }

  if (levelNode) {
    if (!levelEnabled) {
      levelNode.textContent = 'Выключено';
    } else if (!isRunning(s)) {
      levelNode.textContent = 'Ждёт запуска процесса';
    } else {
      levelLeft -= 1;
      if (levelLeft <= 0) {
        fireLevel();
        levelLeft = levelMin * 60;
      }
      levelNode.textContent = 'Проверить уровень через: ' + fmtLeft(levelLeft);
    }
  }
}

function startTimer() {
  if (timer) clearInterval(timer);
  timer = setInterval(tick, 1000);
}

function loadReminderSettings() {
  alarmEnabled = read(V3_KEYS.alarm, false) === true;
  alarmMin = Number(read(V3_KEYS.alarm + '.min', 5)) || 5;
  levelEnabled = read(V3_KEYS.level, false) === true;
  levelMin = Number(read(V3_KEYS.level + '.min', 15)) || 15;
  alarmLeft = alarmMin * 60;
  levelLeft = levelMin * 60;
}

function bindReminders() {
  const alarmBox = document.getElementById('v3-alarm-enabled');
  const alarmSel = document.getElementById('v3-alarm-min');
  const levelBox = document.getElementById('v3-level-enabled');
  const levelSel = document.getElementById('v3-level-min');
  if (alarmBox) {
    alarmBox.checked = alarmEnabled;
    alarmBox.addEventListener('change', () => {
      alarmEnabled = alarmBox.checked;
      write(V3_KEYS.alarm, alarmEnabled);
      alarmLeft = alarmMin * 60;
      tick();
    });
  }
  if (alarmSel) {
    alarmSel.value = String(alarmMin);
    alarmSel.addEventListener('change', () => {
      alarmMin = Number(alarmSel.value) || 5;
      write(V3_KEYS.alarm + '.min', alarmMin);
      alarmLeft = alarmMin * 60;
      tick();
    });
  }
  if (levelBox) {
    levelBox.checked = levelEnabled;
    levelBox.addEventListener('change', () => {
      levelEnabled = levelBox.checked;
      write(V3_KEYS.level, levelEnabled);
      levelLeft = levelMin * 60;
      tick();
    });
  }
  if (levelSel) {
    levelSel.value = String(levelMin);
    levelSel.addEventListener('change', () => {
      levelMin = Number(levelSel.value) || 15;
      write(V3_KEYS.level + '.min', levelMin);
      levelLeft = levelMin * 60;
      tick();
    });
  }
  tick();
}

// ------------------------------------------------------------------
// QR-этикетка
// ------------------------------------------------------------------
function qrSvg(matrix) {
  const n = matrix.length;
  const quiet = 4;
  const size = n + quiet * 2;
  let d = '';
  for (let y = 0; y < n; y++) {
    for (let x = 0; x < n; x++) {
      if (matrix[y][x]) d += 'M' + (x + quiet) + ' ' + (y + quiet) + 'h1v1h-1z';
    }
  }
  return `<svg class="v3-qr" viewBox="0 0 ${size} ${size}" role="img"
    aria-label="QR-код партии" shape-rendering="crispEdges">
    <rect width="${size}" height="${size}" fill="#ffffff"></rect>
    <path d="${d}" fill="#000000"></path>
  </svg>`;
}

function batchCode(seed) {
  const n = Number(seed);
  const base = Number.isFinite(n) ? Math.abs(Math.trunc(n)) : Date.now();
  return 'A' + (base % 0x10000).toString(16).toUpperCase().padStart(4, '0');
}

function ensureLabel() {
  let modal = document.getElementById('v3-label-modal');
  if (modal) return modal;
  modal = document.createElement('div');
  modal.id = 'v3-label-modal';
  modal.className = 'temp-modal';
  modal.innerHTML = `
    <div class="temp-sheet v3-label-sheet" role="dialog" aria-modal="true"
         aria-labelledby="v3-label-title">
      <div class="temp-head">
        <div>
          <div class="temp-title" id="v3-label-title">QR-этикетка партии</div>
          <div class="temp-sub">82 мм · печать только этикетки</div>
        </div>
        <button id="v3-label-close" class="btn btn-icon" type="button"
                data-v3-close-label aria-label="Закрыть">×</button>
      </div>
      <div id="v3-label-body"></div>
      <div class="btn-row mt-8 v3-no-print">
        <button class="btn btn-secondary" type="button" data-v3-close-label>Закрыть</button>
        <button class="btn btn-primary" type="button" data-v3-print>Печать</button>
      </div>
    </div>`;
  document.body.appendChild(modal);
  modal.addEventListener('click', (event) => {
    if (event.target === modal) closeLabel();
  });
  if (!printBound) {
    printBound = true;
    window.addEventListener('afterprint', () => {
      document.body.classList.remove('v3-print-label');
    });
  }
  return modal;
}

function closeLabel() {
  const modal = document.getElementById('v3-label-modal');
  if (modal) modal.classList.remove('open');
  document.body.classList.remove('v3-print-label');
  document.body.classList.toggle('modal-open',
    !!document.querySelector('.temp-modal.open'));
}

export function openLabel(run) {
  if (!ctx) return;
  const s = state();
  const now = new Date();
  const data = run || {
    date: now.toISOString(),
    mode: s.mode,
    volume: ctx.volumeMl ? ctx.volumeMl() : 0,
    abv: Number(s.abv),
    code: batchCode(now.getTime())
  };
  const date = String(data.date || now.toISOString()).slice(0, 10);
  const mode = data.mode || s.mode || 'distill';
  const modeName = MODE_TITLE[mode] || ctx.modeTitle(mode) || String(mode);
  const volume = Math.max(0, Math.round(Number(data.volume) || 0));
  const abv = Number.isFinite(Number(data.abv)) && Number(data.abv) > 0
    ? Math.round(Number(data.abv)) + '%' : '—';
  const code = data.code || batchCode(now.getTime());
  const payload = 'AUT|' + code + '|' + date + '|' +
    (MODE_CODE[mode] || 'MODE') + '|' + volume + 'ml|' + abv;

  let qr = '';
  try {
    const lib = window.QR;
    if (!lib || typeof lib.encode !== 'function') throw new Error('no qr');
    qr = qrSvg(lib.encode(payload));
  } catch (_) {
    qr = '<div class="hint">Текст не помещается в QR. Код партии: <strong>' +
      esc(code) + '</strong></div>';
  }

  const modal = ensureLabel();
  const body = modal.querySelector('#v3-label-body');
  if (body) {
    body.innerHTML = `
      <div class="v3-label">
        <div class="v3-label-head">Automatika · этикетка партии</div>
        <div class="v3-label-line"><span>Дата</span><strong>${esc(date)}</strong></div>
        <div class="v3-label-line"><span>Режим</span><strong>${esc(modeName)}</strong></div>
        <div class="v3-label-line"><span>Объём</span><strong>${volume} мл</strong></div>
        <div class="v3-label-line"><span>Крепость</span><strong>${esc(abv)}</strong></div>
        <div class="v3-label-line"><span>Код партии</span><strong>${esc(code)}</strong></div>
        <div class="v3-label-qr">${qr}</div>
      </div>`;
  }
  modal.classList.add('open');
  document.body.classList.add('modal-open');
}

function printLabel() {
  document.body.classList.add('v3-print-label');
  window.print();
  setTimeout(() => document.body.classList.remove('v3-print-label'), 1500);
}

// ------------------------------------------------------------------
// «Проверить всё»
// ------------------------------------------------------------------
function checkAllMarkup() {
  return `
    <section class="section">
      <div class="section-title">Проверить всё</div>
      <div class="card">
        <p class="hint">Последовательно проверяет E-STOP, датчики, клапаны,
          нагрев, уровень, Wi-Fi, память и ключ доступа.</p>
        <div class="btn-row mt-8">
          <button class="btn btn-primary btn-block" type="button"
                  data-v3-action="checkall">Проверить всё</button>
        </div>
        <div id="v3-checkall-results" class="mt-8"></div>
      </div>
    </section>`;
}

async function getJson(path) {
  try {
    const response = await ctx.api(path);
    if (!response.ok) return null;
    return await response.json();
  } catch (_) {
    return null;
  }
}

function checkRow(ok, title, detail) {
  return `
    <div class="v3-check-row ${ok ? 'ok' : 'bad'}">
      <span class="v3-check-mark" aria-hidden="true">${ok ? '✓' : '!'}</span>
      <div class="card-row-main">
        <div class="card-row-title">${esc(title)}</div>
        ${detail ? `<div class="card-row-sub">${esc(detail)}</div>` : ''}
      </div>
    </div>`;
}

export async function runCheckAll() {
  const root = document.getElementById('v3-checkall-results');
  if (!root || !ctx) return;
  root.innerHTML = '<div class="empty">Проверка…</div>';

  const [s, pre, hw, health, wifi] = await Promise.all([
    getJson('/api/state'), getJson('/api/preflight'), getJson('/api/hardware'),
    getJson('/api/health'), getJson('/api/wifi/status')
  ]);
  const live = s || state();
  const checks = (pre && pre.checks) || {};
  const devices = (hw && hw.devices) || {};
  const rows = [];

  rows.push(checkRow(!live.estop && checks.estop_clear !== false,
    'E-STOP', live.estop ? 'Кнопка нажата или обрыв линии' : 'Цепь в норме'));
  rows.push(checkRow(checks.cube_sensor !== false,
    'Датчик куба', checks.cube_sensor === false ? 'Нет показаний' : 'Показания есть'));
  rows.push(checkRow(checks.column_sensor !== false,
    'Датчик колонны', checks.column_sensor === false ? 'Нет показаний' : 'Показания есть'));
  rows.push(checkRow(devices.valves !== 0,
    'Клапаны', devices.valves === 0 ? 'Не отмечены в профиле' : 'Профиль настроен'));
  rows.push(checkRow(!!(live.regulator_ready === undefined ? live.regulatorReady : live.regulator_ready),
    'Нагрев (SSR)', live.regulator_error || 'Регулятор готов'));
  rows.push(checkRow(!live.level_required_fault,
    'Уровень жидкости', live.level_required_fault ? 'Мало жидкости в кубе' : 'Аварий нет'));
  rows.push(checkRow(!!(wifi && (wifi.connected || wifi.state === 'connected')),
    'Wi-Fi', wifi && wifi.ip ? String(wifi.ip) : 'Нет подключения'));
  const heap = Number(health && health.free_heap);
  rows.push(checkRow(!Number.isFinite(heap) || heap > 40000,
    'Память', Number.isFinite(heap) ? Math.round(heap / 1024) + ' КБ свободно' : 'Нет данных'));
  rows.push(checkRow(!!(ctx.hasApiKey && ctx.hasApiKey()),
    'Ключ доступа', ctx.hasApiKey && ctx.hasApiKey() ? 'Задан' : 'Не задан'));

  root.innerHTML = rows.join('');
  const bad = (root.querySelectorAll('.v3-check-row.bad') || []).length;
  ctx.toast(bad ? 'Проверка: замечаний — ' + bad : 'Проверка пройдена');
  if (bad) {
    const note = document.createElement('div');
    note.className = 'hint mt-8';
    note.textContent = 'Замечания разобраны в карточке «Готовность к запуску».';
    root.appendChild(note);
  }
}

// ------------------------------------------------------------------
// Мастер калибровки весов
// ------------------------------------------------------------------
function scaleMarkup() {
  return `
    <section class="section">
      <div class="section-title">Мастер калибровки весов</div>
      <div class="card">
        <ol class="v3-steps">
          <li>Снимите всё с платформы и нажмите «Тара».</li>
          <li>Поставьте гирю или ёмкость известного веса и нажмите «Эталон».</li>
          <li>Повторно поставьте эталон и нажмите «Проверка»: расхождение
            меньше 1 % — калибровка точная.</li>
        </ol>
        <div class="field">
          <label class="field-label" for="v3-scale-known">Вес эталона, г</label>
          <input id="v3-scale-known" class="input" type="number" min="1"
                 max="50000" step="1" value="1000">
        </div>
        <div class="btn-row mt-8">
          <button class="btn btn-secondary" type="button" data-v3-scale="tare">Тара</button>
          <button class="btn btn-secondary" type="button" data-v3-scale="start">Эталон</button>
          <button class="btn btn-secondary" type="button" data-v3-scale="check">Проверка</button>
        </div>
        <div id="v3-scale-status" class="hint mt-8">Шаг 1: снимите груз с платформы.</div>
      </div>
    </section>`;
}

function scaleStatus(text) {
  const node = document.getElementById('v3-scale-status');
  if (node) node.textContent = text;
}

async function scaleTare() {
  const response = await ctx.postJson('/api/calib/scale/tare', {});
  if (!response.ok) {
    const detail = await response.json().catch(() => ({}));
    throw new Error(detail.error || String(response.status));
  }
  scaleStatus('Тара снята. Поставьте эталон и нажмите «Эталон».');
  ctx.toast('Тара снята');
}

async function scaleStart() {
  const input = document.getElementById('v3-scale-known');
  const known = Number(input && input.value) || 1000;
  if (!(known > 1 && known < 50000)) {
    ctx.toast('Укажите вес эталона от 1 до 50000 г');
    return;
  }
  const response = await ctx.postJson('/api/calib/scale/start', { known_g: known });
  if (!response.ok) {
    const detail = await response.json().catch(() => ({}));
    throw new Error(detail.error || String(response.status));
  }
  scaleStatus('Калибровка идёт. Держите эталон на платформе…');
  const started = Date.now();
  while (Date.now() - started < 15000) {
    await new Promise((resolve) => setTimeout(resolve, 700));
    const live = await getJson('/api/state');
    if (live && live.scale_ready) {
      const measured = Number(live.scale_g);
      const shown = Number.isFinite(measured) ? measured.toFixed(1) : '—';
      scaleStatus('Калибровка сохранена. Показание: ' + shown +
        ' г. Теперь нажмите «Проверка».');
      ctx.toast('Калибровка сохранена');
      return;
    }
  }
  scaleStatus('Калибровка не завершилась. Проверьте весы и повторите.');
}

async function scaleCheck() {
  const input = document.getElementById('v3-scale-known');
  const known = Number(input && input.value) || 1000;
  const live = await getJson('/api/state');
  if (!live || !live.scale_ready) {
    scaleStatus('Весы не готовы. Сначала выполните тару и калибровку.');
    return;
  }
  const measured = Number(live.scale_g);
  if (!Number.isFinite(measured)) {
    scaleStatus('Нет показаний весов.');
    return;
  }
  const error = Math.abs(measured - known) / known * 100;
  if (error < 1) {
    scaleStatus('Показание ' + measured.toFixed(1) + ' г, расхождение ' +
      error.toFixed(2) + ' %. Калибровку можно применять.');
  } else {
    scaleStatus('Показание ' + measured.toFixed(1) + ' г, расхождение ' +
      error.toFixed(2) + ' %. Повторите калибровку.');
  }
}

// ------------------------------------------------------------------
// Пороги безопасности
// ------------------------------------------------------------------
function thresholdsMarkup() {
  return `
    <section class="section">
      <div class="section-title">Пороги безопасности</div>
      <div class="card">
        <div class="card-row"><span class="card-row-title">Куб</span><span class="card-row-value">110 °C</span></div>
        <div class="card-row"><span class="card-row-title">Колонна</span><span class="card-row-value">100 °C</span></div>
        <div class="card-row"><span class="card-row-title">Давление</span><span class="card-row-value">0.8 бар</span></div>
        <div class="card-row"><span class="card-row-title">Поток воды</span><span class="card-row-value">0.3 л/мин</span></div>
        <p class="hint mt-8">При этих значениях защита снимает нагрев
          автоматически. Пороги заданы в main/config.h.</p>
      </div>
    </section>`;
}

// ------------------------------------------------------------------
// Сравнение прогонов
// ------------------------------------------------------------------
function runsMarkup() {
  return `
    <section class="section">
      <div class="section-title">Сравнение прогонов</div>
      <div class="card">
        <div id="v3-runs-compare"><div class="empty">Загрузка…</div></div>
      </div>
    </section>`;
}

function runLabel(run) {
  const id = run.id ?? run.process_id ?? '?';
  const date = run.started_ms
    ? new Date(Number(run.started_ms)).toLocaleDateString('ru-RU')
    : ('#' + id);
  return '#' + id + ' · ' + date;
}

function runVolume(run) {
  return Math.max(0, Math.round(
    (Number(run.heads_ml) || 0) + (Number(run.body_ml) || 0) + (Number(run.tails_ml) || 0)
  ));
}

function diffText(value, unit) {
  if (!Number.isFinite(value)) return '—';
  const rounded = Math.abs(value) >= 10 ? Math.round(value) : value.toFixed(1);
  return (value > 0 ? '+' : (value < 0 ? '−' : '')) + Math.abs(rounded) + ' ' + unit;
}

export async function loadRuns() {
  const root = document.getElementById('v3-runs-compare');
  if (!root || !ctx) return;
  if (!ctx.hasApiKey || !ctx.hasApiKey()) {
    root.innerHTML = '<div class="empty">Задайте API-ключ, чтобы увидеть историю.</div>';
    return;
  }
  const data = await getJson('/api/history/processes?limit=12');
  const items = Array.isArray(data) ? data : ((data && (data.items || data.processes)) || []);
  runsCache = items;
  if (!items.length) {
    root.innerHTML = '<div class="empty">Прогонов пока нет.</div>';
    return;
  }
  const options = items.map((run, index) => {
    const id = run.id ?? run.process_id ?? index;
    return `<option value="${index}">${esc(runLabel(run))} · ${runVolume(run)} мл</option>`;
  }).join('');
  root.innerHTML = `
    <div class="v3-compare-selects">
      <label class="field">
        <span class="field-label">Прогон A</span>
        <select id="v3-run-a" class="input">${options}</select>
      </label>
      <label class="field">
        <span class="field-label">Прогон B</span>
        <select id="v3-run-b" class="input">${options}</select>
      </label>
    </div>
    <div class="btn-row mt-8">
      <button class="btn btn-primary btn-block" type="button" data-v3-compare>Сравнить</button>
    </div>
    <div id="v3-compare-result" class="mt-8"></div>`;

  const b = root.querySelector('#v3-run-b');
  if (b && items.length > 1) b.value = '1';
}

export function compareRuns() {
  const root = document.getElementById('v3-compare-result');
  const aSel = document.getElementById('v3-run-a');
  const bSel = document.getElementById('v3-run-b');
  if (!root || !aSel || !bSel) return;
  const a = runsCache[Number(aSel.value)];
  const b = runsCache[Number(bSel.value)];
  if (!a || !b) return;

  const volA = runVolume(a);
  const volB = runVolume(b);
  const durA = Number(a.duration_sec) || 0;
  const durB = Number(b.duration_sec) || 0;
  const rateA = Number(a.rating) || 0;
  const rateB = Number(b.rating) || 0;

  const rows = [
    ['Объём', volA + ' мл', volB + ' мл', diffText(volB - volA, 'мл')],
    ['Длительность', Math.round(durA / 60) + ' мин', Math.round(durB / 60) + ' мин',
      diffText((durB - durA) / 60, 'мин')],
    ['Рейтинг', rateA ? String(rateA) : '—', rateB ? String(rateB) : '—',
      (rateA && rateB) ? diffText(rateB - rateA, '') : '—']
  ];

  const dv = volB - volA;
  const dd = durB - durA;
  const verdict = [];
  verdict.push(dv > 0 ? 'Во втором прогоне объём больше на ' + Math.round(dv) + ' мл.'
    : (dv < 0 ? 'Во втором прогоне объём меньше на ' + Math.round(-dv) + ' мл.'
      : 'Объём не изменился.'));
  verdict.push(dd > 0 ? 'Длительность выросла на ' + Math.round(dd / 60) + ' мин.'
    : (dd < 0 ? 'Длительность сократилась на ' + Math.round(-dd / 60) + ' мин.'
      : 'Длительность не изменилась.'));
  if (rateA && rateB) {
    verdict.push(rateB > rateA ? 'Рейтинг выше — проверьте, что изменилось в журнале.'
      : (rateB < rateA ? 'Рейтинг ниже — посмотрите тревоги и температуру.' : 'Рейтинг совпадает.'));
  }

  root.innerHTML = `
    <table class="v3-compare-table">
      <thead><tr><th>Параметр</th><th>A</th><th>B</th><th>Разница</th></tr></thead>
      <tbody>${rows.map((r) => `<tr><td>${r[0]}</td><td>${r[1]}</td><td>${r[2]}</td><td>${r[3]}</td></tr>`).join('')}</tbody>
    </table>
    <p class="hint mt-8">${esc(verdict.join(' '))}</p>`;
}

// ------------------------------------------------------------------
// Разметка и привязка
// ------------------------------------------------------------------
export function dashboardMarkup() {
  return `
    ${readinessSection('Готовность к запуску')}
    ${remindersMarkup()}
    <section class="section">
      <div class="btn-row">
        <button class="btn btn-secondary btn-block" type="button"
                data-v3-label="current">🏷️ QR-этикетка партии</button>
      </div>
    </section>`;
}

export function healthMarkup() {
  return `
    ${readinessSection('Почему не стартует')}
    ${checkAllMarkup()}
    ${scaleMarkup()}
    ${thresholdsMarkup()}
    ${runsMarkup()}`;
}

export function bindDashboard() {
  if (!ctx) return;
  loadReminderSettings();
  bindReminders();
  startTimer();
  loadReadiness();
  updateHint();
}

export function bindHealth() {
  if (!ctx) return;
  loadReminderSettings();
  startTimer();
  loadReadiness();
  loadRuns();
}

export function onState() {
  const s = state();
  if (knownOnline === null) {
    knownOnline = !!s.httpOnline;
    if (s.httpOnline) loadReadiness();
  } else if (knownOnline !== !!s.httpOnline) {
    knownOnline = !!s.httpOnline;
    loadReadiness();
  }
  updateHint();
}

// ------------------------------------------------------------------
// Делегированные обработчики
// ------------------------------------------------------------------
async function handleAction(action) {
  if (!ctx) return;
  if (action === 'retry') {
    await ctx.pollState();
    loadReadiness();
  } else if (action === 'estop') {
    await ctx.pollState();
    loadReadiness();
  } else if (action === 'safety') {
    await ctx.runAction('safety');
    setTimeout(loadReadiness, 600);
  } else if (action === 'overflow') {
    await ctx.runAction('overflow-reset');
    setTimeout(loadReadiness, 600);
  } else if (action === 'sensors') {
    ctx.showPage('sensors');
  } else if (action === 'hardware') {
    ctx.showPage('hardware');
  } else if (action === 'key') {
    await ctx.promptApiKey();
    loadReadiness();
  } else if (action === 'start') {
    await ctx.runAction('start', { mode: state().mode });
    setTimeout(loadReadiness, 800);
  } else if (action === 'recheck') {
    await ctx.pollState();
    loadReadiness();
  } else if (action === 'level-done') {
    levelLeft = levelMin * 60;
    ctx.toast('Уровень проверен');
    tick();
  } else if (action === 'level-snooze') {
    levelLeft += 5 * 60;
    ctx.toast('Напоминание отложено на 5 минут');
    tick();
  } else if (action === 'checkall') {
    runCheckAll();
  }
}

function bindDelegates() {
  document.addEventListener('click', (event) => {
    const actionEl = event.target.closest('[data-v3-action]');
    if (actionEl) {
      event.preventDefault();
      handleAction(actionEl.getAttribute('data-v3-action'));
      return;
    }
    if (event.target.closest('[data-v3-print]')) {
      event.preventDefault();
      printLabel();
      return;
    }
    if (event.target.closest('[data-v3-close-label]')) {
      event.preventDefault();
      closeLabel();
      return;
    }
    if (event.target.closest('[data-v3-compare]')) {
      event.preventDefault();
      compareRuns();
      return;
    }
    const labelEl = event.target.closest('[data-v3-label]');
    if (labelEl) {
      event.preventDefault();
      openLabel(null);
      return;
    }
    const scaleEl = event.target.closest('[data-v3-scale]');
    if (scaleEl) {
      event.preventDefault();
      const step = scaleEl.getAttribute('data-v3-scale');
      const run = step === 'tare' ? scaleTare : (step === 'start' ? scaleStart : scaleCheck);
      run().catch((error) => {
        scaleStatus('Ошибка: ' + (error && error.message ? error.message : 'нет связи'));
        if (ctx && ctx.toast) ctx.toast('Калибровка не выполнена');
      });
    }
  });

  document.addEventListener('keydown', (event) => {
    if (event.key !== 'Escape') return;
    const modal = document.getElementById('v3-label-modal');
    if (modal && modal.classList.contains('open')) closeLabel();
  });
}

export function init(options) {
  ctx = options || null;
  if (!ctx) return;
  loadReminderSettings();
  bindDelegates();
}

export function openLabelForRun(run, extra) {
  const merged = Object.assign({}, run || {});
  if (extra) Object.assign(merged, extra);
  openLabel(merged);
}
