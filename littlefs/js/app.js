// Autopilot PWA — glass UI.
//
// Работает только с реальными эндпоинтами прошивки:
//   GET  /api/state, /api/control, /api/health, /api/events,
//        /api/storage/status (capability-контракт хранилища)
//   POST /api/start, /api/pause, /api/stop, /api/power, /api/safety,
//        /api/control
// Телеметрия — /ws/telemetry. Никаких несуществующих /api/fraction
// и /api/sensors/* здесь нет.

import {
  MENU,
  groupForPage,
  pageTitle,
  renderTabBar,
  renderSubMenu
} from './menu.js';
import { initTabSwipe, initEdgeBack } from './tab-swipe.js';
import { initPullToRefresh } from './pull-refresh.js';
import { attachSwipeAction } from './swipe-delete.js';
import { haptic } from './gestures.js';
import { updateSession, updateMinimizeState } from './session-widget.js';
import {
  parseStorageStatus,
  storageStatusLabel,
  storageStatusLines
} from './storage-status.js';
import {
  fetchHmiAccess,
  fetchTable,
  fetchTableCsv,
  uploadFile
} from './hmi-service.js';
import * as ux from './ux.js';
import * as uxV3 from './ux-v3.js';
import * as deviceSettings from './device-settings.js';
import './qr.js';

const $ = (sel, root = document) => root.querySelector(sel);
const $$ = (sel, root = document) => Array.from(root.querySelectorAll(sel));

const APP_VERSION = 'V2.3.7';

const STAGE_NAMES = [
  'Ожидание', 'Нагрев', 'Стабилизация', 'Головы', 'Тело',
  'Хвосты', 'Охлаждение', 'Готово', 'Проверка', 'Прогрев',
  'Работа', 'Ошибка'
];

const state = {
  tc: NaN,
  ts: NaN,
  power: 0,
  powerAuto: 0,
  powerManual: false,
  regulator: 0,
  regulatorReady: false,
  regulatorGpio: -1,
  pwmFreq: 0,
  pwmResolution: 0,
  pwmInverted: false,
  analogRange: 0,
  analogMin: 0,
  analogMax: 100,
  ssvrSqrt: true,
  regulatorError: '',
  rate: 0,
  level: 0,
  pressure: 0,
  vacuum: 0,
  flow: -1,
  scaleMl: -1,
  jacket: -1,
  tank: -1,
  stage: 0,
  running: 0,
  paused: 0,
  heads: 0,
  body: 0,
  tails: 0,
  safety: 1,
  estop: 0,
  overflow: false,
  estopHealthy: true,
  service: false,
  levelRequiredFault: false,
  actionsBlocked: false,
  actionsBlockReason: '',
  abv: 0,
  abvValid: true,
  boostActive: false,
  boostPower: 50,
  boostStopCube: 70,
  boostStopCol: 80,
  coolGuard: false,
  finishActive: false,
  finishLeft: 0,
  scaleG: NaN,
  mode: 'distill',
  online: false,
  httpOnline: false
};

let ws = null;
let wsRetry = null;
let wsLastMessageAt = 0;
let wsOpenedAt = 0;
let statePollBusy = false;
let lastFullStateAt = 0;
const FULL_STATE_RECONCILE_MS = 30000;
let chart = null;
let chartData = [];
let chartAnomalies = [];
let tempEvents = [];
let tempSaveTick = 0;
let hardwareProfile = null;
let storageInfo = null;
let currentPage = 'dashboard';
let logEvents = [];
let logFilter = 'all';
let simTimer = null;

const TEMP_HISTORY_MAX = 7200;          // ~2 часа при 1 Гц
const TEMP_HISTORY_KEY = 'autopilot.tempHistory';
const TEMP_HISTORY_TTL = 6 * 3600;      // хранить не старше 6 часов
let powerDragging = false;
let deferredPrompt = null;

const selectionState = {
  stage: 3,
  tFix: 0,
  openTime: 0,
  closeTime: 0,
  countdown: 0,
  ethanolMl: 0,
  ethanolPercent: 0,
  valveOpen: false,
  enabled: false,
  active: false
};

const paramDefs = {};

// ------------------------------------------------------------------
// API
// ------------------------------------------------------------------
let setupMode = false;

async function detectSetupMode() {
  try {
    const response = await fetch('/api/wifi/status');
    if (!response.ok) { setupMode = false; return; }
    const data = await response.json();
    setupMode = data.state === 'provisioning' || data.state === 'fallback-ap';
  } catch (_) {
    setupMode = false;
  }
  updateSetupHints();
}

function setupHintMarkup() {
  return `
    <div class="setup-hint-body">
      <span>Устройство в режиме настройки. Можно выбрать Wi-Fi и ввести пароль.</span>
      <div class="btn-row mt-8">
        <button class="btn btn-secondary" type="button" data-setup-action="wifi">Перейти к Wi-Fi</button>
      </div>
    </div>
  `;
}

function updateSetupHints() {
  const show = setupMode;
  for (const selector of ['#setup-banner', '#network-setup-hint']) {
    const node = $(selector);
    if (!node) continue;
    node.classList.toggle('hidden', !show);
    if (show) node.innerHTML = setupHintMarkup();
  }
}

async function api(path, options = {}) {
  const headers = Object.assign(
    { 'Content-Type': 'application/json' },
    options.headers || {}
  );
  return fetch(path, Object.assign({}, options, { headers }));
}

async function postJson(path, body) {
  if (commandsBlocked()) throw new Error('commands blocked');
  return api(path, {
    method: 'POST',
    body: body === undefined ? undefined : JSON.stringify(body)
  });
}

// Хранилище: capabilities приходят с контроллера, а не из локальных догадок.

// Адрес сервиса HMI кэшируется на время вкладки.
let hmiAccess = null;

async function ensureHmiAccess(force = false) {
  if (hmiAccess && !force) return hmiAccess;
  hmiAccess = await fetchHmiAccess();
  return hmiAccess;
}

function hmiErrorText(err) {
  const code = err && err.code ? err.code : 'ошибка';
  return `HMI: ${code}`;
}

function addActionButton(parent, label, onClick, enabled, hint) {
  const btn = document.createElement('button');
  btn.type = 'button';
  btn.className = 'btn btn-small';
  btn.textContent = label;
  btn.disabled = !enabled;
  if (hint) btn.title = hint;
  if (enabled) btn.addEventListener('click', onClick);
  parent.appendChild(btn);
  return btn;
}

function renderStorageStatusBlock() {
  const node = $('#storage-status');
  if (!node) return;
  node.textContent = '';
  for (const line of [storageStatusLabel(storageInfo), ...storageStatusLines(storageInfo)]) {
    const row = document.createElement('div');
    row.className = 'card-row';
    const title = document.createElement('span');
    title.className = 'card-row-title';
    title.textContent = line;
    row.appendChild(title);
    node.appendChild(row);
  }

  // Действия выводим из capability-флагов, а не из догадок.
  const caps = (storageInfo && storageInfo.hmiCapabilities) || {};
  const actions = document.createElement('div');
  actions.className = 'card-row';
  addActionButton(actions, 'Проверить', () => loadStorageStatus(true), true,
    'Повторная проба сервиса HMI (без TTL)');
  addActionButton(actions, 'История HMI', () => loadHmiHistory(), !!caps.dbExport,
    caps.dbExport ? '' : 'HMI не отдаёт экспорт БД');
  addActionButton(actions, 'CSV истории', () => downloadHmiCsv(), !!caps.dbExport,
    caps.dbExport ? '' : 'HMI не отдаёт экспорт БД');
  addActionButton(actions, 'Загрузить рецепт', () => pickHmiFile(),
    !!(caps.writeEnabled && caps.fileWrite),
    caps.writeEnabled && caps.fileWrite ? '' : 'Запись на HMI выключена');
  node.appendChild(actions);
}

async function loadStorageStatus(force = false) {
  try {
    const path = force ? '/api/storage/status?refresh=1' : '/api/storage/status';
    const response = await api(path);
    if (!response.ok) throw new Error(String(response.status));
    storageInfo = parseStorageStatus(await response.json());
  } catch (_) {
    storageInfo = null;
  }
  renderStorageStatusBlock();
}

function historyColumns(rows) {
  const preferred = ['id', 'started_ms', 'type', 'body_ml', 'duration_sec'];
  const first = rows[0] || {};
  const cols = preferred.filter((key) => key in first);
  if (cols.length) return cols;
  return Object.keys(first).slice(0, 3);
}

function renderHmiHistory(rows) {
  const block = $('#hmi-history');
  if (!block) return;
  block.textContent = '';
  if (!rows.length) {
    block.innerHTML = '<div class="empty">История пуста</div>';
    return;
  }
  const cols = historyColumns(rows);
  for (const row of rows.slice(0, 20)) {
    const line = cols.map((key) => `${key}: ${row[key] ?? '—'}`).join(' · ');
    const el = document.createElement('div');
    el.className = 'card-row';
    const title = document.createElement('span');
    title.className = 'card-row-title';
    title.textContent = line;
    el.appendChild(title);
    block.appendChild(el);
  }
  if (rows.length > 20) {
    const more = document.createElement('div');
    more.className = 'card-row';
    more.textContent = `показано 20 из ${rows.length}`;
    block.appendChild(more);
  }
}

async function loadHmiHistory() {
  const block = $('#hmi-history');
  if (block) block.innerHTML = '<div class="empty">Загрузка…</div>';
  try {
    const access = await ensureHmiAccess();
    renderHmiHistory(await fetchTable(access, 'processes'));
  } catch (err) {
    if (block) block.innerHTML = `<div class="empty">${hmiErrorText(err)}</div>`;
  }
}

async function downloadHmiCsv() {
  try {
    const access = await ensureHmiAccess();
    const csv = await fetchTableCsv(access, 'processes');
    const url = URL.createObjectURL(new Blob([csv], { type: 'text/csv;charset=utf-8' }));
    const link = document.createElement('a');
    link.href = url;
    link.download = 'hmi-processes.csv';
    document.body.appendChild(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(url), 10000);
    toast('CSV истории скачан');
  } catch (err) {
    toast(hmiErrorText(err));
  }
}

function pickHmiFile() {
  const input = document.createElement('input');
  input.type = 'file';
  input.accept = '.json,.csv,.txt,.md';
  input.addEventListener('change', async () => {
    const file = input.files && input.files[0];
    if (!file) return;
    if (file.size > 1024 * 1024) {
      toast('Файл больше 1 МБ');
      return;
    }
    try {
      const access = await ensureHmiAccess();
      await uploadFile(access, file, { domain: 'recipes' });
      toast(`Загружено на HMI: ${file.name}`);
    } catch (err) {
      toast(hmiErrorText(err));
    }
  });
  input.click();
}

// ------------------------------------------------------------------
// Toast и статус
// ------------------------------------------------------------------
let toastTimer = null;
function toast(message) {
  let el = $('#toast');
  if (!el) {
    el = document.createElement('div');
    el.id = 'toast';
    el.className = 'toast';
    el.setAttribute('role', 'status');
    document.body.appendChild(el);
  }
  el.textContent = message;
  el.classList.add('show');
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => el.classList.remove('show'), 2800);
}

// Наблюдатель и симулятор — только чтение. Проверка стоит и в postJson,
// чтобы случайная кнопка на любой странице не отправила команду.
function commandsBlocked() {
  const uxSettings = ux.getSettings();
  if (uxSettings.observer) {
    toast('Режим наблюдателя: команды отключены');
    return true;
  }
  if (uxSettings.sim) {
    toast('Симулятор: команды отключены');
    return true;
  }
  return false;
}

function setStatus(online) {
  state.online = online;
  const dot = $('#connection-status');
  const label = $('#connection-label');
  if (!dot || !label) return;

  const alarm = !!state.estop || !state.safety;
  const overflow = !!state.overflow;
  dot.className = 'status-dot ' +
    (alarm || overflow ? 'warn' : (online ? 'online' : 'offline'));
  if (alarm) label.textContent = 'Авария';
  else if (overflow) label.textContent = 'Перелив';
  else label.textContent = online ? 'Online' : 'Offline';
}

// ------------------------------------------------------------------
// Телеметрия
// ------------------------------------------------------------------
function wsUrl() {
  const proto = location.protocol === 'https:' ? 'wss://' : 'ws://';
  return proto + location.host + '/ws/telemetry';
}

async function connectWS() {
  if (ux.getSettings().sim) return;
  if (ws && (ws.readyState === WebSocket.OPEN || ws.readyState === WebSocket.CONNECTING)) return;

  let socket;
  try {
    socket = new WebSocket(wsUrl());
    ws = socket;
  } catch (_) {
    scheduleWS();
    return;
  }

  socket.onopen = () => {
    if (ws !== socket) return;
    wsOpenedAt = Date.now();
    if (wsRetry) { clearTimeout(wsRetry); wsRetry = null; }
    // Request a snapshot immediately; the server also streams once per second.
    try { socket.send('get'); } catch (_) {}
  };

  socket.onmessage = (event) => {
    if (ws !== socket) return;
    let frame;
    try { frame = JSON.parse(event.data); } catch (_) { return; }
    if (!frame || typeof frame !== 'object' || Array.isArray(frame)) return;
    wsLastMessageAt = Date.now();
    applyTelemetry(frame);
  };

  socket.onerror = () => { try { socket.close(); } catch (_) {} };
  socket.onclose = () => {
    if (ws !== socket) return;
    ws = null;
    if (ux.getSettings().sim) return;
    if (!state.httpOnline) setStatus(false);
    scheduleWS();
  };
}

function scheduleWS() {
  if (wsRetry) return;
  wsRetry = setTimeout(() => { wsRetry = null; connectWS(); }, 3000);
}

function monitorWS() {
  if (document.hidden || ux.getSettings().sim) return;
  if (!ws) {
    if (!wsRetry) connectWS();
    return;
  }
  if (ws.readyState === WebSocket.OPEN) {
    const activityAt = Math.max(wsOpenedAt, wsLastMessageAt);
    if (activityAt > 0 && Date.now() - activityAt > 7000) {
      try { ws.close(); } catch (_) {}
    }
  } else if (ws.readyState === WebSocket.CLOSED && !wsRetry) {
    connectWS();
  }
}

function hasFreshTelemetry() {
  return !!(ws && ws.readyState === WebSocket.OPEN &&
    wsLastMessageAt > 0 && Date.now() - wsLastMessageAt < 5000);
}

// Смена состояния процесса меняет, какие параметры можно править:
// перечитываем описание параметров, иначе блокировки устареют до перезагрузки.
function setRunning(value) {
  const changed = !!state.running !== !!value;
  state.running = value;
  if (changed) loadParamDefs();
}

function applyTelemetry(frame) {
  if (ux.getSettings().sim) return;
  if (typeof frame.tc === 'number') state.tc = frame.tc;
  if (typeof frame.ts === 'number') state.ts = frame.ts;
  if (typeof frame.p === 'number') state.power = frame.p;
  if (typeof frame.p_auto === 'number') state.powerAuto = frame.p_auto;
  if (typeof frame.p_manual === 'number') state.powerManual = !!frame.p_manual;
  if (typeof frame.m === 'number') state.rate = frame.m;
  if (typeof frame.lv === 'number') state.level = frame.lv;
  if (typeof frame.stg === 'number') state.stage = frame.stg;
  if (typeof frame.r === 'number') setRunning(frame.r);
  if (typeof frame.paused === 'number') state.paused = frame.paused;
  if (typeof frame.mode === 'string') state.mode = frame.mode;
  if (typeof frame.sa === 'number') state.safety = frame.sa;
  if (typeof frame.es === 'number') state.estop = frame.es;
  if (typeof frame.estop_healthy === 'number') state.estopHealthy = !!frame.estop_healthy;
  if (typeof frame.level_required_fault === 'number') state.levelRequiredFault = !!frame.level_required_fault;
  if (typeof frame.actions_blocked === 'number') state.actionsBlocked = !!frame.actions_blocked;
  if (typeof frame.pressure === 'number') state.pressure = frame.pressure;
  if (typeof frame.vacuum === 'number') state.vacuum = frame.vacuum;
  if (typeof frame.heads === 'number') state.heads = frame.heads;
  if (typeof frame.body === 'number') state.body = frame.body;
  if (typeof frame.tails === 'number') state.tails = frame.tails;
  if (typeof frame.jacket === 'number') state.jacket = frame.jacket;
  if (typeof frame.tank === 'number') state.tank = frame.tank;
  if (typeof frame.elapsed === 'number') state.elapsed = frame.elapsed;
  if (typeof frame.scale_g === 'number') state.scaleG = frame.scale_g;
  if (typeof frame.scale_ml === 'number') state.scaleMl = frame.scale_ml;
  if (typeof frame.scale_flow === 'number') state.flow = frame.scale_flow;
  if (typeof frame.overflow_latched === 'number') state.overflow = !!frame.overflow_latched;
  if (typeof frame.fl === 'number') state.flood = !!frame.fl;
  if (typeof frame.eq === 'number') state.eqLock = !!frame.eq;
  if (typeof frame.vg === 'number') state.volumeGuard = !!frame.vg;
  if (typeof frame.nf === 'number') state.volumeNoFlow = !!frame.nf;
  if (typeof frame.vo === 'number') state.volumeOverflow = !!frame.vo;
  if (typeof frame.ph === 'number') state.predictiveHeat = !!frame.ph;
  if (typeof frame.qs === 'number') state.quality = frame.qs;
  if (typeof frame.boost_active === 'number') state.boostActive = !!frame.boost_active;
  if (typeof frame.cool_guard === 'number') state.coolGuard = !!frame.cool_guard;
  if (typeof frame.finish_active === 'number') state.finishActive = !!frame.finish_active;
  if (typeof frame.finish_left_s === 'number') state.finishLeft = frame.finish_left_s;
  if (typeof frame.boost_power === 'number') state.boostPower = frame.boost_power;
  if (typeof frame.boost_stop_cube === 'number') state.boostStopCube = frame.boost_stop_cube;
  if (typeof frame.boost_stop_col === 'number') state.boostStopCol = frame.boost_stop_col;
  if (typeof frame.mb_abv === 'number') state.abv = frame.mb_abv;
  if (typeof frame.abv_est_valid === 'number') state.abvValid = !!frame.abv_est_valid;

  state.httpOnline = true;
  setStatus(true);
  ux.track(uxSnapshot());
  updateSession({
    running: !!state.running,
    visible: currentPage === 'dashboard',
    stage: STAGE_NAMES[state.stage] || '—',
    tSteam: Number(state.ts),
    countdown: selectionState.countdown
  });
  updateMinimizeState(currentPage === 'dashboard' ? 'dashboard' : 'group',
                      state.running);
  updateModeTiles();
  renderLiveValues();
  uxV3.onState();
  pushChartPoint();
}

async function pollState() {
  if (document.hidden || ux.getSettings().sim || statePollBusy ||
      (hasFreshTelemetry() && Date.now() - lastFullStateAt < FULL_STATE_RECONCILE_MS)) return;
  statePollBusy = true;
  try {
    const response = await api('/api/state');
    if (!response.ok) throw new Error(`HTTP ${response.status}`);
    const data = await response.json();
    state.httpOnline = true;
    if (typeof data.cube !== 'undefined') state.tc = data.cube;
    if (typeof data.col !== 'undefined') state.ts = data.col;
    if (typeof data.power !== 'undefined') state.power = data.power;
    if (typeof data.power_auto !== 'undefined') state.powerAuto = data.power_auto;
    if (typeof data.power_manual !== 'undefined') state.powerManual = !!data.power_manual;
    if (typeof data.regulator !== 'undefined') state.regulator = data.regulator;
    if (typeof data.regulator_ready !== 'undefined') state.regulatorReady = !!data.regulator_ready;
    if (typeof data.regulator_gpio !== 'undefined') state.regulatorGpio = data.regulator_gpio;
    if (typeof data.pwm_freq_hz !== 'undefined') state.pwmFreq = data.pwm_freq_hz;
    if (typeof data.pwm_resolution !== 'undefined') state.pwmResolution = data.pwm_resolution;
    if (typeof data.pwm_inverted !== 'undefined') state.pwmInverted = !!data.pwm_inverted;
    if (typeof data.analog_range !== 'undefined') state.analogRange = data.analog_range;
    if (typeof data.analog_min_pct !== 'undefined') state.analogMin = data.analog_min_pct;
    if (typeof data.analog_max_pct !== 'undefined') state.analogMax = data.analog_max_pct;
    if (typeof data.ssvr_power_sqrt !== 'undefined') state.ssvrSqrt = !!data.ssvr_power_sqrt;
    if (typeof data.service !== 'undefined') state.service = !!data.service;
    if (typeof data.estop_healthy !== 'undefined') state.estopHealthy = !!data.estop_healthy;
    if (typeof data.level_required_fault !== 'undefined') state.levelRequiredFault = !!data.level_required_fault;
    if (typeof data.mode !== 'undefined') state.mode = String(data.mode);
    if (typeof data.pressure !== 'undefined') state.pressure = Number(data.pressure);
    if (typeof data.vacuum !== 'undefined') state.vacuum = Number(data.vacuum);
    if (typeof data.level !== 'undefined') state.level = Number(data.level);
    if (typeof data.scale_ml !== 'undefined') state.scaleMl = Number(data.scale_ml);
    if (typeof data.jacket !== 'undefined') state.jacket = Number(data.jacket);
    if (typeof data.tank !== 'undefined') state.tank = Number(data.tank);
    if (typeof data.regulator_error !== 'undefined') state.regulatorError = data.regulator_error;
    if (typeof data.stage !== 'undefined') state.stage = data.stage;
    if (typeof data.running !== 'undefined') setRunning(data.running);
    if (typeof data.paused !== 'undefined') state.paused = data.paused;
    if (typeof data.heads !== 'undefined') state.heads = data.heads;
    if (typeof data.body !== 'undefined') state.body = data.body;
    if (typeof data.tails !== 'undefined') state.tails = data.tails;
    if (typeof data.safety !== 'undefined') state.safety = data.safety;
    if (typeof data.estop !== 'undefined') state.estop = data.estop;
    if (typeof data.actions_blocked !== 'undefined') state.actionsBlocked = !!data.actions_blocked;
    if (typeof data.actions_block_reason !== 'undefined') state.actionsBlockReason = String(data.actions_block_reason || '');
    if (typeof data.mb_abv !== 'undefined') state.abv = Number(data.mb_abv);
    // Контроллер без поля считается достоверным: ложных пометок не будет.
    state.abvValid = typeof data.abv_est_valid === 'undefined'
      ? true : !!data.abv_est_valid;
    if (typeof data.boost_active !== 'undefined') state.boostActive = !!data.boost_active;
    if (typeof data.cool_guard !== 'undefined') state.coolGuard = !!data.cool_guard;
    if (typeof data.finish_active !== 'undefined') state.finishActive = !!data.finish_active;
    if (typeof data.finish_left_s !== 'undefined') state.finishLeft = Number(data.finish_left_s);
    if (typeof data.boost_power !== 'undefined') state.boostPower = Number(data.boost_power);
    if (typeof data.boost_stop_cube !== 'undefined') state.boostStopCube = Number(data.boost_stop_cube);
    if (typeof data.boost_stop_col !== 'undefined') state.boostStopCol = Number(data.boost_stop_col);
    if (typeof data.scale_g !== 'undefined') state.scaleG = Number(data.scale_g);
    if (typeof data.overflow_latched !== 'undefined') {
      state.overflow = !!data.overflow_latched;
    }
    lastFullStateAt = Date.now();
    setStatus(true);
    ux.track(uxSnapshot());
    updateSession({
      running: !!state.running,
      visible: currentPage === 'dashboard',
      stage: STAGE_NAMES[state.stage] || '—',
      tSteam: Number(state.ts),
      countdown: selectionState.countdown
    });
    updateMinimizeState(currentPage === 'dashboard' ? 'dashboard' : 'group',
                        state.running);
    updateModeTiles();
    renderLiveValues();
    uxV3.onState();
    pushChartPoint();
  } catch (_) {
    if (!hasFreshTelemetry()) {
      state.httpOnline = false;
      setStatus(false);
    }
  } finally {
    statePollBusy = false;
  }
}

// Демо-режим: не трогает устройство и не отправляет команды. Через четыре
// секунды имитирует переполнение, чтобы проверить баннер и звук.
function setSimulator(enabled) {
  if (simTimer) {
    clearInterval(simTimer);
    simTimer = null;
  }
  if (!enabled) {
    state.online = false;
    setStatus(false);
    toast('Симулятор выключен');
    connectWS();
    pollState();
    return;
  }

  let tick = 0;
  state.online = true;
  setStatus(true);
  toast('Симулятор: демонстрационные данные');
  simTimer = setInterval(() => {
    tick += 1;
    state.tc = 78 + Math.sin(tick / 5) * 2.2;
    state.ts = 55 + Math.cos(tick / 7) * 1.8;
    state.power = Math.round(45 + Math.sin(tick / 6) * 12);
    state.rate = 2.4 + Math.sin(tick / 9) * 0.4;
    state.heads = 120 + tick * 2;
    state.body = 640 + tick * 6;
    state.tails = 0;
    state.stage = 4;
    state.running = 1;
    state.safety = 1;
    state.estop = 0;
    state.overflow = tick >= 4;
    if (!state.mode) state.mode = 'distill';
    ux.track(uxSnapshot());
    renderLiveValues();
    pushChartPoint();
  }, 1000);
}

// ------------------------------------------------------------------
// Форматирование
// ------------------------------------------------------------------
function temp(value) {
  return Number.isFinite(value) ? value.toFixed(2) : '--.--';
}

function fractionFromStage(stage) {
  if (stage === 3) return { key: 'heads', label: 'Головы' };
  if (stage === 4) return { key: 'body', label: 'Тело' };
  if (stage === 5) return { key: 'tails', label: 'Хвосты' };
  if (stage === 7) return { key: 'done', label: 'Готово' };
  return { key: 'idle', label: '—' };
}

function volumeMl() {
  return Math.max(0, (state.heads || 0) + (state.body || 0) + (state.tails || 0));
}

// Снимок для UX-слоя: звук, уведомления и история прогонов.
function uxSnapshot() {
  return {
    running: !!state.running,
    overflow: !!state.overflow,
    estop: !!state.estop,
    safety: !!state.safety,
    mode: state.mode,
    volume: volumeMl()
  };
}

function modeTitle(id) {
  const normalized = id === 'gabriel' ? 'double' : id;
  return MODE_TILES.find((mode) => mode.id === normalized)?.title ||
    (id ? String(id) : '—');
}

function updateModeTiles() {
  const tiles = $$('#mode-picker [data-mode]');
  if (!tiles.length) return;
  tiles.forEach((tile) => {
    const activeMode = state.mode === 'gabriel' ? 'double' : String(state.mode);
    const active = tile.dataset.mode === activeMode;
    tile.classList.toggle('active', active);
    tile.setAttribute('aria-pressed', active ? 'true' : 'false');
  });
  const label = $('#mode-status');
  if (label) label.textContent = `Текущий режим: ${modeTitle(state.mode)}`;
}

// ------------------------------------------------------------------
// Роутер
// ------------------------------------------------------------------
const PAGES = {
  dashboard: { render: renderDashboard },
  fraction: { render: renderFraction },
  profiles: { render: renderProfiles },
  calibration: { render: renderCalibration },
  autotune: { render: renderAutotune },
  sensors: { render: renderSensors },
  selection: { render: renderSelection },
  'selection-params': { render: renderSelectionParams },
  log: { render: renderLog },
  actuators: { render: renderActuators },
  health: { render: renderHealth },
  hardware: { render: renderHardware },
  network: { render: renderNetwork },
  ota: { render: renderOta },
  api: { render: renderApi },
  lang: { render: renderLang },
  about: { render: renderAbout }
};

function currentRoute() {
  const params = new URLSearchParams(location.search);
  const page = params.get('page');
  const tab = params.get('tab');
  if (page && PAGES[page]) return { type: 'page', value: page };
  if (tab && MENU[tab]) return { type: 'group', value: tab };
  return { type: 'page', value: 'dashboard' };
}

function setHistory(params) {
  const url = new URL(location.href);
  url.search = '';
  url.hash = '';
  for (const [key, value] of Object.entries(params)) {
    if (value) url.searchParams.set(key, value);
  }
  history.pushState(params, '', url.toString());
}

function showPage(page, push = true) {
  if (!PAGES[page]) page = 'dashboard';
  currentPage = page;
  updateMinimizeState(page, state.running);
  const group = groupForPage(page);

  if (push) setHistory({ page });
  renderTabBar(group);
  const title = $('#page-title');
  if (title) title.textContent = pageTitle(page);

  chart = null;
  if (uplot) {
    uplot.destroy();
    uplot = null;
  }
  PAGES[page].render();
  renderLiveValues();
}

function showGroup(group, push = true) {
  if (!MENU[group]) group = 'work';
  currentPage = 'group:' + group;
  updateMinimizeState('group', state.running);

  if (push) setHistory({ tab: group });
  renderTabBar(group);
  const title = $('#page-title');
  if (title) title.textContent = MENU[group].label;

  const app = $('#app');
  if (app) app.innerHTML = renderSubMenu(group);
  renderLiveValues();
}

function router() {
  const route = currentRoute();
  if (route.type === 'group') showGroup(route.value, false);
  else showPage(route.value, false);
}

function currentGroup() {
  if (currentPage.startsWith('group:')) return currentPage.slice(6);
  return groupForPage(currentPage);
}

// ------------------------------------------------------------------
// Dashboard
// ------------------------------------------------------------------
const gearButton = (target, label) => `<button class="btn btn-icon gear-btn" type="button" data-settings="${target}" aria-label="${label}" title="${label}">⚙</button>`;

function renderDashboard() {
  const app = $('#app');
  if (!app) return;

  app.innerHTML = `
    <div id="safety-banner" class="banner banner-danger hidden" role="alert"></div>
    <div id="overflow-banner" class="banner banner-warn hidden" role="alert">
      <span class="grow">Переполнение приёмной ёмкости: клапаны отбора закрыты.
        Проверьте уровень и снимите защёлку вручную.</span>
      <button class="btn btn-danger banner-action" type="button"
              data-action="overflow-reset">Снять защёлку</button>
    </div>
    <div id="setup-banner" class="banner banner-info hidden" role="status"></div>
    ${uxV3.hintMarkup()}
    ${modeOverviewMarkup()}

    <section class="section" id="legacy-temp-kpis">
      <div class="kpi-grid temp-grid">
        <div class="kpi temp-card">
          <div class="kpi-label">Пар</div>
          <div class="kpi-value"><span id="temp-steam">--.-</span><span class="kpi-unit">°</span></div>
          <div class="kpi-sub">Температура верхней зоны</div>
        </div>
        <div class="kpi temp-card">
          <div class="kpi-label">Куб</div>
          <div class="kpi-value"><span id="temp-cube">--.-</span><span class="kpi-unit">°</span></div>
          <div class="kpi-sub">Температура куба</div>
        </div>
      </div>
      <div class="status-line">
        <span id="fraction-badge" class="badge badge-idle">—</span>
        <span id="stage-label" class="badge badge-idle">Ожидание</span>
      </div>
    </section>

    <section class="section" id="legacy-rate-kpis">
      <div class="kpi-grid">
        <div class="kpi">
          <div class="kpi-label">Отбор</div>
          <div class="kpi-value"><span id="rate-value">--</span><span class="kpi-unit">мл/мин</span></div>
        </div>
        <div class="kpi">
          <div class="kpi-label">Собрано</div>
          <div class="kpi-value"><span id="volume-value">0</span><span class="kpi-unit">мл</span></div>
        </div>
      </div>
    </section>

    <section class="section" id="sensor-section" hidden>
      <div class="section-head">
        <div class="section-title">Датчики</div>
        ${gearButton('sensors', 'Настройки датчиков')}
      </div>
      <div id="sensor-tiles" class="kpi-grid"></div>
    </section>

    <section class="section">
      <div class="card power-card">
        <div class="power-head">
          <span class="power-title">Мощность нагрева</span>
          <span class="power-head-end">
            <span id="power-mode" class="mode-badge">Авто</span>
            ${gearButton('actuators', 'Настройки исполнителей')}
          </span>
        </div>
        <div class="power-main">
          <span id="power-value" class="power-value">0</span><span class="power-unit">%</span>
        </div>
        <div class="slider-row mt-8">
          <button id="power-minus" class="step-btn" type="button" aria-label="Уменьшить мощность">−</button>
          <input id="power-slider" type="range" min="0" max="100" step="1" value="0"
                 aria-label="Мощность нагрева, проценты">
          <button id="power-plus" class="step-btn" type="button" aria-label="Увеличить мощность">+</button>
        </div>
        <div class="slider-scale"><span>0</span><span>100 %</span></div>
        <button class="btn btn-primary btn-block mt-8" type="button" id="power-auto">АВТО</button>
        <button class="btn btn-secondary btn-compact mt-8" type="button" id="boost-btn">РАЗГОН</button>
        <p id="boost-hint" class="hint mt-8">Мощность разгона и пороги — в настройках параметров.</p>
        <p id="power-hint" class="hint mt-8 hidden"></p>
      </div>
    </section>

    <section class="section" id="fraction-control-card">
      <div class="card">
        <div class="card-row">
          <span class="card-row-title">ОТБОР · Периодический отбор</span>
          <span id="sel-stage" class="badge badge-idle">—</span>
        </div>
        <div class="card-row">
          <span class="card-row-title">Клапан</span>
          <div class="valve-inline">
            <span id="valve-dot" class="indicator red"></span>
            <span id="valve-text" class="card-row-value">—</span>
          </div>
        </div>
        <div class="card-row clickable" data-param="t_fix">
          <span class="card-row-title">T фиксации</span>
          <span id="p-tfix" class="card-row-value">—</span>
        </div>
        <div class="card-row clickable" data-param="open_time">
          <span class="card-row-title">Время открыт</span>
          <span id="p-open" class="card-row-value">—</span>
        </div>
        <div class="card-row">
          <span class="card-row-title" id="p-countdown-label">До закрытия</span>
          <span id="p-countdown" class="card-row-value">—</span>
        </div>
        <div class="card-row clickable" data-param="close_time">
          <span class="card-row-title">Время закрыт</span>
          <span id="p-close" class="card-row-value">—</span>
        </div>
        <div class="card-row clickable" data-param="hysteresis">
          <span class="card-row-title">Гистерезис</span>
          <span id="p-hyst" class="card-row-value">—</span>
        </div>
        <div class="card-row clickable" data-param="decrement">
          <span class="card-row-title">Декремент</span>
          <span id="p-decr" class="card-row-value">—</span>
        </div>
        <div class="card-row clickable" data-param="reflux">
          <span class="card-row-title">Флегмовое число</span>
          <span id="p-reflux" class="card-row-value">—</span>
        </div>
        <div class="card-row clickable" data-param="setpoint">
          <span class="card-row-title">Уставка</span>
          <span id="p-setpoint" class="card-row-value">—</span>
        </div>
        <div class="card-row clickable" data-param="min_open">
          <span class="card-row-title">Мин. открыт</span>
          <span id="p-min-open" class="card-row-value">—</span>
        </div>
        <div class="card-row clickable" data-param="heads_timer">
          <span class="card-row-title">Таймер голов</span>
          <span id="p-heads-timer" class="card-row-value">—</span>
        </div>
        <div class="card-row clickable" data-param="tails_end">
          <span class="card-row-title">Конец хвостов</span>
          <span id="p-tails-end" class="card-row-value">—</span>
        </div>
        <div class="card-row">
          <span class="card-row-title">Остаток спирта</span>
          <span class="ethanol-line">
            <span id="p-ethanol" class="card-row-value">—</span>
            <span id="p-ethanol-warn" class="badge badge-warn hidden" role="status">оценка недостоверна</span>
          </span>
        </div>
      </div>
    </section>

    <section class="section">
      <div class="card chart-card" id="chart-card" role="button" tabindex="0"
           aria-label="Открыть журнал температур" aria-haspopup="dialog"
           aria-expanded="false" title="Журнал температур">
        <div class="chart-head">
          <span class="card-row-title">Динамика</span>
          <span class="chart-legend">
            <span><span class="legend-dot legend-cube"></span>куб</span>
            <span><span class="legend-dot legend-steam"></span>пар</span>
            <span><span class="legend-dot legend-setpoint"></span>уставка</span>
          </span>
        </div>
        <div class="chart-wrap"><canvas id="chart"></canvas></div>
        <div class="chart-hint">Нажмите, чтобы открыть журнал и аномалии</div>
      </div>
    </section>

    <section class="section" id="mode-picker">
      <div class="section-head">
        <div class="section-title">Режим работы</div>
        ${gearButton('mode', 'Настройки режима')}
      </div>
      <p class="hint mb-8" id="mode-status">Текущий режим: —</p>
      <div class="mode-grid">
        ${MODE_TILES.map((m) => `<button class="mode-tile" type="button" data-mode="${m.id}" aria-pressed="false"><span class="mode-icon" aria-hidden="true"><svg viewBox="0 0 96 96" fill="none" stroke="currentColor" stroke-width="3" stroke-linecap="round" stroke-linejoin="round">${m.svg}</svg></span><span>${m.title}</span></button>`).join('')}
      </div>
      <p class="hint mt-8">Нажмите плитку, чтобы запустить выбранный режим. Активный режим подсвечен.</p>
    </section>

    <section class="section">
      <div id="safety-line" class="safety-line">
        <span id="safety-text">Проверка защиты…</span>
        <span class="safety-note" id="safety-note"></span>
      </div>
    </section>

    ${uxV3.dashboardMarkup()}

    <section class="section">
      <div class="btn-row">
        <button class="btn btn-primary" type="button" id="start-btn">Старт</button>
        <button class="btn btn-secondary" type="button" data-action="pause">Пауза</button>
        <button class="btn btn-danger" type="button" data-action="stop">Стоп</button>
      </div>
      <div class="btn-row mt-8">
        <button class="btn btn-secondary btn-block" type="button" id="finish-btn">Конец работы</button>
      </div>
      <div class="btn-row mt-8" id="minimize-row" hidden>
        <button class="btn btn-secondary btn-block" type="button" id="minimize-btn">
          Свернуть (процесс продолжит работу)
        </button>
      </div>
      <div class="btn-row mt-8">
        <button class="btn btn-secondary btn-block" type="button" data-action="safety">
          Сброс аварии
        </button>
      </div>
    </section>
  `;

  $('#start-btn')?.addEventListener('click', () => {
    haptic('light');
    const picker = $('#mode-picker');
    if (!picker) return;
    picker.classList.remove('hidden');
    picker.scrollIntoView({ behavior: 'smooth', block: 'center' });
    $('#mode-picker .mode-tile')?.focus({ preventScroll: true });
  });
  document.querySelectorAll('#mode-picker [data-mode]').forEach((btn) => {
    btn.addEventListener('click', () => {
      runAction('start', { mode: btn.dataset.mode });
    });
  });
  updateModeTiles();
  updateSetupHints();

  $('#minimize-btn')?.addEventListener('click', () => {
    haptic('light');
    updateMinimizeState('group', true);
    showGroup('prepare');
  });

  const slider = $('#power-slider');
  if (slider) {
    slider.addEventListener('pointerdown', () => { powerDragging = true; });
    slider.addEventListener('pointerup', () => { powerDragging = false; });
    slider.addEventListener('input', () => {
      const label = $('#power-slider-value');
      if (label) label.textContent = slider.value + '%';
    });
    slider.addEventListener('change', async () => {
      powerDragging = false;
      if (commandsBlocked()) {
        slider.value = String(Math.round(state.power || 0));
        return;
      }
      try {
        const response = await postJson('/api/power', {
          power: Number(slider.value)
        });
        const data = await response.json().catch(() => ({}));
        if (!response.ok) throw new Error(data.error || String(response.status));

        state.power = Number(data.power || 0);
        state.powerManual = Boolean(data.power_manual);
        state.regulatorReady = Boolean(data.regulator_ready);
        toast('Ручная мощность: ' + Math.round(state.power) + '%');
        renderLiveValues();
      } catch (_) {
        haptic('error');
        toast('Не удалось изменить мощность');
      }
    });
  }

  for (const [id, delta] of [['#power-minus', -1], ['#power-plus', 1]]) {
    $(id)?.addEventListener('click', () => {
      const input = $('#power-slider');
      if (!input || input.disabled) return;
      input.value = String(Math.min(100, Math.max(0, Number(input.value) + delta)));
      input.dispatchEvent(new Event('change'));
    });
  }

  $('#boost-btn')?.addEventListener('click', async () => {
    if (commandsBlocked()) return;
    const action = state.boostActive ? 'stop' : 'start';
    try {
      const response = await postJson('/api/boost', { action });
      const data = await response.json().catch(() => ({}));
      if (!response.ok) throw new Error(data.error || String(response.status));
      state.boostActive = Boolean(data.boost);
      toast(state.boostActive ? 'Разгон включён' : 'Разгон выключен');
      pollState();
    } catch (_) {
      haptic('error');
      toast(action === 'start'
        ? 'Разгон недоступен: нужен запущенный процесс и исправные защиты'
        : 'Не удалось выключить разгон');
    }
  });

  // Конец работы: подтверждение, затем стоп, сохранение логов и
  // выдержка охлаждения с насосом флегмы по поплавку.
  $('#finish-btn')?.addEventListener('click', async () => {
    if (commandsBlocked()) return;
    const ok = await ux.confirmAction(
      'Конец работы',
      'Сохранить журнал в файл на контроллере и выключить всё, кроме ' +
        'охлаждения и насоса флегмы. Охлаждение останется включённым на 3 минуты.',
      { okText: 'Завершить', danger: true });
    if (!ok) return;   // «Отмена» просто закрывает окно
    try {
      const response = await postJson('/api/work/finish', { confirm: true });
      const data = await response.json().catch(() => ({}));
      if (!response.ok) throw new Error(data.error || String(response.status));
      state.finishActive = true;
      state.finishLeft = Number(data.cool_s || 180);
      if (data.log_saved) {
        toast(`Журнал сохранён: ${Number(data.log_lines || 0)} записей в ${data.log_path}`);
      } else {
        toast('Журнал не сохранён: внутренняя flash недоступна');
      }
      pollState();
    } catch (_) {
      haptic('error');
      toast('Не удалось завершить работу: проверьте защиты');
    }
  });

  $('#power-auto')?.addEventListener('click', async () => {
    if (commandsBlocked()) return;
    try {
      const response = await postJson('/api/power', { mode: 'auto' });
      const data = await response.json().catch(() => ({}));
      if (!response.ok) throw new Error(data.error || String(response.status));
      state.powerManual = false;
      toast('Мощность управляется рабочим режимом');
      pollState();
    } catch (_) {
      toast('Не удалось включить автоматический режим');
    }
  });

  initChart();
  renderLiveValues();
  buildSensorTiles();
  if (!hardwareProfile) loadHardwareProfile();

  const modeSelect = $('#mode-select');
  if (modeSelect) modeSelect.value = state.mode || 'distill';

  const chartCard = $('#chart-card');
  if (chartCard) {
    chartCard.addEventListener('click', () => openTempLog());
    chartCard.addEventListener('keydown', (event) => {
      if (event.key === 'Enter' || event.key === ' ') {
        event.preventDefault();
        openTempLog();
      }
    });
  }

  uxV3.bindDashboard();
}

function renderLiveValues() {
  if (currentPage !== 'dashboard') {
    updateStatusOnly();
    return;
  }

  const steam = $('#temp-steam');
  if (!steam) return;

  updateModeOverview();
  steam.textContent = temp(state.ts);
  const cube = $('#temp-cube');
  if (cube) cube.textContent = temp(state.tc);

  const power = $('#power-value');
  if (power) power.textContent = String(Math.round(state.power || 0));

  const powerMode = $('#power-mode');
  if (powerMode) {
    powerMode.textContent = state.powerManual ? 'Ручной режим' : 'Авто';
    powerMode.classList.toggle('manual', !!state.powerManual);
  }

  const powerHint = $('#power-hint');
  if (powerHint) {
    const bad = state.regulator !== 0 && !state.regulatorReady;
    powerHint.classList.toggle('hidden', !bad);
    if (bad) {
      powerHint.textContent = state.regulatorGpio >= 0
        ? `Регулятор не готов (GPIO ${state.regulatorGpio}): ${state.regulatorError || 'проверьте параметры PWM'}. Выход 0.`
        : 'Регулятор не готов: PWM GPIO не задан. Выход 0.';
    }
  }

  const autoBtn = $('#power-auto');
  if (autoBtn) autoBtn.disabled = !state.powerManual;

  const powerSlider = $('#power-slider');
  const canManual = !!state.running || !!state.service;
  if (powerSlider) {
    powerSlider.disabled = !canManual;
    if (!canManual) {
      powerSlider.value = String(Math.round(state.power || 0));
    }
  }
  for (const step of document.querySelectorAll('#power-minus, #power-plus')) {
    step.disabled = !canManual;
  }
  if (powerHint && !state.regulatorReady && state.regulator !== 0) {
    // сообщение о неготовом регуляторе уже выше
  } else if (powerHint && !canManual) {
    powerHint.classList.remove('hidden');
    powerHint.textContent = 'Ручная мощность доступна при запущенном процессе или в сервисном режиме.';
  }

  const rate = $('#rate-value');
  if (rate) rate.textContent = state.rate > 0 ? state.rate.toFixed(1) : '--';

  const volume = $('#volume-value');
  if (volume) volume.textContent = String(Math.round(volumeMl()));

  updateSensorTiles();

  const stageLabel = $('#stage-label');
  if (stageLabel) stageLabel.textContent = STAGE_NAMES[state.stage] || '—';

  const fraction = fractionFromStage(state.stage);
  const badge = $('#fraction-badge');
  if (badge) {
    badge.textContent = fraction.label;
    badge.className = 'badge badge-' + fraction.key;
  }

  renderAbvValidity();
  renderBoost();

  const slider = $('#power-slider');
  const sliderLabel = $('#power-slider-value');
  if (slider && !powerDragging) {
    slider.value = String(Math.round(state.power || 0));
    if (sliderLabel) sliderLabel.textContent = slider.value + '%';
  }

  const banner = $('#safety-banner');
  if (banner) {
    if (state.estop) {
      banner.textContent = 'E-STOP активен. Нагрев снят, проверьте причину.';
      banner.classList.remove('hidden');
    } else if (!state.safety) {
      banner.textContent = 'Сработала защита. Проверьте журнал и устраните причину.';
      banner.classList.remove('hidden');
    } else {
      banner.classList.add('hidden');
    }
  }

  const overflowBanner = $('#overflow-banner');
  if (overflowBanner) {
    overflowBanner.classList.toggle('hidden', !state.overflow);
  }

  const safetyLine = $('#safety-line');
  if (safetyLine) {
    const bad = !!state.estop || !state.safety || !!state.overflow;
    safetyLine.classList.toggle('bad', bad);
    $('#safety-text').textContent = state.estop
      ? 'E-STOP активен'
      : (!state.safety ? 'Защита сработала'
        : (state.overflow ? 'Переполнение: клапаны закрыты' : 'Защита в норме'));
    $('#safety-note').textContent = state.estop
      ? 'Нагрев снят, проверьте причину'
      : (!state.safety ? 'Проверьте журнал'
        : (state.overflow ? 'Снимите защёлку после проверки уровня'
          : (state.powerManual ? 'Ручная мощность активна' : 'Аварийная кнопка отпущена')));
  }

  updateStatusOnly();
  renderSelectionValues();

  const startBtn = document.querySelector('#start-btn');
  if (startBtn) startBtn.disabled = !!state.running;
  const pauseBtn = document.querySelector('[data-action="pause"]');
  if (pauseBtn) pauseBtn.disabled = !state.running;

  const minimizeRow = $('#minimize-row');
  if (minimizeRow) minimizeRow.hidden = !state.running;

  const finishBtn = $('#finish-btn');
  if (finishBtn) {
    finishBtn.disabled = !!state.finishActive;
    finishBtn.textContent = state.finishActive
      ? `Охлаждение после конца работы: ${Math.max(0, Math.round(state.finishLeft))} с`
      : 'Конец работы';
  }
}

function updateStatusOnly() {
  setStatus(state.online);
}

// Кнопка разгона: 2-й ТЭН и мощность разгона до порога по кубу/колонне.
function renderBoost() {
  const btn = $('#boost-btn');
  const hint = $('#boost-hint');
  if (btn) {
    btn.textContent = state.boostActive ? 'ОСТАНОВИТЬ РАЗГОН' : 'РАЗГОН';
    btn.classList.toggle('btn-danger', state.boostActive);
    btn.classList.toggle('btn-secondary', !state.boostActive);
    btn.disabled = !state.running && !state.boostActive;
  }
  if (hint) {
    const cube = state.boostStopCube > 0 ? `${state.boostStopCube.toFixed(1)} °C` : 'выкл.';
    const col = state.boostStopCol > 0 ? `${state.boostStopCol.toFixed(1)} °C` : 'выкл.';
    hint.textContent = `Разгон ${Math.round(state.boostPower)} % · стоп по кубу ${cube}, по колонне ${col}.`;
  }
}

// Пометка у остатка спирта: датчик куба пропал, расчёт заморожен.
// В ректификации процесс при этом идёт по колонне.
function renderAbvValidity() {
  const warn = $('#p-ethanol-warn');
  if (!warn) return;
  warn.classList.toggle('hidden', !(state.running && !state.abvValid));
}

function renderSelectionValues() {
  const enabled = selectionState.enabled;
  const stage = $('#sel-stage');
  if (stage) {
    const names = ['ГОЛОВЫ', 'ТЕЛО', 'ХВОСТЫ', 'ГОТОВО'];
    const classes = ['badge-heads', 'badge-body', 'badge-tails', 'badge-done'];
    stage.textContent = enabled ? (names[selectionState.stage] || '—') : 'выключен';
    stage.className = 'badge ' + (enabled ? (classes[selectionState.stage] || 'badge-idle') : 'badge-idle');
  }

  const dot = $('#valve-dot');
  const valve = $('#valve-text');
  if (dot && valve) {
    if (!enabled) {
      dot.className = 'indicator red';
      valve.textContent = '—';
    } else if (selectionState.valveOpen) {
      dot.className = 'indicator green pulse';
      valve.textContent = 'ОТКРЫТ';
    } else {
      dot.className = 'indicator red';
      valve.textContent = 'ЗАКРЫТ';
    }
  }

  const tfix = $('#p-tfix');
  if (tfix) tfix.textContent = enabled && selectionState.tFix > 0 ? selectionState.tFix.toFixed(2) + '°' : '—';

  const open = $('#p-open');
  if (open) open.textContent = enabled ? selectionState.openTime.toFixed(2) + ' с' : '—';

  const close = $('#p-close');
  if (close) close.textContent = enabled ? selectionState.closeTime.toFixed(2) + ' с' : '—';

  const countdown = $('#p-countdown');
  if (countdown) {
    countdown.textContent = enabled && selectionState.countdown > 0
      ? selectionState.countdown.toFixed(1) + ' с'
      : '—';
  }
  const countdownLabel = $('#p-countdown-label');
  if (countdownLabel) {
    countdownLabel.textContent = selectionState.valveOpen ? 'До закрытия' : 'До открытия';
  }

  const ethanol = $('#p-ethanol');
  if (ethanol) {
    ethanol.textContent = selectionState.ethanolMl > 0
      ? `${Math.round(selectionState.ethanolMl)} мл · ${Math.round(selectionState.ethanolPercent)}%`
      : '—';
  }
  renderAbvValidity();

  renderParamValues();
}

const PARAM_FALLBACK = {
  t_fix: { label: 'T фиксации', unit: '°C', min: 0, max: 150, decimals: 2, step: 0.01, value: 0, editable: true, editable_running: true },
  open_time: { label: 'Время открыт', unit: 'с', min: 0, max: 3600, decimals: 2, step: 0.01, value: 0, editable: true, editable_running: true },
  close_time: { label: 'Время закрыт', unit: 'с', min: 0, max: 3600, decimals: 2, step: 0.01, value: 0, editable: true, editable_running: true },
  hysteresis: { label: 'Гистерезис', unit: '°C', min: 0, max: 20, decimals: 2, step: 0.01, value: 0, editable: true, editable_running: true },
  decrement: { label: 'Декремент', unit: '%', min: 0, max: 100, decimals: 0, step: 1, value: 0, editable: true, editable_running: true },
  reflux: { label: 'Флегмовое число', unit: ':1', min: 0, max: 10, decimals: 1, step: 0.1, value: 0, editable: true, editable_running: true },
  setpoint: { label: 'Уставка', unit: '°C', min: 30, max: 100, decimals: 1, step: 0.1, value: 0, editable: false, editable_running: false }
};

// Шаг +/- равен последнему разряду значения. decimals приходит из реестра
// параметров; для старых прошибок без decimals сохраняем legacy step.
function paramDecimals(def) {
  if (!def) return 2;
  if (Number.isInteger(def.decimals)) return Math.min(6, Math.max(0, def.decimals));
  const frac = String(def.step ?? 0.1).split('.')[1];
  return frac ? frac.length : 0;
}

function paramStep(def) {
  if (def && !Number.isInteger(def.decimals)) {
    const legacy = Number(def.step);
    if (Number.isFinite(legacy) && legacy > 0) return legacy;
  }
  const d = paramDecimals(def);
  return Number((10 ** -d).toFixed(d));
}

async function loadParamDefs() {
  try {
    const response = await fetch('/api/param');
    if (!response.ok) return;
    const data = await response.json();
    (data.params || []).forEach((p) => { paramDefs[p.id] = p; });
    if (currentPage === 'dashboard') renderParamValues();
  } catch (_) {}
}

function paramDef(name) {
  return paramDefs[name] || PARAM_FALLBACK[name] || null;
}

function renderParamValues() {
  const rows = {
    t_fix: ['#p-tfix', (v) => v.toFixed(2) + '°'],
    open_time: ['#p-open', (v) => v.toFixed(2) + ' с'],
    close_time: ['#p-close', (v) => v.toFixed(2) + ' с'],
    hysteresis: ['#p-hyst', (v) => v.toFixed(2) + '°'],
    decrement: ['#p-decr', (v) => Math.round(v) + '%'],
    reflux: ['#p-reflux', (v) => v.toFixed(1) + ':1'],
    setpoint: ['#p-setpoint', (v) => v.toFixed(1) + '°'],
    min_open: ['#p-min-open', (v) => v.toFixed(2) + ' с'],
    heads_timer: ['#p-heads-timer', (v) => Math.round(v / 60) + ' мин'],
    tails_end: ['#p-tails-end', (v) => v.toFixed(1) + '°']
  };

  for (const [name, [selector, format]] of Object.entries(rows)) {
    if (!paramDefs[name]) continue;
    const def = paramDef(name);
    const el = $(selector);
    if (def && el) el.textContent = format(Number(def.value || 0));
    const row = document.querySelector(`[data-param="${name}"]`);
    if (def && row) {
      row.classList.toggle('locked', !def.editable);
      row.classList.toggle('clickable', !!def.editable);
      row.setAttribute('role', 'button');
      row.setAttribute('aria-disabled', def.editable ? 'false' : 'true');
      row.tabIndex = def.editable ? 0 : -1;
    }
  }

  const powerDef = paramDefs.power;
  const powerSlider = $('#power-slider');
  if (powerDef && powerSlider) {
    powerSlider.disabled = !powerDef.editable;
    powerSlider.title = powerDef.editable
      ? 'Мощность нагрева'
      : 'В PID-режиме мощность управляется регулятором';
  }
}

let paramEditorName = null;
let paramEditorLastFocus = null;

function ensureParamModal() {
  let modal = document.getElementById('param-modal');
  if (modal) return modal;

  document.body.insertAdjacentHTML('beforeend', `
    <div id="param-modal" class="temp-modal param-editor" role="dialog"
         aria-modal="true" aria-hidden="true" aria-labelledby="param-title">
      <div class="temp-sheet">
        <div class="temp-head">
          <div>
            <div id="param-title" class="temp-title">Параметр</div>
            <div id="param-sub" class="temp-sub"></div>
          </div>
          <button id="param-close" class="temp-close" type="button"
                  aria-label="Закрыть">✕</button>
        </div>
        <div class="param-value-row">
          <button id="param-minus" class="btn btn-secondary" type="button"
                  aria-label="Уменьшить">−</button>
          <input id="param-input" class="input param-input" type="number"
                 inputmode="decimal">
          <button id="param-plus" class="btn btn-secondary" type="button"
                  aria-label="Увеличить">+</button>
        </div>
        <div id="param-hint" class="hint"></div>
        <div class="temp-actions">
          <button id="param-save" class="btn btn-primary" type="button">Сохранить</button>
          <button id="param-cancel" class="btn btn-secondary" type="button">Отмена</button>
        </div>
      </div>
    </div>
  `);

  modal = document.getElementById('param-modal');
  const close = () => {
    modal.classList.remove('open');
    modal.setAttribute('aria-hidden', 'true');
    document.body.classList.remove('modal-open');
    if (paramEditorLastFocus && paramEditorLastFocus.focus) {
      paramEditorLastFocus.focus();
    }
    paramEditorLastFocus = null;
  };

  document.getElementById('param-close')?.addEventListener('click', close);
  document.getElementById('param-cancel')?.addEventListener('click', close);
  modal.addEventListener('click', (event) => {
    if (event.target === modal) close();
  });
  document.addEventListener('keydown', (event) => {
    if (event.key === 'Escape' && modal.classList.contains('open')) close();
  });

  const adjust = (delta) => {
    const input = document.getElementById('param-input');
    const def = paramDef(paramEditorName);
    if (!input || !def) return;
    const decimals = paramDecimals(def);
    const step = paramStep(def);
    let value = Number(input.value || 0) + delta * step;
    value = Math.min(Number(def.max), Math.max(Number(def.min), value));
    input.value = value.toFixed(decimals);
  };
  document.getElementById('param-minus')?.addEventListener(
    'click', () => adjust(-1));
  document.getElementById('param-plus')?.addEventListener(
    'click', () => adjust(1));
  document.getElementById('param-save')?.addEventListener('click', saveParamEditor);

  return modal;
}

async function saveParamEditor() {
  const def = paramDef(paramEditorName);
  const input = document.getElementById('param-input');
  if (!def || !input) return;
  let value = Number(input.value);
  if (!Number.isFinite(value)) {
    haptic('error');
    toast('Введите число');
    return;
  }
  value = Math.min(Number(def.max), Math.max(Number(def.min), value));
  input.value = value.toFixed(paramDecimals(def));

  try {
    const response = await api('/api/param', {
      method: 'POST',
      body: JSON.stringify({ name: paramEditorName, value })
    });
    if (response.status === 403) {
      haptic('error');
      toast('Заблокировано во время работы');
      await loadParamDefs();
      return;
    }
    if (!response.ok) throw new Error(String(response.status));
    haptic('light');
    toast('Параметр сохранён');
    document.getElementById('param-modal')?.classList.remove('open');
    document.getElementById('param-modal')?.setAttribute('aria-hidden', 'true');
    document.body.classList.remove('modal-open');
    if (paramEditorLastFocus && paramEditorLastFocus.focus) {
      paramEditorLastFocus.focus();
    }
    paramEditorLastFocus = null;
    await loadParamDefs();
    pollSelection();
  } catch (_) {
    haptic('error');
    toast('Не удалось сохранить параметр');
  }
}

function openParamEditor(name) {
  const def = paramDef(name);
  if (!def) return;
  if (!def.editable) {
    haptic('error');
    toast('Нельзя изменить во время работы');
    return;
  }

  paramEditorName = name;
  const modal = ensureParamModal();
  const input = document.getElementById('param-input');
  document.getElementById('param-title').textContent = def.label;
  document.getElementById('param-sub').textContent =
    `${def.unit || ''} · диапазон ${def.min}…${def.max} · шаг ${paramStep(def)}`;
  document.getElementById('param-hint').textContent = def.editable_running
    ? 'Значение можно изменить во время процесса.'
    : 'Изменяется только при остановленном процессе.';
  input.min = String(def.min);
  input.max = String(def.max);
  input.step = String(paramStep(def));
  input.value = Number(def.value || 0).toFixed(paramDecimals(def));
  input.setAttribute('aria-label', def.label);

  paramEditorLastFocus = document.activeElement;
  modal.classList.add('open');
  modal.setAttribute('aria-hidden', 'false');
  document.body.classList.add('modal-open');
  input.focus();
  input.select();
}

window.editParam = openParamEditor;

document.addEventListener('click', (event) => {
  const row = event.target.closest('[data-param]');
  if (!row) return;
  openParamEditor(row.dataset.param);
});

document.addEventListener('keydown', (event) => {
  if (event.key !== 'Enter' && event.key !== ' ') return;
  const row = event.target.closest && event.target.closest('[data-param]');
  if (!row) return;
  event.preventDefault();
  openParamEditor(row.dataset.param);
});

async function pollSelection() {
  if (document.hidden || !['dashboard', 'fraction', 'selection'].includes(currentPage)) return;
  try {
    const response = await fetch('/api/selection/state', { cache: 'no-store' });
    if (!response.ok) return;
    const data = await response.json();
    selectionState.stage = Number(data.stage ?? 3);
    selectionState.tFix = Number(data.t_fix || 0);
    selectionState.openTime = Number(data.open_time || 0);
    selectionState.closeTime = Number(data.close_time || 0);
    selectionState.countdown = Number(data.countdown || 0);
    selectionState.ethanolMl = Number(data.ethanol_ml || 0);
    selectionState.ethanolPercent = Number(data.ethanol_percent || 0);
    selectionState.valveOpen = !!data.valve_open;
    selectionState.enabled = !!data.enabled;
    selectionState.active = !!data.active;
    if (paramDefs.t_fix) paramDefs.t_fix.value = selectionState.tFix;
    if (paramDefs.open_time) paramDefs.open_time.value = selectionState.openTime;
    if (paramDefs.close_time) paramDefs.close_time.value = selectionState.closeTime;
    updateSession({
      running: !!state.running,
      visible: currentPage === 'dashboard',
      stage: ['ГОЛОВЫ', 'ТЕЛО', 'ХВОСТЫ', 'ГОТОВО'][selectionState.stage] || '—',
      tSteam: Number(state.ts),
      countdown: selectionState.countdown
    });
    if (currentPage === 'dashboard') renderSelectionValues();
  } catch (_) {}
}

// ------------------------------------------------------------------
// График
// ------------------------------------------------------------------
let uplot = null;

// Уставка берётся из описания параметра setpoint; без неё линию не рисуем.
function setpointValue() {
  const def = paramDefs.setpoint;
  const v = def ? Number(def.value) : NaN;
  return Number.isFinite(v) ? v : null;
}

// Колонки для uPlot: время, куб, пар, уставка (пунктир).
function chartColumns() {
  const sp = setpointValue();
  return [
    chartData.map((point) => point.t),
    chartData.map((point) => Number.isFinite(point.tc) ? point.tc : null),
    chartData.map((point) => Number.isFinite(point.ts) ? point.ts : null),
    chartData.map(() => sp)
  ];
}

function initChart() {
  const canvas = $('#chart');
  if (!canvas) {
    chart = null;
    return;
  }

  const host = canvas.parentElement;
  if (uplot) {
    uplot.destroy();
    uplot = null;
  }

  if (window.uPlot && host) {
    canvas.hidden = true;
    const width = Math.max(280, Math.floor(host.clientWidth || 320));
    const data = chartColumns();

    uplot = new uPlot({
      width,
      height: 104,
      padding: [6, 8, 0, 0],
      legend: { show: false },
      cursor: { drag: { x: true, y: false }, points: { show: false } },
      hooks: { draw: [drawChartAnomalies] },
      scales: { x: { time: true }, y: { auto: true } },
      axes: [
        {
          stroke: cssVar('--text-secondary'),
          grid: { stroke: cssVar('--separator') },
          ticks: { show: false },
          font: '11px system-ui, sans-serif'
        },
        {
          stroke: cssVar('--text-secondary'),
          grid: { stroke: cssVar('--separator') },
          size: 40,
          font: '11px system-ui, sans-serif'
        }
      ],
      series: [
        {},
        { label: 'куб', stroke: cssVar('--accent') || '#007aff', width: 2 },
        { label: 'пар', stroke: cssVar('--text-primary') || '#f2f5f7', width: 2 },
        { label: 'уставка', stroke: cssVar('--yellow') || '#f5a524', width: 1.5, dash: [6, 4], points: { show: false } }
      ]
    }, data, host);

    chart = { uplot };
    return;
  }

  canvas.hidden = false;
  const rect = host.getBoundingClientRect();
  const dpr = Math.max(1, window.devicePixelRatio || 1);
  canvas.width = Math.max(1, Math.floor(rect.width * dpr));
  canvas.height = Math.max(1, Math.floor(rect.height * dpr));

  const ctx = canvas.getContext('2d');
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);

  chart = { canvas, ctx, width: rect.width, height: rect.height };
  drawChart();
}

function loadTempHistory() {
  try {
    const raw = JSON.parse(localStorage.getItem(TEMP_HISTORY_KEY) || '[]');
    if (!Array.isArray(raw)) return;
    const cutoff = Date.now() / 1000 - TEMP_HISTORY_TTL;
    chartData = raw
      .filter((point) => point && Number.isFinite(point.t) && point.t > cutoff)
      .map((point) => ({
        t: Number(point.t),
        tc: point.tc === null ? NaN : Number(point.tc),
        ts: point.ts === null ? NaN : Number(point.ts)
      }))
      .slice(-TEMP_HISTORY_MAX);
  } catch (_) {
    chartData = [];
  }
}

function saveTempHistory() {
  try {
    localStorage.setItem(
      TEMP_HISTORY_KEY,
      JSON.stringify(chartData.slice(-TEMP_HISTORY_MAX))
    );
  } catch (_) { /* приватный режим или переполнение — не критично */ }
}

function clearTempHistory() {
  chartData = [];
  chartAnomalies = [];
  saveTempHistory();
  if (uplot) {
    uplot.setData([[], [], [], []]);
    uplot.redraw();
  } else {
    drawChart();
  }
}

function pushChartPoint() {
  if (!Number.isFinite(state.tc) && !Number.isFinite(state.ts)) return;
  const now = Date.now() / 1000;
  const last = chartData[chartData.length - 1];
  if (last && now - last.t < 0.9) {
    last.tc = state.tc;
    last.ts = state.ts;
  } else {
    chartData.push({ t: now, tc: state.tc, ts: state.ts });
    if (chartData.length > TEMP_HISTORY_MAX) chartData.shift();
  }

  tempSaveTick++;
  if (tempSaveTick % 30 === 0) {
    saveTempHistory();
    chartAnomalies = computeTempAnomalies(chartData);
  }

  if (uplot) {
    uplot.setData(chartColumns());
  } else {
    drawChart();
  }
}

function nearestSample(points, seconds) {
  let lo = 0;
  let hi = points.length - 1;
  while (lo < hi) {
    const mid = (lo + hi) >> 1;
    if (points[mid].t < seconds) lo = mid + 1;
    else hi = mid;
  }
  let best = lo;
  if (lo > 0 && Math.abs(points[lo - 1].t - seconds) <
                 Math.abs(points[lo].t - seconds)) {
    best = lo - 1;
  }
  return best;
}

function computeTempAnomalies(points) {
  const flags = new Array(points.length).fill(null);
  let flat = 0;
  if (!points.length) return flags;

  for (let i = 0; i < points.length; i++) {
    const point = points[i];
    let reason = '';
    let level = 0;

    const tcOk = Number.isFinite(point.tc);
    const tsOk = Number.isFinite(point.ts);
    const bad = (!tcOk && !tsOk) ||
                (tcOk && (point.tc <= -50 || point.tc >= 150)) ||
                (tsOk && (point.ts <= -50 || point.ts >= 150));
    if (bad) {
      reason = 'некорректное показание';
      level = 2;
    }

    if (i > 0 && !bad) {
      const prev = points[i - 1];
      const dt = point.t - prev.t;
      if (dt > 0 && dt <= 15 && tcOk && tsOk &&
          Number.isFinite(prev.tc) && Number.isFinite(prev.ts)) {
        const dc = point.tc - prev.tc;
        const ds = point.ts - prev.ts;
        if (Math.abs(dc) > 2.0) {
          reason = `скачок куба ${dc > 0 ? '+' : ''}${dc.toFixed(1)} °C`;
          level = 2;
        } else if (Math.abs(ds) > 4.0) {
          reason = `скачок пара ${ds > 0 ? '+' : ''}${ds.toFixed(1)} °C`;
          level = 2;
        }
        if (Math.abs(dc) < 0.02) flat++;
        else flat = 0;
        if (flat > 0 && flat % 120 === 0) {
          reason = 'куб не меняется более 2 минут';
          level = Math.max(level, 1);
        }
      }
    }

    if (reason) flags[i] = { level, reason };
  }

  for (const event of tempEvents) {
    const type = Number(event.type || 0);
    if (type < 1) continue;  // WARN и выше
    const seconds = Number(event.ts_ms || 0) / 1000;
    if (!seconds) continue;
    const index = nearestSample(points, seconds);
    if (index < 0 || Math.abs(points[index].t - seconds) > 20) continue;
    const level = type >= 3 ? 2 : 1;
    const label = `${event.name || 'событие'}: ${event.msg || ''}`;
    if (!flags[index] || flags[index].level < level) {
      flags[index] = { level, reason: label };
    }
  }

  return flags;
}

function drawChartAnomalies(u) {
  if (!u || !chartAnomalies.length || !chartData.length) return;
  const ctx = u.ctx;
  const top = u.bbox.top;
  const height = u.bbox.height;
  for (let i = 0; i < chartData.length; i++) {
    const flag = chartAnomalies[i];
    if (!flag) continue;
    const x = u.valToPos(chartData[i].t, 'x');
    if (!Number.isFinite(x)) continue;
    ctx.save();
    ctx.fillStyle = flag.level >= 2
      ? 'rgba(255, 59, 48, 0.18)'
      : 'rgba(255, 149, 0, 0.16)';
    ctx.fillRect(x - 2, top, 4, height);
    ctx.restore();
  }
}

async function fetchTempEvents() {
  try {
    const response = await api('/api/events?limit=100');
    if (!response.ok) return;
    const data = await response.json();
    tempEvents = Array.isArray(data) ? data : [];
  } catch (_) {
    tempEvents = [];
  }
}

function escapeHtml(value) {
  return String(value ?? '')
    .replaceAll('&', '&amp;')
    .replaceAll('<', '&lt;')
    .replaceAll('>', '&gt;')
    .replaceAll('"', '&quot;');
}

function formatTempTime(seconds) {
  return new Date(seconds * 1000).toLocaleTimeString([], {
    hour: '2-digit', minute: '2-digit', second: '2-digit'
  });
}

let tempLogLimit = 400;
let tempModalLastFocus = null;

function ensureTempModal() {
  let modal = document.getElementById('temp-modal');
  if (modal) return modal;

  document.body.insertAdjacentHTML('beforeend', `
    <div id="temp-modal" class="temp-modal" role="dialog" aria-modal="true"
         aria-hidden="true" aria-labelledby="temp-title">
      <div class="temp-sheet">
        <div class="temp-head">
          <div>
            <div id="temp-title" class="temp-title">Журнал температур</div>
            <div id="temp-sub" class="temp-sub"></div>
          </div>
          <button id="temp-close" class="temp-close" type="button"
                  aria-label="Закрыть">✕</button>
        </div>
        <div id="temp-summary" class="temp-summary"></div>
        <div class="temp-columns">
          <span>Время</span><span>Куб</span><span>Пар</span><span>Отметка</span>
        </div>
        <div id="temp-log" class="temp-log"></div>
        <div class="temp-actions">
          <button id="temp-refresh" class="btn btn-secondary" type="button">Обновить</button>
          <button id="temp-more" class="btn btn-secondary hidden" type="button">Показать ещё</button>
          <button id="temp-clear" class="btn btn-danger" type="button">Очистить</button>
        </div>
      </div>
    </div>
  `);

  modal = document.getElementById('temp-modal');
  const close = () => {
    modal.classList.remove('open');
    modal.setAttribute('aria-hidden', 'true');
    document.body.classList.remove('modal-open');
    document.getElementById('chart-card')?.setAttribute('aria-expanded', 'false');
    if (tempModalLastFocus && typeof tempModalLastFocus.focus === 'function') {
      tempModalLastFocus.focus();
    }
    tempModalLastFocus = null;
  };
  const refresh = async () => {
    await fetchTempEvents();
    chartAnomalies = computeTempAnomalies(chartData);
    renderTempLog();
    if (uplot) uplot.redraw();
  };

  document.getElementById('temp-close')?.addEventListener('click', close);
  modal.addEventListener('click', (event) => {
    if (event.target === modal) close();
  });
  document.addEventListener('keydown', (event) => {
    if (!modal.classList.contains('open')) return;
    if (event.key === 'Escape') {
      close();
      return;
    }
    if (event.key !== 'Tab') return;
    const focusable = Array.from(modal.querySelectorAll(
      'button, [href], input, select, textarea, [tabindex]:not([tabindex="-1"])'
    )).filter((element) => !element.disabled && element.offsetParent !== null);
    if (!focusable.length) return;
    const first = focusable[0];
    const last = focusable[focusable.length - 1];
    if (event.shiftKey && document.activeElement === first) {
      event.preventDefault();
      last.focus();
    } else if (!event.shiftKey && document.activeElement === last) {
      event.preventDefault();
      first.focus();
    }
  });
  document.getElementById('temp-refresh')?.addEventListener('click', refresh);
  document.getElementById('temp-more')?.addEventListener('click', () => {
    tempLogLimit += 400;
    renderTempLog();
  });
  document.getElementById('temp-clear')?.addEventListener('click', () => {
    clearTempHistory();
    renderTempLog();
  });

  return modal;
}

function renderTempLog() {
  const modal = ensureTempModal();
  const log = document.getElementById('temp-log');
  if (!log) return;
  chartAnomalies = computeTempAnomalies(chartData);

  const total = chartData.length;
  let alarms = 0;
  let warnings = 0;
  let min = Infinity;
  let max = -Infinity;
  for (let i = 0; i < total; i++) {
    const flag = chartAnomalies[i];
    if (flag) {
      if (flag.level >= 2) alarms++;
      else warnings++;
    }
    const value = chartData[i].tc;
    if (Number.isFinite(value)) {
      if (value < min) min = value;
      if (value > max) max = value;
    }
  }

  const from = total ? formatTempTime(chartData[0].t) : '—';
  const to = total ? formatTempTime(chartData[total - 1].t) : '—';
  const summary = document.getElementById('temp-summary');
  if (summary) {
    summary.innerHTML = total
      ? `Записей: <b>${total}</b> · аномалий: <b>${alarms}</b> · ` +
        `предупреждений: <b>${warnings}</b><br>` +
        `Куб: ${Number.isFinite(min) ? min.toFixed(1) : '—'}…` +
        `${Number.isFinite(max) ? max.toFixed(1) : '—'} °C · ${from}–${to}`
      : 'Записей пока нет. График заполняется во время процесса.';
  }
  const sub = document.getElementById('temp-sub');
  if (sub) {
    sub.textContent = 'Красное — аномалия, оранжевое — предупреждение. ' +
                      'Красные метки на графике соответствуют этим строкам.';
  }

  const rows = [];
  const start = Math.max(0, total - tempLogLimit);
  for (let i = total - 1; i >= start; i--) {
    const point = chartData[i];
    const flag = chartAnomalies[i];
    const cls = flag ? (flag.level >= 2 ? 'alarm' : 'warn') : '';
    const note = flag
      ? `<span class="temp-badge ${flag.level >= 2 ? 'alarm' : 'warn'}">` +
        `${flag.level >= 2 ? 'аномалия' : 'внимание'}</span> ` +
        escapeHtml(flag.reason)
      : '<span class="temp-ok">норма</span>';
    rows.push(`<div class="temp-row ${cls}">
      <span>${formatTempTime(point.t)}</span>
      <span>${Number.isFinite(point.tc) ? point.tc.toFixed(2) : '—'}</span>
      <span>${Number.isFinite(point.ts) ? point.ts.toFixed(2) : '—'}</span>
      <span class="temp-note">${note}</span>
    </div>`);
  }
  log.innerHTML = rows.length ? rows.join('')
                              : '<div class="empty">Нет данных</div>';

  const more = document.getElementById('temp-more');
  if (more) more.classList.toggle('hidden', start === 0);
}

async function openTempLog() {
  tempLogLimit = 400;
  await fetchTempEvents();
  chartAnomalies = computeTempAnomalies(chartData);
  const modal = ensureTempModal();
  tempModalLastFocus = document.activeElement;
  renderTempLog();
  modal.classList.add('open');
  modal.setAttribute('aria-hidden', 'false');
  document.body.classList.add('modal-open');
  document.getElementById('chart-card')?.setAttribute('aria-expanded', 'true');
  document.getElementById('temp-close')?.focus();
  if (uplot) uplot.redraw();
}

function cssVar(name) {  return getComputedStyle(document.documentElement).getPropertyValue(name).trim();
}

function drawChart() {
  if (!chart || !chart.ctx) return;
  const { ctx, width, height } = chart;
  if (!width || !height) return;

  ctx.clearRect(0, 0, width, height);

  const values = chartData.flatMap((p) => [p.tc, p.ts]).filter(Number.isFinite);
  if (values.length < 2) return;

  let min = Math.min(...values) - 2;
  let max = Math.max(...values) + 2;
  if (max - min < 1) { max += 0.5; min -= 0.5; }

  ctx.lineWidth = 0.5;
  ctx.strokeStyle = cssVar('--separator') || 'rgba(120,120,128,0.2)';
  for (let i = 0; i <= 3; i++) {
    const y = (i / 3) * height;
    ctx.beginPath();
    ctx.moveTo(0, y);
    ctx.lineTo(width, y);
    ctx.stroke();
  }

  const x = (index) => (index / Math.max(1, chartData.length - 1)) * width;
  const y = (value) => height - ((value - min) / (max - min)) * height;

  const line = (key, color) => {
    ctx.beginPath();
    ctx.lineWidth = 2;
    ctx.lineJoin = 'round';
    ctx.lineCap = 'round';
    ctx.strokeStyle = color;
    chartData.forEach((point, index) => {
      if (!Number.isFinite(point[key])) return;
      const px = x(index);
      const py = y(point[key]);
      if (index === 0) ctx.moveTo(px, py);
      else ctx.lineTo(px, py);
    });
    ctx.stroke();
  };

  line('tc', cssVar('--accent') || '#007aff');
  line('ts', cssVar('--orange') || '#ff9500');
}

// ------------------------------------------------------------------
// Действия
// ------------------------------------------------------------------
// Режимы для выбора на главном экране. Пиктограммы: docs/design/mode-icons.
// Плитки строим из каталога режимов листа настроек (device-settings.js):
// один список на дашборд и на лист, совпадающий с /api/hardware.
const MODE_TILES = deviceSettings.MODE_DATA.map(({ id, title, svg }) => ({ id, title, svg }));

const MODE_OVERVIEWS = {
  distill: {
    title: 'Дистилляция',
    summary: 'Контроль куба, пара и скорости отбора.',
    sequence: 'Разгон → рабочий режим → отбор → завершение и охлаждение',
    showFraction: true,
    metrics: [
      { key: 'tc', label: 'Температура куба', unit: '°C', primary: true },
      { key: 'ts', label: 'Температура верхней зоны', unit: '°C' },
      { key: 'rate', label: 'Скорость отбора', unit: 'мл/мин' },
      { key: 'volume', label: 'Собрано', unit: 'мл' }
    ]
  },
  rectify: {
    title: 'Ректификация',
    summary: 'Стабилизация колонны и контроль отбора фракций.',
    sequence: 'Разгон → работа на себя → стабилизация → головы → тело → хвосты',
    showFraction: true,
    metrics: [
      { key: 'ts', label: 'Температура колонны', unit: '°C', primary: true },
      { key: 'tc', label: 'Температура куба', unit: '°C' },
      { key: 'pressure', label: 'Давление', unit: 'бар' },
      { key: 'rate', label: 'Скорость отбора', unit: 'мл/мин' }
    ]
  },
  nbk: {
    title: 'Непрерывная бражная колонна',
    summary: 'Контроль температур зон, давления и текущего отбора.',
    sequence: 'Прогрев → стабилизация → подача сырья → промывка → завершение',
    showFraction: false,
    metrics: [
      { key: 'tc', label: 'Нижняя температурная зона', unit: '°C', primary: true },
      { key: 'ts', label: 'Верхняя температурная зона', unit: '°C' },
      { key: 'pressure', label: 'Давление', unit: 'бар' },
      { key: 'level', label: 'Уровень', unit: '%' }
    ]
  },
  vacuum: {
    title: 'Вакуумная перегонка',
    summary: 'Вакуум — основной параметр процесса; нагрев отображается отдельно.',
    sequence: 'Создание вакуума → стабилизация → перегонка → контролируемый сброс',
    showFraction: false,
    metrics: [
      { key: 'vacuum', label: 'Вакуум', unit: 'мбар', primary: true },
      { key: 'tc', label: 'Температура куба', unit: '°C' },
      { key: 'rate', label: 'Скорость отбора', unit: 'мл/мин' },
      { key: 'scaleMl', label: 'По весам', unit: 'мл' }
    ]
  },
  double: {
    title: 'Двойная / дробная перегонка',
    summary: 'Контроль температур и раздельного объёма фракций.',
    sequence: 'Первый проход → подготовка → второй проход → финальное охлаждение',
    showFraction: true,
    metrics: [
      { key: 'tc', label: 'Температура куба', unit: '°C', primary: true },
      { key: 'ts', label: 'Температура верхней зоны', unit: '°C' },
      { key: 'heads', label: 'Головы', unit: 'мл' },
      { key: 'body', label: 'Тело', unit: 'мл' },
      { key: 'tails', label: 'Хвосты', unit: 'мл' }
    ]
  },
  beer: {
    title: 'Пивоварение',
    summary: 'Температурные паузы и переходы рецепта вместо показателей отбора.',
    sequence: 'Затирание → mash-out → кипячение → охлаждение',
    showFraction: false,
    metrics: [
      { key: 'tc', label: 'Температура затора / котла', unit: '°C', primary: true },
      { key: 'tank', label: 'Температура бака', unit: '°C' },
      { key: 'stage', label: 'Этап рецепта', unit: '' },
      { key: 'power', label: 'Мощность нагрева', unit: '%' }
    ]
  },
  pvk: {
    title: 'ПВК',
    summary: 'Главная величина — температура рубашки; отдельно показана температура бака.',
    sequence: 'Нагрев рубашки → выдержка → перемешивание / подпитка → охлаждение',
    showFraction: false,
    metrics: [
      { key: 'jacket', label: 'Температура рубашки', unit: '°C', primary: true },
      { key: 'tank', label: 'Температура продукта', unit: '°C' },
      { key: 'level', label: 'Уровень', unit: '%' },
      { key: 'power', label: 'Мощность нагрева', unit: '%' }
    ]
  },
  ferment: {
    title: 'Брожение',
    summary: 'Температурный профиль ёмкости и стадия ферментации.',
    sequence: 'Основное брожение → диацетиловая пауза → cold crash → хранение',
    showFraction: false,
    metrics: [
      { key: 'tank', label: 'Температура ёмкости', unit: '°C', primary: true },
      { key: 'tc', label: 'Дополнительная температура', unit: '°C' },
      { key: 'pressure', label: 'Давление', unit: 'бар' },
      { key: 'stage', label: 'Стадия процесса', unit: '' }
    ]
  }
};

function dashboardModeId() {
  const id = state.mode === 'gabriel' ? 'double' : String(state.mode || 'distill');
  return MODE_OVERVIEWS[id] ? id : 'distill';
}

function modeOverviewMarkup() {
  const modeId = dashboardModeId();
  const view = MODE_OVERVIEWS[modeId];
  const tile = MODE_TILES.find((item) => item.id === modeId);
  const icon = tile
    ? '<span class="mode-overview-icon"><svg viewBox="0 0 96 96" fill="none" stroke="currentColor" stroke-width="3" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">' + tile.svg + '</svg></span>'
    : '';
  const metrics = view.metrics.map((metric) =>
    '<article class="kpi mode-metric' + (metric.primary ? ' mode-metric-primary' : '') + '">' +
      '<div class="kpi-label">' + metric.label + '</div>' +
      '<div class="mode-metric-value"><strong data-mode-value="' + metric.key + '">—</strong>' +
      '<span data-mode-unit="' + metric.key + '">' + metric.unit + '</span></div>' +
    '</article>'
  ).join('');
  return '<section id="mode-overview" class="section mode-overview mode-overview-' + modeId + '" data-mode="' + modeId + '" aria-label="Рабочая панель режима">' +
    '<div class="mode-overview-head">' + icon +
      '<div class="mode-overview-copy"><div class="mode-overview-kicker">РАБОЧИЙ РЕЖИМ</div>' +
      '<h2>' + view.title + '</h2><p>' + view.summary + '</p></div>' +
      '<span class="badge badge-idle" data-mode-stage>Ожидание</span></div>' +
    '<div class="mode-sequence"><span>Логика цикла</span><p>' + view.sequence + '</p></div>' +
    '<div class="mode-overview-grid">' + metrics + '</div></section>';
}

function modeMetricValue(key) {
  const t = (value) => Number.isFinite(value) && value > -50 && value < 150
    ? value.toFixed(2) : '—';
  const n = (value, digits = 1) => Number.isFinite(value) && value >= 0
    ? value.toFixed(digits) : '—';
  switch (key) {
    case 'tc': return t(state.tc);
    case 'ts': return t(state.ts);
    case 'jacket': return state.jacket === -1 ? '—' : t(state.jacket);
    case 'tank': return state.tank === -1 ? '—' : t(state.tank);
    case 'pressure': return Number.isFinite(state.pressure) && state.pressure > 0
      ? state.pressure.toFixed(2) : '—';
    case 'vacuum': return Number.isFinite(state.vacuum) && state.vacuum > 0
      ? String(Math.round(state.vacuum)) : '—';
    case 'rate': return Number.isFinite(state.rate) && state.rate > 0
      ? state.rate.toFixed(1) : '—';
    case 'volume': return String(Math.round(volumeMl()));
    case 'scaleMl': return state.scaleMl >= 0 ? n(state.scaleMl, 0) : '—';
    case 'heads': return n(Number(state.heads), 0);
    case 'body': return n(Number(state.body), 0);
    case 'tails': return n(Number(state.tails), 0);
    case 'level': return n(Number(state.level), 0);
    case 'power': return n(Number(state.power), 0);
    case 'stage': return STAGE_NAMES[state.stage] || '—';
    default: return '—';
  }
}

function updateModeOverview() {
  let panel = $('#mode-overview');
  if (!panel) return;
  const modeId = dashboardModeId();
  if (panel.dataset.mode !== modeId) {
    panel.outerHTML = modeOverviewMarkup();
    panel = $('#mode-overview');
  }
  if (!panel) return;
  const view = MODE_OVERVIEWS[modeId];
  for (const metric of view.metrics) {
    const value = panel.querySelector('[data-mode-value="' + metric.key + '"]');
    const unit = panel.querySelector('[data-mode-unit="' + metric.key + '"]');
    if (value) value.textContent = modeMetricValue(metric.key);
    if (unit) unit.textContent = metric.unit;
  }
  const stage = panel.querySelector('[data-mode-stage]');
  if (stage) {
    stage.textContent = state.running
      ? (state.paused ? 'Пауза' : (STAGE_NAMES[state.stage] || 'Работа'))
      : 'Ожидание';
    stage.className = 'badge ' + (state.estop || !state.safety
      ? 'badge-warn' : (state.running ? 'badge-active' : 'badge-idle'));
  }
  const legacyTemp = $('#legacy-temp-kpis');
  const legacyRate = $('#legacy-rate-kpis');
  const fraction = $('#fraction-control-card');
  if (legacyTemp) legacyTemp.hidden = true;
  if (legacyRate) legacyRate.hidden = true;
  if (fraction) fraction.hidden = !view.showFraction;
}

async function runAction(action, payload = {}) {
  const endpoints = {
    start: '/api/start',
    pause: '/api/pause',
    stop: '/api/stop',
    safety: '/api/safety',
    'overflow-reset': '/api/overflow/reset'
  };
  const path = endpoints[action];
  if (!path) return;

  if (commandsBlocked()) return;

  // Подтверждения для действий, которые меняют нагрев или снимают защиту.
  // Пауза безопасна и остаётся без диалога.
  if (action === 'start') {
    const ok = await ux.confirmAction(
      'Запустить процесс?',
      `Режим: ${modeTitle(payload.mode)}. Проверьте E-STOP, датчики и уровень.`,
      { okText: 'Запустить' }
    );
    if (!ok) return;
  } else if (action === 'stop') {
    const ok = await ux.confirmAction(
      'Остановить процесс?',
      'Нагрев и отбор будут остановлены.',
      { okText: 'Остановить', danger: true }
    );
    if (!ok) return;
  } else if (action === 'safety') {
    const ok = await ux.confirmAction(
      'Сбросить аварию?',
      'Убедитесь, что причина срабатывания устранена.',
      { okText: 'Сбросить' }
    );
    if (!ok) return;
  } else if (action === 'overflow-reset') {
    const ok = await ux.confirmAction(
      'Снять защёлку переполнения?',
      'Клапаны отбора снова смогут открыться. Проверьте уровень в приёмной ёмкости.',
      { okText: 'Снять', danger: true }
    );
    if (!ok) return;
  }

  try {
    const response = await postJson(path, payload);
    if (!response.ok) {
      let message = 'Ошибка ' + response.status;
      try {
        const errorBody = await response.json();
        if (errorBody && errorBody.error) message = String(errorBody.error);
      } catch (_) {}
      haptic('error');
      if (action === 'start') uxV3.showStartBlock(message);
      else toast(message);
      return;
    }
    const data = await response.json().catch(() => ({}));
    haptic('light');
    if (action === 'overflow-reset') {
      if (typeof data.overflow_latched !== 'undefined') {
        state.overflow = !!data.overflow_latched;
      } else {
        state.overflow = false;
      }
      toast('Защёлка переполнения снята');
    } else {
      toast('Команда принята');
    }
    await pollState();
  } catch (_) {
    haptic('error');
    toast('НЕТ СВЯЗИ');
  }
}

// ------------------------------------------------------------------
// Фракции
// ------------------------------------------------------------------
function renderFraction() {
  const fraction = fractionFromStage(state.stage);
  const app = $('#app');
  if (!app) return;

  app.innerHTML = `
    <section class="section">
      <div class="card hero-card">
        <div class="hero-label">Текущая фракция</div>
        <div class="hero-value"><span id="fraction-name">${fraction.label}</span></div>
        <div class="hero-meta">
          <span class="badge badge-${fraction.key}">${STAGE_NAMES[state.stage] || '—'}</span>
        </div>
      </div>
    </section>

    <section class="section">
      <div class="section-title">Пороги автоматики</div>
      <div class="card">
        <div class="card-row">
          <div class="card-row-main">
            <div class="card-row-title">Головы → Тело</div>
            <div class="card-row-sub">78.5 °C или 50 мл</div>
          </div>
          <span class="card-row-value">авто</span>
        </div>
        <div class="card-row">
          <div class="card-row-main">
            <div class="card-row-title">Тело → Хвосты</div>
            <div class="card-row-sub">83.0 °C или 2000 мл</div>
          </div>
          <span class="card-row-value">авто</span>
        </div>
        <div class="card-row">
          <div class="card-row-main">
            <div class="card-row-title">Хвосты → Готово</div>
            <div class="card-row-sub">98.0 °C</div>
          </div>
          <span class="card-row-value">авто</span>
        </div>
      </div>
    </section>

    <section class="section">
      <div class="card">
        <div class="card-row">
          <div class="card-row-main">
            <div class="card-row-title">Собрано</div>
            <div class="card-row-sub">головы / тело / хвосты</div>
          </div>
          <span class="card-row-value" id="fraction-volume">0 / 0 / 0 мл</span>
        </div>
      </div>
      <p class="hint mt-8">
        Переключение фракций выполняет сама прошивка по температуре с поправкой
        на давление. Ручной выбор в этой версии не поддерживается: это
        предотвращает конфликт с автоматикой безопасности.
      </p>
    </section>
  `;

  updateFractionsLive();
}

function updateFractionsLive() {
  if (currentPage !== 'fraction') return;

  const fraction = fractionFromStage(state.stage);
  const name = $('#fraction-name');
  if (name) name.textContent = fraction.label;

  const volume = $('#fraction-volume');
  if (volume) {
    volume.textContent = `${Math.round(state.heads)} / ${Math.round(state.body)} / ${Math.round(state.tails)} мл`;
  }
}

// ------------------------------------------------------------------
// Настройки
// ------------------------------------------------------------------
function renderCalibration() {
  const app = $('#app');
  if (!app) return;

  app.innerHTML = `
    <section class="section">
      <div class="card task-list">
        <a class="task-row" href="/?page=autotune" data-page-link="autotune">
          <span class="task-icon"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" aria-hidden="true"><path d="M4 21v-7M4 10V3M12 21v-9M12 8V3M20 21v-5M20 12V3"/><path d="M1 14h6M9 8h6M17 16h6"/></svg></span>
          <span class="body grow">PID-автотюн</span>
          <span class="chevron" aria-hidden="true">›</span>
        </a>
      </div>
    </section>
    <section class="section">
      <div class="section-title">Регулирование</div>
      <form id="control-form" class="card">
        <div class="field">
          <span class="field-label">Режим управления</span>
          <div class="segmented" id="ctrl-seg">
            <button type="button" data-val="0" class="active">PID</button>
            <button type="button" data-val="1">ШИМ / HYS</button>
          </div>
        </div>

        <div class="field">
          <span class="field-label">Устройство отбора</span>
          <div class="segmented" id="out-seg">
            <button type="button" data-val="0" class="active">Клапан</button>
            <button type="button" data-val="1">Насос</button>
          </div>
        </div>

        <div class="card-row">
          <div class="card-row-main">
            <div class="card-row-title">Многоуровневый адаптивный PID</div>
            <div class="card-row-sub">L1 фазы + L2 RLS + L3 откат; только после verified</div>
          </div>
          <input id="ad-pid" type="checkbox">
        </div>

        <div class="field">
          <span class="field-label">Внешний регулятор мощности</span>
          <div class="segmented" id="reg-seg">
            <button type="button" data-val="0" class="active">Нет</button>
            <button type="button" data-val="1">KVIC</button>
            <button type="button" data-val="2">РМВ-К</button>
            <button type="button" data-val="3">SEM</button>
            <button type="button" data-val="4">SSR</button>
            <button type="button" data-val="5">Finglai</button>
          </div>
          <p class="hint mt-8">
            UART-регуляторы подключайте только через оптронную развязку.
            Земли контроллера и силовой части не соединяйте.
          </p>
          <p id="reg-status" class="hint"></p>
        </div>

        <div class="field">
          <label class="field-label" for="reg-baud">Скорость UART, бод</label>
          <input id="reg-baud" class="input" type="number" min="1200" max="115200" step="1" inputmode="numeric" value="9600">
        </div>

        <div class="field">
          <label class="field-label" for="reg-gpio">PWM GPIO (ESP32-S3: 0–21, 26–48)</label>
          <input id="reg-gpio" class="input" type="number" min="-1" max="48" step="1" inputmode="numeric" value="-1">
          <p class="hint mt-8">-1 = не задан. GPIO 22–25 у ESP32-S3 отсутствуют; 26–37 обычно заняты flash/PSRAM.</p>
        </div>

        <div class="field">
          <label class="field-label" for="reg-freq">Частота PWM, Гц</label>
          <input id="reg-freq" class="input" type="number" min="1" max="20000" step="1" inputmode="numeric" value="1000">
          <p class="hint mt-8">5 кГц подходит не всем входам. Для AC SSR нужен zero-cross или иной режим.</p>
        </div>

        <div class="field">
          <label class="field-label" for="reg-res">Разрядность PWM, бит</label>
          <input id="reg-res" class="input" type="number" min="1" max="14" step="1" inputmode="numeric" value="10">
        </div>

        <div class="card-row">
          <div class="card-row-main">
            <div class="card-row-title">Инверсия PWM</div>
            <div class="card-row-sub">Активный низкий вход: 0 % = высокий уровень</div>
          </div>
          <input id="reg-inv" type="checkbox">
        </div>

        <div class="field">
          <label class="field-label" for="analog-range">Finglai SSVR: аналоговый диапазон</label>
          <select id="analog-range" class="input">
            <option value="0">0–5 В (CONT +, COM −)</option>
            <option value="1">0–10 В</option>
            <option value="2">0–3,3 В</option>
          </select>
        </div>

        <div class="field">
          <label class="field-label" for="analog-min">Калибровка 0 В: duty, %</label>
          <input id="analog-min" class="input" type="number" min="0" max="99" step="0.1" inputmode="decimal" value="0">
        </div>

        <div class="field">
          <label class="field-label" for="analog-max">Калибровка макс.: duty, %</label>
          <input id="analog-max" class="input" type="number" min="1" max="100" step="0.1" inputmode="decimal" value="100">
        </div>

        <div class="card-row">
          <div class="card-row-main">
            <div class="card-row-title">Finglai: процент = электрическая мощность</div>
            <div class="card-row-sub">Команда = 100·sqrt(P/100) при линейном RMS-напряжении SSVR</div>
          </div>
          <input id="ssvr-sqrt" type="checkbox" checked>
        </div>

        <div class="field">
          <label class="field-label" for="rate">Скорость отбора, мл/мин</label>
          <input id="rate" class="input" type="number" min="0" max="200" step="0.1" inputmode="decimal" placeholder="0.0">
        </div>

        <div class="field">
          <label class="field-label" for="hys">Гистерезис, °C</label>
          <input id="hys" class="input" type="number" min="0" max="10" step="0.1" inputmode="decimal" placeholder="0.5">
        </div>

        <div class="field">
          <label class="field-label" for="steps">Шагов на мл</label>
          <input id="steps" class="input" type="number" min="1" max="100000" step="1" inputmode="numeric" placeholder="320">
        </div>

        <button class="btn btn-primary btn-block" type="submit">Сохранить настройки</button>
      </form>
    </section>

    <section class="section">
      <div class="section-title">Проверка дозатора</div>
      <div class="card">
        <p class="hint">
          Поставьте трубку в мерный цилиндр. После дозы замерьте объём:
          шаги = старые шаги × факт / 10. Сохраните новое значение выше.
        </p>
        <div class="btn-row mt-8">
          <button class="btn btn-secondary" type="button" data-dose="10">10 мл</button>
          <button class="btn btn-secondary" type="button" data-dose="50">50 мл</button>
        </div>
      </div>
    </section>

    <section class="section">
      <div class="section-title">Калибровка насоса (pump_cal)</div>
      <div class="card">
        <div id="pump-cal-points" class="hint">Загрузка…</div>
        <div class="field"><label class="field-label" for="pump-speed">Скорость, %</label><input id="pump-speed" class="input" type="number" step="1" min="0" max="100" value="50"></div>
        <div class="field"><label class="field-label" for="pump-flow">Поток, мл/мин</label><input id="pump-flow" class="input" type="number" step="0.1" min="0" value="20"></div>
        <div class="card-row"><button id="pump-add" class="btn btn-small" type="button">Добавить точку</button><button id="pump-save" class="btn btn-small btn-primary" type="button">Сохранить</button></div>
      </div>
    </section>
    <section class="section">
      <div class="section-title">HX711: мульти-точечная калибровка</div>
      <div class="card">
        <div id="scale-pts" class="hint">Загрузка…</div>
        <div class="field"><label class="field-label" for="scale-known-g">Известный вес, г</label><input id="scale-known-g" class="input" type="number" step="1" min="1" value="1000"></div>
        <div class="card-row">
          <button id="scale-add-pt" class="btn btn-small" type="button">Добавить точку</button>
          <button id="scale-apply-pt" class="btn btn-small btn-primary" type="button">Применить</button>
          <button id="scale-clear-pt" class="btn btn-small" type="button">Очистить</button>
        </div>
      </div>
    </section>
    <section class="section">
      <div class="section-title">Поправки датчиков</div>
      <div class="card">
        <div id="trim-list" class="hint">Загрузка…</div>
        <p class="hint mt-8">
          «Ноль» запоминает текущее показание как 0. Для температуры откроется
          запрос эталона: введите реальную температуру датчика в этот момент.
          Поправки хранятся в NVS и применяются сразу.
        </p>
      </div>
    </section>
    <section class="section">
      <div class="section-title">Планировщик / калькулятор прогона</div>
      <form id="planner-form" class="card">
        <div class="field"><label class="field-label" for="pl-vol">Объём, л</label><input id="pl-vol" class="input" type="number" step="0.1" value="20"></div>
        <div class="field"><label class="field-label" for="pl-abv">Крепость, %</label><input id="pl-abv" class="input" type="number" step="0.1" value="40"></div>
        <div class="field"><label class="field-label" for="pl-pwr">Мощность, Вт</label><input id="pl-pwr" class="input" type="number" step="50" value="3000"></div>
        <button class="btn btn-primary btn-block" type="submit">Рассчитать</button>
        <div id="planner-result" class="hint mt-8"></div>
      </form>
    </section>
  `;

  $$('[data-dose]', app).forEach((button) => {
    button.addEventListener('click', async () => {
      const volume = Number(button.dataset.dose || 10);
      try {
        const response = await postJson('/api/dose', {
          volume_ml: volume,
          rate_mlmin: Number($('#rate')?.value || 60)
        });
        if (!response.ok) throw new Error(String(response.status));
        toast('Дозирование ' + volume + ' мл запущено');
      } catch (_) {
        toast('Не удалось запустить дозатор');
      }
    });
  });

  bindSegmented('#ctrl-seg');
  bindSegmented('#out-seg');
  bindSegmented('#reg-seg');

  $('#control-form')?.addEventListener('submit', async (event) => {
    event.preventDefault();
    const body = {
      ctrl_mode: Number($('#ctrl-seg .active')?.dataset.val || 0),
      out_dev: Number($('#out-seg .active')?.dataset.val || 0),
      regulator: Number($('#reg-seg .active')?.dataset.val || 0),
      reg_baud: Number($('#reg-baud')?.value || 9600),
      reg_gpio: Number($('#reg-gpio')?.value ?? -1),
      reg_freq: Number($('#reg-freq')?.value || 1000),
      reg_resolution: Number($('#reg-res')?.value || 10),
      reg_inverted: Number($('#reg-seg .active')?.dataset.val) === 5
        ? false
        : !!$('#reg-inv')?.checked,
      analog_range: Number($('#analog-range')?.value || 0),
      analog_min_pct: Number($('#analog-min')?.value || 0),
      analog_max_pct: Number($('#analog-max')?.value ?? 100),
      ssvr_power_sqrt: !!$('#ssvr-sqrt')?.checked,
      adaptive_pid: !!$('#ad-pid')?.checked,
      rate_mlmin: Number($('#rate')?.value || 0),
      hys: Number($('#hys')?.value || 0),
      steps_per_ml: Number($('#steps')?.value || 1)
    };
    try {
      const response = await postJson('/api/control', body);
      if (!response.ok) throw new Error(String(response.status));
      toast('Настройки сохранены');
    } catch (_) {
      toast('Не удалось сохранить настройки');
    }
  });

  loadControlSettings();

  // pump_cal
  let pumpPts = [];
  async function loadPumpCal() {
    try {
      const d = await (await fetch('/api/calib/pump')).json();
      pumpPts = d.points || [];
      $('#pump-cal-points').textContent = pumpPts.map(p => `${p.speed}%→${p.flow} мл/мин`).join(', ') || 'Нет точек';
    } catch (_) { $('#pump-cal-points').textContent = 'Ошибка загрузки'; }
  }
  $('#pump-add')?.addEventListener('click', () => {
    const speed = Number($('#pump-speed').value), flow = Number($('#pump-flow').value);
    if (!Number.isFinite(speed)||!Number.isFinite(flow)) return;
    pumpPts.push({speed, flow});
    $('#pump-cal-points').textContent = pumpPts.map(p => `${p.speed}%→${p.flow} мл/мин`).join(', ');
  });
  $('#pump-save')?.addEventListener('click', async () => {
    try { await postJson('/api/calib/pump', {points: pumpPts}); toast('Калибровка насоса сохранена'); loadPumpCal(); }
    catch (_) { toast('Ошибка сохранения'); }
  });
  loadPumpCal();

  async function loadScalePts() {
    try {
      const d = await (await fetch('/api/calib/scale/points')).json();
      const pts = d.points || [];
      $('#scale-pts').textContent = pts.length ? pts.map(p => `${p.g}г(raw ${p.raw})`).join(', ') + ` | scale=${Number(d.scale).toFixed(6)} offset=${d.offset}` : 'Нет точек';
    } catch (_) { $('#scale-pts').textContent = 'Ошибка загрузки'; }
  }
  $('#scale-add-pt')?.addEventListener('click', async () => {
    const known_g = Number($('#scale-known-g').value);
    try { await postJson('/api/calib/scale/points/add', {known_g}); toast('Точка добавлена'); loadScalePts(); } catch (_) { toast('Ошибка'); }
  });
  $('#scale-apply-pt')?.addEventListener('click', async () => {
    try { await postJson('/api/calib/scale/points/apply', {}); toast('Калибровка применена'); loadScalePts(); } catch (_) { toast('Ошибка'); }
  });
  $('#scale-clear-pt')?.addEventListener('click', async () => {
    try { await postJson('/api/calib/scale/points/clear', {}); toast('Точки очищены'); loadScalePts(); } catch (_) { toast('Ошибка'); }
  });
  loadScalePts();

  // Поправки всех датчиков: zero/span для линейных, эталон для температуры.
  const TRIM_KEYS = ['pressure', 'vacuum', 'spill', 'mq3', 'pt506', 'xgzp', 'baro', 'zmpt'];
  const TRIM_NAMES = {
    pressure: 'Давление в колонне, бар',
    vacuum: 'Вакуум, мбар',
    spill: 'Пролив, В',
    mq3: 'MQ-3, ppm',
    pt506: 'Рубашка ПВК, бар',
    xgzp: 'XGZP6897D, кПа',
    baro: 'Барометр, гПа',
    zmpt: 'ZMPT101B, В'
  };
  function fmtTrim(value, digits) {
    return Number.isFinite(Number(value)) ? Number(value).toFixed(digits) : '—';
  }
  async function loadTrims() {
    try {
      const d = await (await fetch('/api/calib/sensors')).json();
      const rows = TRIM_KEYS.map((key) => {
        const s = d[key] || {};
        return `<div class="card-row">
          <div class="card-row-main">
            <div class="card-row-title">${TRIM_NAMES[key]}</div>
            <div class="card-row-sub">сейчас ${fmtTrim(s.value, 2)}; ноль ${fmtTrim(s.zero, 3)}, шкала ${fmtTrim(s.span, 3)}</div>
          </div>
          <button class="btn btn-small" type="button" data-trim-zero="${key}">Ноль</button>
          <button class="btn btn-small" type="button" data-trim-reset="${key}">Сброс</button>
        </div>`;
      }).join('');
      const ntc = (d.ntc || []).map((c) => `<div class="card-row">
        <div class="card-row-main">
          <div class="card-row-title">NTC ${Number(c.i) + 1}</div>
          <div class="card-row-sub">${c.ok ? fmtTrim(c.value, 1) + ' °C' : 'нет данных'}; смещение ${fmtTrim(c.offset, 2)} °C</div>
        </div>
        <button class="btn btn-small" type="button" data-ntc-ref="${c.i}">Эталон</button>
        <button class="btn btn-small" type="button" data-ntc-zero="${c.i}">Ноль</button>
        <button class="btn btn-small" type="button" data-ntc-params="${c.i}">R25/B</button>
      </div>`).join('');
      const ds = (d.ds18b20 || []).map((c) => `<div class="card-row">
        <div class="card-row-main">
          <div class="card-row-title">DS18B20 #${Number(c.i) + 1}${c.addr ? ` · ${escapeHtml(c.addr)}` : ''}</div>
          <div class="card-row-sub">${fmtTrim(c.value, 1)} °C; смещение ${fmtTrim(c.offset, 2)}, шкала ${fmtTrim(c.scale, 3)}</div>
        </div>
        <button class="btn btn-small" type="button" data-ds-ref="${c.i}">Эталон</button>
        <button class="btn btn-small" type="button" data-ds-zero="${c.i}">Ноль</button>
      </div>`).join('');
      $('#trim-list').innerHTML = rows + ntc + ds;
    } catch (_) {
      $('#trim-list').textContent = 'Ошибка загрузки';
    }
  }
  async function trimPost(body) {
    try {
      await postJson('/api/calib/sensors', body);
      toast('Поправка сохранена');
      loadTrims();
    } catch (_) {
      toast('Ошибка сохранения');
    }
  }
  app.addEventListener('click', (event) => {
    const zero = event.target.closest('[data-trim-zero]');
    if (zero) { trimPost({ sensor: zero.dataset.trimZero, capture_zero: true }); return; }
    const reset = event.target.closest('[data-trim-reset]');
    if (reset) { trimPost({ sensor: reset.dataset.trimReset, reset: true }); return; }
    const ntcRef = event.target.closest('[data-ntc-ref]');
    if (ntcRef) {
      const ref = Number(prompt('Эталонная температура, °C', '0'));
      if (Number.isFinite(ref)) trimPost({ sensor: 'ntc', idx: Number(ntcRef.dataset.ntcRef), reference_c: ref });
      return;
    }
    const ntcZero = event.target.closest('[data-ntc-zero]');
    if (ntcZero) { trimPost({ sensor: 'ntc', idx: Number(ntcZero.dataset.ntcZero), reference_c: 0 }); return; }
    const ntcParams = event.target.closest('[data-ntc-params]');
    if (ntcParams) {
      const idx = Number(ntcParams.dataset.ntcParams);
      const r25 = Number(prompt('R25 канала, Ом (например 10000)', '10000'));
      if (!Number.isFinite(r25)) return;
      const beta = Number(prompt('B25/85 канала (например 3950)', '3950'));
      if (!Number.isFinite(beta)) return;
      postJson('/api/ntc/calib', { ch: idx, r25, beta })
        .then(() => { toast('Параметры канала сохранены'); loadTrims(); })
        .catch(() => toast('Ошибка сохранения'));
      return;
    }
    const dsRef = event.target.closest('[data-ds-ref]');
    if (dsRef) {
      const ref = Number(prompt('Эталонная температура, °C', '0'));
      if (Number.isFinite(ref)) trimPost({ sensor: 'ds18b20', idx: Number(dsRef.dataset.dsRef), reference_c: ref });
      return;
    }
    const dsZero = event.target.closest('[data-ds-zero]');
    if (dsZero) trimPost({ sensor: 'ds18b20', idx: Number(dsZero.dataset.dsZero), reference_c: 0 });
  });
  loadTrims();

  $('#planner-form')?.addEventListener('submit', async (e) => {
    e.preventDefault();
    const body = { volume_l: Number($('#pl-vol').value), abv_pct: Number($('#pl-abv').value), power_w: Number($('#pl-pwr').value) };
    try {
      const r = await postJson('/api/planner/calc', body);
      const d = await r.json();
      const est = d.estimate || {};
      $('#planner-result').textContent = `Абс. спирт: ${Number(est.absolute_alcohol_l||0).toFixed(3)} л, Головы: ${Number(est.heads_l||0).toFixed(3)} л, Тело: ${Number(est.body_l||0).toFixed(3)} л, Хвосты: ${Number(est.tails_l||0).toFixed(3)} л, Время: ${Number(est.time_h||0).toFixed(2)} ч`;
    } catch (_) { $('#planner-result').textContent = 'Ошибка расчёта'; }
  });
}

async function renderProfiles() {
  const app = $('#app');
  if (!app) return;

  app.innerHTML = `
    <section class="section">
      <div class="section-title">Сохранённые профили</div>
      <div id="profile-list" class="card"><div class="empty">Загрузка…</div></div>
    </section>

    <section class="section">
      <div class="section-title">Создать / изменить</div>
      <form id="profile-form" class="card">
        <div class="field">
          <label class="field-label" for="profile-name">Имя профиля</label>
          <input id="profile-name" class="input" type="text" maxlength="31" placeholder="default">
        </div>
        <div class="field">
          <label class="field-label" for="profile-json">JSON профиля</label>
          <textarea id="profile-json" class="input profile-json" rows="7" spellcheck="false">{}</textarea>
        </div>
        <button class="btn btn-primary btn-block" type="submit">Сохранить профиль</button>
        <p class="hint mt-8">
          Профиль — JSON с уставками. Выбор профиля для процесса выполняется
          на устройстве; здесь можно создать, прочитать и удалить файл.
        </p>
      </form>
    </section>
  `;

  $('#profile-form')?.addEventListener('submit', async (event) => {
    event.preventDefault();
    const name = ($('#profile-name')?.value || '').trim();
    const raw = ($('#profile-json')?.value || '').trim();
    if (!name) { toast('Укажите имя профиля'); return; }
    let profile;
    try { profile = JSON.parse(raw || '{}'); } catch (_) {
      toast('JSON некорректен'); return;
    }
    if (!profile || typeof profile !== 'object' || Array.isArray(profile)) {
      toast('Профиль должен быть JSON-объектом'); return;
    }
    try {
      const response = await postJson('/api/profiles', { name, profile });
      if (!response.ok) throw new Error(String(response.status));
      toast('Профиль сохранён');
      loadProfiles();
    } catch (_) {
      toast('Не удалось сохранить профиль');
    }
  });

  loadProfiles();
}

async function loadProfiles() {
  const list = $('#profile-list');
  if (!list) return;
  list.innerHTML = '<div class="empty">Загрузка…</div>';

  try {
    const response = await api('/api/profiles');
    if (!response.ok) {
      const message = 'Ошибка ' + response.status;
      list.innerHTML = `<div class="empty">${message}</div>`;
      return;
    }
    const names = await response.json();
    if (!Array.isArray(names) || names.length === 0) {
      list.innerHTML = '<div class="empty">Профилей нет</div>';
      return;
    }

    list.textContent = '';
    names.forEach((name) => {
      const row = document.createElement('div');
      row.className = 'card-row';

      const main = document.createElement('div');
      main.className = 'card-row-main';
      const title = document.createElement('div');
      title.className = 'card-row-title';
      title.textContent = name;
      main.appendChild(title);

      const actions = document.createElement('div');
      actions.className = 'row';

      const load = document.createElement('button');
      load.className = 'btn btn-ghost';
      load.type = 'button';
      load.textContent = 'Открыть';
      load.addEventListener('click', async () => {
        try {
          const r = await api('/api/profiles?name=' + encodeURIComponent(name));
          if (!r.ok) throw new Error(String(r.status));
          const data = await r.json();
          const input = $('#profile-name');
          const json = $('#profile-json');
          if (input) input.value = name;
          if (json) json.value = JSON.stringify(data, null, 2);
          toast('Профиль загружен в редактор');
        } catch (_) {
          toast('Не удалось прочитать профиль');
        }
      });

      const remove = document.createElement('button');
      remove.className = 'btn btn-ghost text-danger';
      remove.type = 'button';
      remove.textContent = 'Удалить';
      remove.addEventListener('click', async () => {
        if (!window.confirm('Удалить профиль «' + name + '»?')) return;
        try {
          const r = await api('/api/profiles', {
            method: 'DELETE',
            body: JSON.stringify({ name })
          });
          if (!r.ok) throw new Error(String(r.status));
          toast('Профиль удалён');
          loadProfiles();
        } catch (_) {
          toast('Не удалось удалить профиль');
        }
      });

      actions.appendChild(load);
      actions.appendChild(remove);
      row.appendChild(main);
      row.appendChild(actions);
      list.appendChild(row);

      attachSwipeAction(row, {
        label: 'Удалить',
        onAction: async () => {
          try {
            const r = await api('/api/profiles', {
              method: 'DELETE',
              body: JSON.stringify({ name })
            });
            if (!r.ok) throw new Error(String(r.status));
            haptic('heavy');
            toast('Профиль удалён');
            return true;
          } catch (_) {
            haptic('error');
            toast('Не удалось удалить профиль');
            return false;
          }
        }
      });
    });
  } catch (_) {
    list.innerHTML = '<div class="empty">НЕТ СВЯЗИ</div>';
  }
}

function setSegment(selector, value) {
  $$(selector + ' button').forEach((button) => {
    button.classList.toggle('active', Number(button.dataset.val) === Number(value));
  });
}

function segmentValue(selector, fallback = 0) {
  const active = $(selector + ' .active');
  return active ? Number(active.dataset.val) : fallback;
}

async function renderSelection() {
  const app = $('#app');
  if (!app) return;

  app.innerHTML = `
    <section class="section">
      <div class="card task-list">
        <a class="task-row" href="/?page=selection-params" data-page-link="selection-params">
          <span class="task-icon"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" aria-hidden="true"><path d="M12 14a2 2 0 1 0 0-4 2 2 0 0 0 0 4z"/><path d="M13.4 10.6 19 5"/><path d="M4 18a8 8 0 1 1 16 0"/></svg></span>
          <span class="body grow">Параметры отбора</span>
          <span class="chevron" aria-hidden="true">›</span>
        </a>
      </div>
    </section>
    <section class="section">
      <div class="section-title">Отбор · вариант</div>
      <div class="card">
        <div class="card-row">
          <div class="card-row-main">
            <div class="card-row-title">Использовать Периодический отбор</div>
            <div class="card-row-sub">Заменяет старую логику фракций</div>
          </div>
          <input id="sel-enabled" type="checkbox">
        </div>

        <div class="card-row">
          <div class="card-row-main">
            <div class="card-row-title">Профиль режима</div>
            <div class="card-row-sub">open/close и устройство при старте процесса</div>
          </div>
          <input id="sel-auto-defaults" type="checkbox">
        </div>

        <div class="field mt-16">
          <span class="field-label">Устройство отбора</span>
          <div class="segmented" id="seg-device">
            <button type="button" data-val="0" class="active">Клапан</button>
            <button type="button" data-val="1">Насос</button>
          </div>
        </div>

        <div class="field">
          <span class="field-label">Режим переходов</span>
          <div class="segmented" id="seg-transition">
            <button type="button" data-val="0" class="active">Авто</button>
            <button type="button" data-val="1">Вручную</button>
          </div>
        </div>

        <div class="field">
          <span class="field-label">Режим отбора</span>
          <div class="segmented" id="seg-select">
            <button type="button" data-val="0" class="active">Периодический</button>
            <button type="button" data-val="1">Непрерывный</button>
          </div>
        </div>

        <div class="field">
          <span class="field-label">Алгоритм отбора</span>
          <div class="segmented" id="seg-algo">
            <button type="button" data-val="0" class="active">Классический</button>
            <button type="button" data-val="1">Тренд</button>
            <button type="button" data-val="2">Адаптивный</button>
          </div>
        </div>

        <div class="field">
          <span class="field-label">Датчик этапа</span>
          <div class="segmented" id="seg-sensor">
            <button type="button" data-val="0" class="active">T куба</button>
            <button type="button" data-val="1">T пара</button>
            <button type="button" data-val="2">T колонны</button>
          </div>
        </div>

        <button class="btn btn-primary btn-block mt-8" type="button" id="selection-save">
          Сохранить вариант
        </button>
      </div>
      <p class="hint">
        Периодический режим открывает клапан на open_time внутри периода.
        Непрерывный для клапана — постоянно открыт; для насоса — постоянная
        подача. Отбор не отключает E-STOP и safety.
      </p>
    </section>
  `;

  bindSegmented('#seg-device');
  bindSegmented('#seg-transition');
  bindSegmented('#seg-select');
  bindSegmented('#seg-algo');
  bindSegmented('#seg-sensor');

  try {
    const response = await fetch('/api/selection/config');
    if (response.ok) {
      const cfg = await response.json();
      $('#sel-enabled').checked = !!cfg.enabled;
      if ($('#sel-auto-defaults')) $('#sel-auto-defaults').checked = !!cfg.auto_mode_defaults;
      setSegment('#seg-device', cfg.out_device);
      setSegment('#seg-transition', cfg.transition_mode);
      setSegment('#seg-select', cfg.select_mode);
      setSegment('#seg-algo', cfg.algo);
      setSegment('#seg-sensor', cfg.sensor);
    }
  } catch (_) {}

  $('#selection-save')?.addEventListener('click', async () => {
    try {
      const response = await postJson('/api/selection/options', {
        enabled: !!$('#sel-enabled')?.checked,
        auto_mode_defaults: !!$('#sel-auto-defaults')?.checked,
        out_device: segmentValue('#seg-device'),
        transition_mode: segmentValue('#seg-transition'),
        select_mode: segmentValue('#seg-select'),
        algo: segmentValue('#seg-algo'),
        sensor: segmentValue('#seg-sensor')
      });
      if (!response.ok) throw new Error(String(response.status));
      toast('Вариант отбора сохранён');
      pollSelection();
    } catch (_) {
      toast('Не удалось сохранить вариант отбора');
    }
  });
}

async function renderSelectionParams() {
  const app = $('#app');
  if (!app) return;

  app.innerHTML = `
    <section class="section">
      <div class="section-title">Заливка куба</div>
      <div class="card">
        <div class="field">
          <label class="field-label" for="abv-volume">Начальный объём, мл</label>
          <input id="abv-volume" class="input" type="number" min="1" max="200000" step="1" value="20000">
        </div>
        <div class="field">
          <label class="field-label" for="abv-percent">Начальная крепость, %</label>
          <input id="abv-percent" class="input" type="number" min="0" max="100" step="0.1" value="40">
        </div>
        <button class="btn btn-secondary btn-block" type="button" id="abv-save">
          Сохранить заливку
        </button>
        <p class="hint mt-8">
          Остаток спирта оценивается по T куба, давлению и скорости отбора.
          Значения сбрасываются при старте процесса.
        </p>
      </div>
    </section>

    <section class="section">
      <div class="section-title">Головы</div>
      <div class="card">
        <div class="field">
          <label class="field-label" for="heads-timer">Таймер, мин (0 — без таймера)</label>
          <input id="heads-timer" class="input" type="number" min="0" step="1" value="60">
        </div>
        <div class="field">
          <label class="field-label" for="heads-open">Открыт, с</label>
          <input id="heads-open" class="input" type="number" min="0" step="0.1" value="2.0">
        </div>
        <div class="field">
          <label class="field-label" for="heads-close">Закрыт, с</label>
          <input id="heads-close" class="input" type="number" min="0" step="0.1" value="8.0">
        </div>
      </div>
    </section>

    <section class="section">
      <div class="section-title">Тело</div>
      <div class="card">
        <div class="field">
          <label class="field-label" for="body-open">Открыт, с</label>
          <input id="body-open" class="input" type="number" min="0" step="0.1" value="1.5">
        </div>
        <div class="field">
          <label class="field-label" for="body-close">Закрыт, с</label>
          <input id="body-close" class="input" type="number" min="0" step="0.1" value="8.5">
        </div>
        <div class="field">
          <label class="field-label" for="body-hyst">Гистерезис, °C</label>
          <input id="body-hyst" class="input" type="number" min="0" step="0.01" value="0.2">
        </div>
        <div class="field">
          <label class="field-label" for="body-decr">Декремент open_time, %</label>
          <input id="body-decr" class="input" type="number" min="0" max="100" step="1" value="10">
        </div>
        <div class="field">
          <label class="field-label" for="body-min">Минимальный open_time, с</label>
          <input id="body-min" class="input" type="number" min="0.1" step="0.1" value="0.1">
        </div>
        <div class="field">
          <label class="field-label" for="body-delay">Задержка фиксации T, мин</label>
          <input id="body-delay" class="input" type="number" min="0" step="1" value="0">
        </div>
      </div>
    </section>

    <section class="section">
      <div class="section-title">Хвосты</div>
      <div class="card">
        <div class="field">
          <label class="field-label" for="tails-end">Температура окончания, °C</label>
          <input id="tails-end" class="input" type="number" min="0" max="150" step="0.1" value="98">
        </div>
        <div class="field">
          <label class="field-label" for="tails-open">Открыт, с</label>
          <input id="tails-open" class="input" type="number" min="0" step="0.1" value="1.0">
        </div>
        <div class="field">
          <label class="field-label" for="tails-close">Закрыт, с</label>
          <input id="tails-close" class="input" type="number" min="0" step="0.1" value="9.0">
        </div>
      </div>
    </section>

    <section class="section">
      <div class="btn-row">
        <button class="btn btn-primary" type="button" id="sel-save">Сохранить</button>
        <button class="btn btn-secondary" type="button" id="sel-next">След. этап</button>
      </div>
      <p class="hint mt-8">
        «След. этап» работает только при включённом отборе и запущенном процессе.
      </p>
    </section>
  `;

  try {
    const response = await fetch('/api/selection/config');
    if (response.ok) {
      const cfg = await response.json();
      if ($('#heads-timer')) $('#heads-timer').value = Math.round((cfg.heads_timer_sec || 0) / 60);
      if ($('#heads-open')) $('#heads-open').value = Number(cfg.heads_open_time_sec || 0).toFixed(1);
      if ($('#heads-close')) $('#heads-close').value = Number(cfg.heads_close_time_sec || 0).toFixed(1);
      if ($('#body-open')) $('#body-open').value = Number(cfg.body_open_time_sec || 0).toFixed(1);
      if ($('#body-close')) $('#body-close').value = Number(cfg.body_close_time_sec || 0).toFixed(1);
      if ($('#body-hyst')) $('#body-hyst').value = Number(cfg.body_hysteresis_c || 0).toFixed(2);
      if ($('#body-decr')) $('#body-decr').value = Math.round(Number(cfg.body_decrement_percent || 0));
      if ($('#body-min')) $('#body-min').value = Number(cfg.body_min_open_time_sec || 0).toFixed(1);
      if ($('#body-delay')) $('#body-delay').value = Math.round((cfg.body_temp_fix_delay_sec || 0) / 60);
      if ($('#tails-end')) $('#tails-end').value = Number(cfg.tails_temperature_end || 0).toFixed(1);
      if ($('#tails-open')) $('#tails-open').value = Number(cfg.tails_open_time_sec || 0).toFixed(1);
      if ($('#tails-close')) $('#tails-close').value = Number(cfg.tails_close_time_sec || 0).toFixed(1);
    }
  } catch (_) {}

  try {
    const response = await fetch('/api/alcohol');
    if (response.ok) {
      const abv = await response.json();
      if ($('#abv-volume')) $('#abv-volume').value = Math.round(Number(abv.volume_start_ml || 20000));
      if ($('#abv-percent')) $('#abv-percent').value = Number(abv.abv_start_percent || 40).toFixed(1);
    }
  } catch (_) {}

  $('#abv-save')?.addEventListener('click', async () => {
    try {
      const response = await postJson('/api/alcohol', {
        volume_ml: Number($('#abv-volume')?.value || 0),
        abv_percent: Number($('#abv-percent')?.value || 0)
      });
      if (!response.ok) throw new Error(String(response.status));
      toast('Заливка сохранена, расчёт остатка сброшен');
      pollSelection();
    } catch (_) {
      toast('Не удалось сохранить заливку');
    }
  });

  $('#sel-save')?.addEventListener('click', async () => {
    try {
      const response = await postJson('/api/selection/config', {
        heads_timer_sec: Number($('#heads-timer')?.value || 0) * 60,
        heads_open_time_sec: Number($('#heads-open')?.value || 0),
        heads_close_time_sec: Number($('#heads-close')?.value || 0),
        body_open_time_sec: Number($('#body-open')?.value || 0),
        body_close_time_sec: Number($('#body-close')?.value || 0),
        body_hysteresis_c: Number($('#body-hyst')?.value || 0),
        body_decrement_percent: Number($('#body-decr')?.value || 0),
        body_min_open_time_sec: Number($('#body-min')?.value || 0.1),
        body_temp_fix_delay_sec: Number($('#body-delay')?.value || 0) * 60,
        tails_temperature_end: Number($('#tails-end')?.value || 98),
        tails_open_time_sec: Number($('#tails-open')?.value || 0),
        tails_close_time_sec: Number($('#tails-close')?.value || 0)
      });
      if (!response.ok) throw new Error(String(response.status));
      toast('Параметры отбора сохранены');
    } catch (_) {
      toast('Не удалось сохранить параметры отбора');
    }
  });

  $('#sel-next')?.addEventListener('click', async () => {
    try {
      const response = await postJson('/api/selection/next', {});
      if (!response.ok) throw new Error(String(response.status));
      toast('Переход на следующий этап');
      pollSelection();
    } catch (_) {
      toast('Переход недоступен');
    }
  });
}

async function renderAutotune() {
  const app = $('#app');
  if (!app) return;

  app.innerHTML = `
    <section class="section">
      <div class="card">
        <div class="card-row">
          <div class="card-row-main">
            <div class="card-row-title">Статус</div>
            <div class="card-row-sub" id="autotune-status">Загрузка…</div>
          </div>
          <span class="card-row-value" id="autotune-values">Kp — / Ki — / Kd —</span>
        </div>
        <div class="field mt-16">
          <label class="field-label" for="autotune-target">Уставка куба, °C</label>
          <input id="autotune-target" class="input" type="number" min="20" max="120" step="0.1" value="80">
        </div>
        <div class="btn-row">
          <button class="btn btn-primary" type="button" id="autotune-start">Запустить</button>
          <button class="btn btn-secondary" type="button" id="autotune-stop">Остановить</button>
        </div>
        <p class="hint mt-8">
          Автотюн занимает 30–60 минут, требует заполненного куба и работающего
          охлаждения. При E-STOP или защите отменяется.
        </p>
      </div>
    </section>
  `;

  const refresh = async () => {
    try {
      const response = await api('/api/autotune');
      if (!response.ok) {
        $('#autotune-status').textContent = 'Нет связи';
        return;
      }
      const data = await response.json();
      const status = data.running ? 'Выполняется' : (data.done ? 'Готово' : 'Ожидание');
      $('#autotune-status').textContent = status;
      $('#autotune-values').textContent =
        `Kp ${Number(data.kp || 0).toFixed(3)} / Ki ${Number(data.ki || 0).toFixed(4)} / Kd ${Number(data.kd || 0).toFixed(3)}`;
    } catch (_) {}
  };

  $('#autotune-start')?.addEventListener('click', async () => {
    const target = Number($('#autotune-target')?.value || 80);
    try {
      const response = await postJson('/api/autotune', { action: 'start', target });
      if (!response.ok) throw new Error(String(response.status));
      toast('Автотюн запущен');
      refresh();
    } catch (_) { toast('Не удалось запустить автотюн'); }
  });

  $('#autotune-stop')?.addEventListener('click', async () => {
    try {
      const response = await postJson('/api/autotune', { action: 'stop' });
      if (!response.ok) throw new Error(String(response.status));
      toast('Автотюн остановлен');
      refresh();
    } catch (_) { toast('Не удалось остановить автотюн'); }
  });

  refresh();
  setInterval(() => {
    if (currentPage === 'autotune' && !document.hidden) refresh();
  }, 3000);
}

async function renderSensors() {
  const app = $('#app');
  if (!app) return;

  app.innerHTML = `
    <section class="section">
      <div class="section-title">Датчики DS18B20 (1-Wire)</div>
      <div id="ds18b20-list" class="card"><div class="empty">Загрузка…</div></div>
      <div class="section-title mt-8">Сводка</div>
      <div id="sensor-list" class="card"><div class="empty">Загрузка…</div></div>
      <div class="section-title mt-8">NTC на ADS1115</div>
      <div id="ntc-list" class="card"><div class="empty">Загрузка…</div></div>
      <p class="hint mt-8">
        Значения приходят из /api/env и /api/state, каналы NTC — из /api/ntc.
        Если датчик не установлен, его поля будут нулевыми или present:0.
      </p>
    </section>
  `;

  try {
    const [envResponse, stateResponse, ntcResponse, diagResponse, hwResponse] = await Promise.all([
      fetch('/api/env'), fetch('/api/state'), fetch('/api/ntc'),
      fetch('/api/diag/sensors'), fetch('/api/hardware')
    ]);
    const env = envResponse.ok ? await envResponse.json() : {};
    const st = stateResponse.ok ? await stateResponse.json() : {};
    const ntc = ntcResponse.ok ? await ntcResponse.json() : {};
    const sensors = diagResponse.ok ? await diagResponse.json() : [];
    const hwData = hwResponse.ok ? await hwResponse.json() : {};
    const baro = env.baro || {};
    const column = env.column || {};

    const ROLE_NAMES = { cube: 'Куб', column: 'Царга', jacket: 'Рубашка', tank: 'Бак', tsa: 'ТСА' };
    const rolesOf = (idx) => {
      const names = [];
      for (const [role, label] of Object.entries(ROLE_NAMES)) {
        if (Number(hwData.temp?.[role] ?? -1) === idx) names.push(`${label} (основной)`);
        else if (Number(hwData.temp_backup?.[role] ?? -1) === idx) names.push(`${label} (резерв)`);
      }
      return names.join(', ');
    };
    const dsList = $('#ds18b20-list');
    if (dsList) {
      if (!Array.isArray(sensors) || !sensors.length) {
        dsList.innerHTML = '<div class="empty">DS18B20 не найдены. Проверьте шину 1-Wire (GPIO4) и подтяжку 4,7 кОм.</div>';
      } else {
        dsList.innerHTML = sensors.map((s) => {
          const idx = Number(s.idx);
          const t = Number(s.temp);
          const temp = Number.isFinite(t) && t > -100 ? `${t.toFixed(1)} °C` : 'нет данных';
          const age = Number(s.age_ms);
          const ageText = Number.isFinite(age) && age >= 0 ? ` · обновлён ${(age / 1000).toFixed(1)} с назад` : '';
          const roles = rolesOf(idx);
          return `
            <div class="card-row">
              <div class="card-row-main">
                <div class="card-row-title">Датчик ${idx + 1} · ${escapeHtml(s.address || 'адрес неизвестен')}</div>
                <div class="card-row-sub">${roles || 'роль не назначена'}${ageText}</div>
              </div>
              <span class="card-row-value">${temp}</span>
            </div>`;
        }).join('');
      }
    }

    const rows = [
      ['Куб', Number(st.cube || 0).toFixed(1) + ' °C'],
      ['Пар / царга', Number(st.col || 0).toFixed(1) + ' °C'],
      ['Давление', Number(baro.hpa || 0).toFixed(1) + ' гПа'],
      ['Кипение', Number(baro.boiling_c || 0).toFixed(1) + ' °C'],
      ['Колонна', Number(column.kpa || 0).toFixed(2) + ' кПа'],
      ['Фракция', env.fraction || '—']
    ];

    const list = $('#sensor-list');
    list.innerHTML = rows.map(([label, value]) => `
      <div class="card-row">
        <span class="card-row-title">${label}</span>
        <span class="card-row-value">${value}</span>
      </div>
    `).join('');

    const ntcList = $('#ntc-list');
    if (ntcList) {
      const values = Array.isArray(ntc.c) ? ntc.c : [];
      const present = Array.isArray(ntc.present) ? ntc.present : [];
      const channels = Number(ntc.channels || values.length || 0);
      if (!channels) {
        ntcList.innerHTML = '<div class="empty">NTC не настроены</div>';
      } else {
        const ntcRows = [];
        for (let i = 0; i < channels; i++) {
          const value = values[i];
          const valid = value !== null && value !== undefined &&
                        Number.isFinite(Number(value));
          const label = `NTC ${i + 1}`;
          const valueText = valid ? Number(value).toFixed(1) + ' °C'
                                  : (present[i] ? 'нет данных' : '—');
          ntcRows.push(`
            <div class="card-row">
              <span class="card-row-title">${label}</span>
              <span class="card-row-value">${valueText}</span>
            </div>
          `);
        }
        ntcList.innerHTML = ntcRows.join('');
      }
    }
  } catch (_) {
    $('#sensor-list').innerHTML = '<div class="empty">НЕТ СВЯЗИ</div>';
    const dsList = $('#ds18b20-list');
    if (dsList) dsList.innerHTML = '<div class="empty">НЕТ СВЯЗИ</div>';
    const ntcList = $('#ntc-list');
    if (ntcList) ntcList.innerHTML = '<div class="empty">НЕТ СВЯЗИ</div>';
  }
}

async function renderActuators() {
  const app = $('#app');
  if (!app) return;

  app.innerHTML = `
    <section class="section">
      <div class="card">
        <div class="card-row">
          <div class="card-row-main">
            <div class="card-row-title">Сервисный режим</div>
            <div class="card-row-sub" id="service-status">Проверка…</div>
          </div>
          <button class="btn btn-secondary" type="button" id="service-toggle">Включить</button>
        </div>
      </div>
      <p class="hint">
        Прямые команды приводам выполняются только в сервисном режиме.
        Действия опасны: подтверждайте каждое.
      </p>
    </section>

    <section class="section">
      <div class="card">
        <div class="btn-row">
          <button class="btn btn-danger" type="button" data-act="heater_on">Нагрев 20 % / 5 с</button>
          <button class="btn btn-secondary" type="button" data-act="heater_off">Нагрев off</button>
        </div>
        <div class="btn-row mt-8">
          <button class="btn btn-secondary" type="button" data-act="valve_open">Клапан open</button>
          <button class="btn btn-secondary" type="button" data-act="valve_close">Клапан close</button>
        </div>
        <div class="btn-row mt-8">
          <button class="btn btn-secondary" type="button" data-act="pump_10">Насос 10 мл</button>
          <button class="btn btn-secondary" type="button" data-act="relay_on">Реле 0 on</button>
          <button class="btn btn-secondary" type="button" data-act="relay_off">Реле 0 off</button>
        </div>
      </div>
    </section>
  `;

  let service = false;

  const refresh = async () => {
    try {
      const response = await api('/api/diag/status');
      if (!response.ok) {
        $('#service-status').textContent = 'Нет связи';
        return;
      }
      const data = await response.json();
      service = !!data.service;
      $('#service-status').textContent = service ? 'Включён' : 'Выключен';
      $('#service-toggle').textContent = service ? 'Выключить' : 'Включить';
    } catch (_) {}
  };

  $('#service-toggle')?.addEventListener('click', async () => {
    try {
      const response = await postJson('/api/diag/service', { enabled: !service });
      if (!response.ok) throw new Error(String(response.status));
      service = !service;
      toast(service ? 'Сервисный режим включён' : 'Сервисный режим выключен');
      refresh();
    } catch (_) { toast('Не удалось переключить режим'); }
  });

  $$('[data-act]', app).forEach((button) => {
    button.addEventListener('click', async () => {
      if (!service) { toast('Сначала включите сервисный режим'); return; }
      const action = button.dataset.act;
      if (!window.confirm('Выполнить «' + button.textContent.trim() + '»?')) return;

      const commands = {
        heater_on: { actuator: 'heater', action: 'on', pct: 20, seconds: 5 },
        heater_off: { actuator: 'heater', action: 'off' },
        valve_open: { actuator: 'valve', action: 'open' },
        valve_close: { actuator: 'valve', action: 'close' },
        pump_10: { actuator: 'pump', action: 'dose', ml: 10, rate: 60 },
        relay_on: { actuator: 'relay', action: 'set', ch: 0, state: 1 },
        relay_off: { actuator: 'relay', action: 'set', ch: 0, state: 0 }
      };
      try {
        const response = await postJson('/api/diag/actuators', commands[action]);
        if (!response.ok) throw new Error(String(response.status));
        toast('Команда принята');
      } catch (_) { toast('Команда отклонена'); }
    });
  });

  refresh();
}

const HW_DEVICES = [
  ['pressure', 'Давление в колонне'],
  ['vacuum', 'Датчик вакуума'],
  ['level', 'Датчик уровня'],
  ['scale', 'Весы HX711'],
  ['reflux', 'Флегмовый клапан'],
  ['cooling', 'Насос охлаждения'],
  ['water_valve', 'Клапан воды'],
  ['vacuum_pump', 'Вакуумный насос'],
  ['stirrer', 'Мешалка'],
  ['doser', 'Дозатор'],
  ['valves', 'Клапаны фракций']
];

const HW_TEMP_ROLES = [
  ['cube', 'Куб'],
  ['column', 'Колонна'],
  ['jacket', 'Рубашка'],
  ['tank', 'Бак/брожение']
];

function hwSelect(id, label, value, count, sensors = []) {
  const byIdx = new Map((Array.isArray(sensors) ? sensors : []).map((s) => [Number(s.idx), s]));
  const options = ['<option value="-1">Нет</option>'];
  for (let i = 0; i < count; i++) {
    const s = byIdx.get(i);
    const addr = s && s.address ? ` · ${s.address}` : '';
    const t = Number(s && s.temp);
    const temp = Number.isFinite(t) && t > -100 ? ` · ${t.toFixed(1)} °C` : '';
    options.push(`<option value="${i}" ${i === value ? 'selected' : ''}>Датчик ${i + 1}${addr}${temp}</option>`);
  }
  return `<select class="input" id="${id}" aria-label="${label}">${options.join('')}</select>`;
}

async function renderHardware() {
  const app = $('#app');
  if (!app) return;
  app.innerHTML = '<div class="empty">Загрузка…</div>';

  try {
    const [hwResp, cfgResp, diagResp] = await Promise.all([
      api('/api/hardware'),
      api('/api/config'),
      api('/api/diag/sensors').catch(() => null),
    ]);
    if (!hwResp.ok) throw new Error(String(hwResp.status));
    const data = await hwResp.json();
    const cfg = cfgResp.ok ? await cfgResp.json().catch(() => ({})) : {};
    const sensors = diagResp && diagResp.ok ? await diagResp.json().catch(() => []) : [];
    hardwareProfile = data;
    const count = Number(data.onewire_count || 0);
    const tsaThr = Number(cfg.tsa_threshold_c ?? 55);

    const tempRows = HW_TEMP_ROLES.map(([role, label]) => {
      const primary = Number(data.temp?.[role] ?? -1);
      const backup = Number(data.temp_backup?.[role] ?? -1);
      const red = data.temp_redundancy?.[role] || {};
      const status = backup >= 0
        ? `<div class="hint">Резерв: ${red.active === 'backup' ? 'активен (основной отказал)' : 'готов'}${red.bias_valid ? `, поправка ${Number(red.bias).toFixed(2)}°C` : ''}</div>`
        : '';
      return `
      <div class="card">
        <div class="card-row-title">${label}</div>
        <div class="card-row">
          <span class="card-row-title">Основной</span>
          ${hwSelect(`hw-temp-${role}`, `${label} основной`, primary, count, sensors)}
        </div>
        <div class="card-row">
          <span class="card-row-title">Резервный</span>
          ${hwSelect(`hw-temp-backup-${role}`, `${label} резервный`, backup, count, sensors)}
        </div>
        ${status}
      </div>`;
    }).join('');

    const devRows = HW_DEVICES.map(([key, label]) => `
      <label class="card-row">
        <span class="card-row-title">${label}</span>
        <input type="checkbox" id="hw-dev-${key}" ${data.devices?.[key] ? 'checked' : ''}>
      </label>`).join('');

    const modeRows = (data.modes || []).map((mode) => `
      <div class="card-row">
        <span class="card-row-title">${mode.id}</span>
        <span class="card-row-value">${mode.ready ? 'готов' : (mode.reason || 'нет')}</span>
      </div>`).join('');

    app.innerHTML = `
            <section class="section">
        <div class="section-title">Датчики температуры</div>
        ${tempRows}
        <p class="hint">Основной — главный датчик роли. Резервный — используется при отказе основного, с автоматической поправкой при небольшом расхождении.</p>
      </section>
      <section class="section">
        <div class="section-title">Исполнительные устройства</div>
        <div class="card">${devRows}</div>
      </section>
      <section class="section">
        <div class="section-title">Готовность режимов</div>
        <div class="card">${modeRows}</div>
      </section>
            <section class="section">
        <div class="section-title">ТСА — защита от отсутствия охлаждения</div>
        <div class="card">
          <div class="card-row">
            <span class="card-row-title">Порог отключения нагрева, °C</span>
            <input class="input" id="hw-tsa-thr" type="number" min="30" max="120" step="0.5" value="${tsaThr}">
          </div>
          <p class="hint">Если ТСА включена в оборудовании и температура ТСА >= порога, нагрев отключается.</p>
        </div>
      </section>
      <button id="hw-save" class="btn btn-primary btn-block" type="button">Сохранить</button>
    `;

    $('#hw-save')?.addEventListener('click', async () => {
      const temp = {};
      const temp_backup = {};
      for (const [role] of HW_TEMP_ROLES) {
        const pVal = Number($(`#hw-temp-${role}`)?.value ?? -1);
        const bVal = Number($(`#hw-temp-backup-${role}`)?.value ?? -1);
        if (pVal >= 0 && bVal === pVal) {
          toast(`Роль ${role}: основной и резервный не могут быть одним датчиком`);
          return;
        }
        temp[role] = pVal;
        temp_backup[role] = bVal;
      }
      const devices = {};
      for (const [key] of HW_DEVICES) {
        devices[key] = !!$(`#hw-dev-${key}`)?.checked;
      }
      const tsaThrVal = Number($('#hw-tsa-thr')?.value ?? 55);
      try {
        const [saved, savedCfg] = await Promise.all([
          postJson('/api/hardware', { temp, temp_backup, devices }),
          postJson('/api/config', { tsa_threshold_c: tsaThrVal }),
        ]);
        if (!saved.ok) throw new Error(String(saved.status));
        if (!savedCfg.ok) throw new Error(String(savedCfg.status));
        toast('Оборудование сохранено');
        renderHardware();
      } catch (_) {
        toast('Не удалось сохранить');
      }
    });
  } catch (_) {
    app.innerHTML = '<div class="empty">НЕТ СВЯЗИ</div>';
  }
}

const HW_SENSOR_TILES = [
  { key: 'pressure', flag: 'pressure', label: 'Давление', unit: 'бар', digits: 2 },
  { key: 'vacuum', flag: 'vacuum', label: 'Вакуум', unit: 'мбар', digits: 0 },
  { key: 'flow', flag: 'flow', label: 'Поток', unit: 'л/мин', digits: 1 },
  { key: 'level', flag: 'level', label: 'Уровень', unit: '%', digits: 0 },
  { key: 'scaleMl', flag: 'scale', label: 'Вес', unit: 'мл', digits: 0 },
  { key: 'jacket', role: 'jacket', label: 'Рубашка', unit: '°C', digits: 1 },
  { key: 'tank', role: 'tank', label: 'Бак', unit: '°C', digits: 1 }
];

function sensorTileDefs() {
  if (!hardwareProfile) return [];
  const devices = hardwareProfile.devices || {};
  const temp = hardwareProfile.temp || {};
  return HW_SENSOR_TILES.filter((tile) => {
    if (tile.flag) return !!devices[tile.flag];
    if (tile.role) return Number(temp[tile.role]) >= 0;
    return false;
  });
}

async function loadHardwareProfile() {
  try {
    const response = await api('/api/hardware');
    if (!response.ok) return;
    hardwareProfile = await response.json();
    buildSensorTiles();
  } catch (_) {}
}

function buildSensorTiles() {
  const section = $('#sensor-section');
  const host = $('#sensor-tiles');
  if (!section || !host) return;
  const defs = sensorTileDefs();
  section.hidden = defs.length === 0;
  host.innerHTML = defs.map((tile) => `
    <div class="kpi">
      <div class="kpi-label">${tile.label}</div>
      <div class="kpi-value"><span data-sensor="${tile.key}">—</span><span class="kpi-unit">${tile.unit}</span></div>
    </div>`).join('');
  updateSensorTiles();
}

function updateSensorTiles() {
  for (const tile of sensorTileDefs()) {
    const node = document.querySelector(`[data-sensor="${tile.key}"]`);
    if (!node) continue;
    const value = Number(state[tile.key]);
    node.textContent = Number.isFinite(value) && value >= 0
      ? value.toFixed(tile.digits)
      : '—';
  }
}

async function renderHealth() {
  const app = $('#app');
  if (!app) return;

  app.innerHTML = `
    ${uxV3.healthMarkup()}
    <section class="section">
      <div class="section-title">Здоровье системы</div>
      <div id="health-list" class="card"><div class="empty">Загрузка…</div></div>
    </section>
    <section class="section">
      <div class="section-title">Хранилище (capability)</div>
      <div id="storage-status" class="card"><div class="empty">Загрузка…</div></div>
    </section>
    <section class="section">
      <div class="section-title">История HMI</div>
      <div id="hmi-history" class="card"><div class="empty">Нажмите «История HMI» в блоке хранилища</div></div>
    </section>
    <section class="section">
      <div class="section-title">Контуры / Watchdog</div>
      <div id="contours-list" class="card"><div class="empty">Загрузка…</div></div>
    </section>
    <section class="section">
      <div class="section-title">Алерты</div>
      <div class="card">
        <div class="card-row"><span class="card-row-title">Активные предупреждения</span><button id="alerts-ack" class="btn btn-small" type="button">Подтвердить</button></div>
        <div id="alerts-list"><div class="empty">Загрузка…</div></div>
      </div>
    </section>
    <section class="section">
      <div class="section-title">Отчёт прогона / рекомендации</div>
      <div id="run-report" class="card"><div class="empty">Загрузка…</div></div>
    </section>
  `;
  loadStorageStatus();

  try {
    const response = await api('/api/health');
    if (!response.ok) throw new Error(String(response.status));
    const data = await response.json();
    const rows = [
      ['Уровень', data.level || '—'],
      ['Причина', data.reason || '—'],
      ['Версия', data.version || '—'],
      ['Uptime', `${Math.floor(Number(data.uptime_s || 0) / 60)} мин`],
      ['Free heap', `${Math.round(Number(data.free_heap || 0) / 1024)} КБ`],
      ['Min heap', `${Math.round(Number(data.min_free_heap || 0) / 1024)} КБ`],
      ['PSRAM', `${Math.round(Number(data.free_psram || 0) / 1024)} КБ`],
      ['Wi-Fi RSSI', `${data.wifi_rssi || 0} dBm`],
      ['Локальная SD (legacy)', data.sd ? 'доступна' : 'отключена'],
      ['Датчики', String(data.sensors || 0)],
      ['Safety', data.safety ? 'ok' : 'ошибка'],
      ['E-STOP', data.estop ? 'активен' : 'нет']
    ];
    $('#health-list').innerHTML = rows.map(([label, value]) => `
      <div class="card-row">
        <span class="card-row-title">${label}</span>
        <span class="card-row-value">${value}</span>
      </div>
    `).join('');

    const c = data.contours || {};
    const volGuardState = c.vol_overflow ? 'overflow' : (c.vol_no_flow ? 'no flow' : (c.vol_guard ? 'active' : 'idle'));
    const eqState = c.eq_lock ? `active (ph ${c.eq_phase ?? '?'})` : 'idle';
    const crows = [
      ['HX711/весы', c.hx711 ? 'ok' : 'fault'],
      ['ZMPT', c.zmpt ? 'ok' : 'fault'],
      ['Давление', c.pressure ? 'ok' : 'fault'],
      ['Flood', c.flood ? 'active' : 'ok'],
      ['EQ_LOCK', eqState],
      ['Volume guard', volGuardState],
      ['MPC/нагрев', c.mpc ? 'active' : 'idle'],
      ['Fusion', c.fusion ? 'ok' : 'no data'],
    ];
    if (c.guard_reason) crows.push(['Причина', c.guard_reason]);
    $('#contours-list').innerHTML = crows.map(([label, value]) => `
      <div class="card-row"><span class="card-row-title">${label}</span><span class="card-row-value">${value}</span></div>
    `).join('');
  } catch (_) {
    $('#health-list').innerHTML = '<div class="empty">Ошибка загрузки</div>';
    $('#contours-list').innerHTML = '<div class="empty">Ошибка загрузки</div>';
  }

  async function loadAlerts() {
    try {
      const r = await fetch('/api/alerts');
      const d = await r.json();
      const items = d.items || [];
      if (!items.length) { $('#alerts-list').innerHTML = '<div class="empty">Нет алертов</div>'; return; }
      $('#alerts-list').innerHTML = items.map(a => `
        <div class="card-row">
          <div class="card-row-main">
            <div class="card-row-title">[${['INFO','WARN','CRIT'][a.sev]||a.sev}] ${a.code||''}</div>
            <div class="card-row-sub">${a.msg||''}</div>
          </div>
          <span class="card-row-value">${a.ack?'ack':'new'}</span>
        </div>
      `).join('');
    } catch (_) { $('#alerts-list').innerHTML = '<div class="empty">Ошибка загрузки</div>'; }
  }
  $('#alerts-ack')?.addEventListener('click', async () => {
    try { await postJson('/api/alerts/ack', {}); toast('Алерты подтверждены'); loadAlerts(); } catch (_) { toast('Ошибка'); }
  });
  loadAlerts();

  try {
    const r = await fetch('/api/run/report');
    const d = await r.json();
    const rows = [
      ['Качество', `${Number(d.quality||0).toFixed(1)} / 100`],
      ['Предупреждения', String(d.warnings||0)],
      ['Алкоголь (оценка)', `${Number(d.alcohol_ml||0).toFixed(1)} мл`],
      ['Потери (оценка)', `${Number(d.loss_pct||0).toFixed(2)} %`],
      ['Рекомендация', d.recommendation || '—'],
    ];
    $('#run-report').innerHTML = rows.map(([label,value]) => `
      <div class="card-row"><span class="card-row-title">${label}</span><span class="card-row-value">${value}</span></div>
    `).join('');
  } catch (_) {
    $('#run-report').innerHTML = '<div class="empty">Нет данных отчёта</div>';
  }

  uxV3.bindHealth();
}

async function renderNetwork() {
  const app = $('#app');
  if (!app) return;

  const labels = {
    off: 'выключен',
    connecting: 'подключение…',
    connected: 'подключено',
    provisioning: 'точка доступа настройки',
    'fallback-ap': 'точка доступа (сеть недоступна)'
  };

  app.innerHTML = `
    <div id="network-setup-hint" class="banner banner-info hidden" role="status"></div>

    <section class="section">
      <div class="card">
        <div class="card-row">
          <div class="card-row-main">
            <div class="card-row-title">Wi-Fi</div>
            <div class="card-row-sub" id="wifi-status">Загрузка…</div>
            <div class="card-row-sub" id="wifi-rssi">RSSI: —</div>
          </div>
        </div>
      </div>
    </section>

    <section class="section">
      <div class="section-title">Сканирование сетей</div>
      <div class="card">
        <button id="wifi-scan" class="btn btn-secondary btn-block" type="button">Сканировать сети</button>
        <div id="wifi-networks" class="mt-8"><div class="hint">Список сетей появится после сканирования.</div></div>
      </div>
    </section>

    <section class="section">
      <div class="section-title">Подключить Wi-Fi</div>
      <form id="wifi-form" class="card">
        <div class="field">
          <label class="field-label" for="wifi-ssid">SSID (2.4 ГГц)</label>
          <input id="wifi-ssid" class="input" type="text" maxlength="31" autocomplete="off">
        </div>
        <div class="field">
          <label class="field-label" for="wifi-pass">Пароль</label>
          <input id="wifi-pass" class="input" type="password" maxlength="63" autocomplete="off">
        </div>
        <button class="btn btn-primary btn-block" type="submit">Подключиться</button>
      </form>
      <button id="wifi-forget" class="btn btn-secondary btn-block mt-8" type="button">Забыть Wi-Fi и открыть настройку</button>
      <p class="hint mt-8">
        Креденшелы применяются сразу, без перезагрузки. MQTT, Telegram и
        статический IP настраиваются отдельно; этот экран меняет только Wi-Fi STA.
      </p>
    </section>
  `;

  updateSetupHints();

  const setStatus = (data) => {
    const node = $('#wifi-status');
    if (!node) return;
    const state = labels[data.state] || data.state || '—';
    const ssid = data.ssid ? ` · ${data.ssid}` : '';
    const ip = data.connected ? ` · ${data.ip || ''}` : '';
    node.textContent = `${state}${ssid}${ip}`;
  };

  const showNetworks = (data, emptyText) => {
    const list = $('#wifi-networks');
    if (!list) return;
    list.textContent = '';
    if (!emptyText && data.error) emptyText = `Ошибка сканирования: ${data.error}`;
    const nets = (Array.isArray(data.networks) ? data.networks : [])
      .slice()
      .sort((a, b) => Number(b.rssi || 0) - Number(a.rssi || 0));
    if (!nets.length) {
      const hint = document.createElement('div');
      hint.className = 'hint';
      hint.textContent = emptyText || 'Сети не найдены';
      list.appendChild(hint);
      return;
    }
    nets.forEach((net) => {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = 'btn btn-secondary btn-block wifi-network';
      btn.dataset.ssid = net.ssid || '';
      const auth = Number(net.auth) === 0 ? 'открытая' : 'защищённая';
      btn.textContent = `${net.ssid || '[скрытая]'} · ${net.rssi} dBm · к${net.channel} · ${auth}`;
      btn.addEventListener('click', () => {
        const field = $('#wifi-ssid');
        if (field) field.value = net.ssid || '';
        toast('SSID подставлен');
      });
      list.appendChild(btn);
    });
  };

  try {
    const response = await api('/api/wifi/status');
    if (response.ok) setStatus(await response.json());
    else setStatus({ state: 'недоступен' });
  } catch (_) {
    setStatus({ state: 'недоступен' });
  }

  try {
    const response = await api('/api/health');
    const data = await response.json();
    const node = $('#wifi-rssi');
    if (node) node.textContent = `RSSI: ${data.wifi_rssi || 0} dBm`;
  } catch (_) {
    const node = $('#wifi-rssi');
    if (node) node.textContent = 'RSSI: нет данных';
  }

  $('#wifi-scan')?.addEventListener('click', async () => {
    const button = $('#wifi-scan');
    button.disabled = true;
    button.textContent = 'Сканирование…';
    showNetworks({ networks: [] }, 'Поиск сетей…');
    try {
      const started = await api('/api/wifi/scan', { method: 'POST' });
      if (!started.ok) {
        const err = await started.json().catch(() => ({}));
        throw new Error(err.error || `HTTP ${started.status}`);
      }
      let done = false;
      for (let i = 0; i < 12; i++) {
        await new Promise((resolve) => setTimeout(resolve, 800));
        const response = await api('/api/wifi/scan');
        if (!response.ok) throw new Error(`HTTP ${response.status}`);
        const data = await response.json();
        if (!data.scanning) {
          showNetworks(data);
          done = true;
          break;
        }
      }
      if (!done) showNetworks({ networks: [] }, 'Сканирование дольше ожидания — попробуйте ещё раз');
    } catch (err) {
      showNetworks({ networks: [] }, `Ошибка сканирования: ${err.message}`);
      toast('Не удалось просканировать Wi-Fi');
    } finally {
      button.disabled = false;
      button.textContent = 'Сканировать сети';
    }
  });

  $('#wifi-form')?.addEventListener('submit', async (event) => {
    event.preventDefault();
    const ssid = ($('#wifi-ssid')?.value || '').trim();
    const pass = $('#wifi-pass')?.value || '';
    if (!ssid) { toast('Укажите SSID'); return; }
    if (pass && pass.length < 8) { toast('Пароль WPA2 должен быть не короче 8 символов'); return; }
    try {
      const response = await postJson('/api/wifi', { ssid, pass });
      const data = await response.json().catch(() => ({}));
      if (!response.ok) throw new Error(data.error || `HTTP ${response.status}`);
      setStatus({ state: data.state || 'connecting', ssid, connected: false });
      toast('Wi-Fi применён, подключение…');
    } catch (err) {
      toast(`Не удалось изменить Wi-Fi: ${err.message}`);
    }
  });

  $('#wifi-forget')?.addEventListener('click', async () => {
    if (!window.confirm('Стереть Wi-Fi и перезагрузить плату в режим Autopilot-setup? Процесс должен быть остановлен.')) return;
    try {
      const response = await postJson('/api/wifi/forget', {});
      const data = await response.json().catch(() => ({}));
      if (!response.ok) {
        const reason = data.error === 'process_running' ? 'процесс запущен, остановите его' : (data.error || `HTTP ${response.status}`);
        throw new Error(reason);
      }
      toast('Плата перезагружается в режим Autopilot-setup');
    } catch (err) {
      toast(`Не удалось сбросить Wi-Fi: ${err.message}`);
    }
  });
}

async function renderOta() {
  const app = $('#app');
  if (!app) return;

  app.innerHTML = `
    <section class="section">
      <div class="card">
        <div class="card-row">
          <div class="card-row-main">
            <div class="card-row-title">Текущая прошивка</div>
            <div class="card-row-sub" id="ota-status">Загрузка…</div>
          </div>
        </div>
      </div>
    </section>

    <section class="section">
      <div class="section-title">Обновление по URL</div>
      <form id="ota-form" class="card">
        <div class="field">
          <label class="field-label" for="ota-url">HTTPS-ссылка на .bin</label>
          <input id="ota-url" class="input" type="url" placeholder="https://example.com/autopilot_v2.bin">
        </div>
        <button class="btn btn-primary btn-block" type="submit">Проверить и обновить</button>
        <p class="hint mt-8">
          Нужен HTTPS с валидным сертификатом. После перезагрузки прошивка
          проходит самодиагностику; при ошибке загрузчик откатится.
        </p>
      </form>
    </section>
  `;

  try {
    const response = await fetch('/api/ota');
    const data = await response.json();
    $('#ota-status').textContent = data.version ? `Версия ${data.version}` : JSON.stringify(data);
  } catch (_) {
    $('#ota-status').textContent = 'Нет данных';
  }

  $('#ota-form')?.addEventListener('submit', async (event) => {
    event.preventDefault();
    const url = ($('#ota-url')?.value || '').trim();
    if (!url) { toast('Укажите URL'); return; }
    if (!window.confirm('Запустить обновление прошивки?')) return;
    try {
      const response = await postJson('/api/ota/url', { url });
      if (!response.ok) throw new Error(String(response.status));
      toast('Обновление запущено');
    } catch (_) { toast('Не удалось запустить обновление'); }
  });
}

function renderApi() {
  const app = $('#app');
  if (!app) return;

  app.innerHTML = `
    <section class="section">
      <div class="section-title">Приложение</div>
      <div class="card">
        <div class="card-row">
          <div class="card-row-main">
            <div class="card-row-title">Установить на телефон</div>
            <div class="card-row-sub" id="install-hint">HTTPS и доверенный сертификат</div>
          </div>
          <button class="btn btn-secondary" type="button" id="install-settings">Установить</button>
        </div>
        <div class="card-row">
          <div class="card-row-main">
            <div class="card-row-title">Версия интерфейса</div>
            <div class="card-row-sub mono" id="app-version">${APP_VERSION}</div>
          </div>
          <span class="card-row-value" id="fw-version">—</span>
        </div>
      </div>
    </section>
  `;

  $('#install-settings')?.addEventListener('click', promptInstall);

  loadFirmwareVersion();
  updateInstallHint();
}

async function renderLang() {
  const app = $('#app');
  if (!app) return;

  app.innerHTML = `
    <section class="section">
      <div class="card">
        <div class="field">
          <span class="field-label">Язык интерфейса устройства</span>
          <div class="segmented" id="lang-seg">
            <button type="button" data-lang="ru" class="active">Русский</button>
            <button type="button" data-lang="en">English</button>
          </div>
        </div>
        <p class="hint">Язык меняет экран устройства; веб-интерфейс пока русскоязычный.</p>
      </div>
    </section>
  `;

  try {
    const response = await api('/api/i18n');
    if (response.ok) {
      const data = await response.json();
      $$('#lang-seg button').forEach((button) => {
        button.classList.toggle('active', button.dataset.lang === data.lang);
      });
    }
  } catch (_) {}

  $$('#lang-seg button').forEach((button) => {
    button.addEventListener('click', async () => {
      try {
        const response = await postJson('/api/i18n', { lang: button.dataset.lang });
        if (!response.ok) throw new Error(String(response.status));
        $$('#lang-seg button').forEach((b) => b.classList.remove('active'));
        button.classList.add('active');
        toast('Язык сохранён');
      } catch (_) { toast('Не удалось изменить язык'); }
    });
  });
}

async function renderAbout() {
  const app = $('#app');
  if (!app) return;

  app.innerHTML = `
    <section class="section">
      <div class="card">
        <div class="card-row"><span class="card-row-title">Устройство</span><span class="card-row-value">Autopilot</span></div>
        <div class="card-row"><span class="card-row-title">Платформа</span><span class="card-row-value">ESP32-S3</span></div>
        <div class="card-row"><span class="card-row-title">Прошивка</span><span class="card-row-value" id="about-version">—</span></div>
        <div class="card-row"><span class="card-row-title">Uptime</span><span class="card-row-value" id="about-uptime">—</span></div>
        <div class="card-row"><span class="card-row-title">Free heap</span><span class="card-row-value" id="about-heap">—</span></div>
        <div class="card-row"><span class="card-row-title">Интерфейс</span><span class="card-row-value mono">${APP_VERSION}</span></div>
      </div>
      <p class="hint mt-8">ESP-IDF 5.3.2 · LVGL 8.3 · PWA</p>
    </section>
  `;

  try {
    const response = await api('/api/health');
    const data = await response.json();
    $('#about-version').textContent = data.version || '—';
    $('#about-uptime').textContent = `${Math.floor(Number(data.uptime_s || 0) / 60)} мин`;
    $('#about-heap').textContent = `${Math.round(Number(data.free_heap || 0) / 1024)} КБ`;
  } catch (_) {}
}

function bindSegmented(selector) {
  const segmented = $(selector);
  if (!segmented) return;
  segmented.addEventListener('click', (event) => {
    const button = event.target.closest('button');
    if (!button) return;
    $$('button', segmented).forEach((b) => b.classList.remove('active'));
    button.classList.add('active');
  });
}

async function loadControlSettings() {
  try {
    const response = await api('/api/control');
    if (!response.ok) return;
    const data = await response.json();

    const setActive = (selector, value) => {
      $$(selector + ' button').forEach((button) => {
        button.classList.toggle('active', Number(button.dataset.val) === Number(value));
      });
    };
    setActive('#ctrl-seg', data.ctrl_mode);
    setActive('#out-seg', data.out_dev);
    setActive('#reg-seg', data.regulator);
    if ($('#reg-baud')) $('#reg-baud').value = data.reg_baud || 9600;
    if ($('#reg-gpio')) $('#reg-gpio').value = Number.isFinite(Number(data.reg_gpio)) ? data.reg_gpio : -1;
    if ($('#reg-freq')) $('#reg-freq').value = data.reg_freq || data.pwm_freq_hz || 1000;
    if ($('#reg-res')) $('#reg-res').value = data.reg_resolution || data.pwm_resolution || 10;
    if ($('#reg-inv')) $('#reg-inv').checked = !!data.reg_inverted;
    if (Number(data.regulator) === 5 && $('#reg-inv')) {
      $('#reg-inv').checked = false;
      $('#reg-inv').disabled = true;
    } else if ($('#reg-inv')) {
      $('#reg-inv').disabled = false;
    }
    if ($('#analog-range')) $('#analog-range').value = data.analog_range ?? 0;
    if ($('#analog-min')) $('#analog-min').value = data.analog_min_pct ?? 0;
    if ($('#analog-max')) $('#analog-max').value = data.analog_max_pct ?? 100;
    if ($('#ssvr-sqrt')) $('#ssvr-sqrt').checked = !!data.ssvr_power_sqrt;
    if ($('#ad-pid')) $('#ad-pid').checked = !!data.adaptive_pid;
    const regStatus = $('#reg-status');
    if (regStatus) {
      if (data.regulator === 0) {
        regStatus.textContent = 'Выход: внутренний DAC.';
      } else {
        regStatus.textContent =
          `Тип: ${data.regulator_name || '?'} · ${data.regulator_ready ? 'готов' : 'НЕ ГОТОВ'}` +
          ` · GPIO ${data.regulator_gpio ?? '—'}` +
          (data.pwm_freq_hz ? ` · ${data.pwm_freq_hz} Гц` : '') +
          (data.pwm_resolution ? ` · ${data.pwm_resolution} бит` : '') +
          ` · ${data.pwm_inverted ? 'активный низкий' : 'активный высокий'}` +
          (data.regulator_error ? ` · ${data.regulator_error}` : '');
      }
    }

    if ($('#rate')) $('#rate').value = Number(data.rate_mlmin || 0).toFixed(1);
    if ($('#hys')) $('#hys').value = Number(data.hys || 0).toFixed(1);
    if ($('#steps')) $('#steps').value = String(data.steps_per_ml || 1);
  } catch (_) {
    toast('Настройки регулирования недоступны');
  }
}

async function loadFirmwareVersion() {
  try {
    const response = await api('/api/health');
    if (!response.ok) return;
    const data = await response.json();
    const el = $('#fw-version');
    if (el && data.version) el.textContent = 'FW ' + data.version;
  } catch (_) {}
}

function updateInstallHint() {
  const hint = $('#install-hint');
  if (!hint) return;
  if (window.matchMedia('(display-mode: standalone)').matches) {
    hint.textContent = 'Уже установлено';
  } else if (location.protocol !== 'https:' && location.hostname !== 'localhost') {
    hint.textContent = 'Нужен HTTPS: откройте https://autopilot.local';
  } else if (deferredPrompt) {
    hint.textContent = 'Готово к установке';
  } else {
    hint.textContent = 'Chrome: меню → Установить; Safari: Поделиться → На экран «Домой»';
  }
}

function promptInstall() {
  if (!deferredPrompt) {
    toast('Установка недоступна: откройте по HTTPS или добавьте вручную');
    return;
  }
  deferredPrompt.prompt();
  deferredPrompt.userChoice.finally(() => {
    deferredPrompt = null;
    updateInstallHint();
  });
}

// ------------------------------------------------------------------
// Журнал
// ------------------------------------------------------------------
const LOG_LEVELS = [
  ['all', 'Все'],
  ['emergency', 'Аварии'],
  ['error', 'Ошибки'],
  ['warning', 'Предупреждения'],
  ['info', 'Инфо']
];

async function renderLog() {
  const app = $('#app');
  if (!app) return;

  app.innerHTML = `
    <section class="section">
      <div class="row">
        <div class="section-title">Последние события</div>
        <div class="btn-row log-actions">
          <button class="btn btn-secondary" type="button" id="log-refresh">Обновить</button>
          <button class="btn btn-secondary" type="button" id="log-export">Экспорт</button>
        </div>
      </div>
      <div class="log-filter" role="group" aria-label="Фильтр по уровню">
        ${LOG_LEVELS.map(([id, label]) => `
          <button type="button" data-log-filter="${id}"
                  class="${id === logFilter ? 'active' : ''}"
                  aria-pressed="${id === logFilter ? 'true' : 'false'}">${label}</button>
        `).join('')}
      </div>
      <p id="log-count" class="hint"></p>
      <div id="log-list" class="log-list">
        <div class="empty">Загрузка…</div>
      </div>
    </section>
  `;

  $('#log-refresh')?.addEventListener('click', loadLog);
  $('#log-export')?.addEventListener('click', () => {
    ux.exportEvents(ux.filterEvents(logEvents, logFilter));
  });

  $$('#log-filter [data-log-filter]').forEach((button) => {
    button.addEventListener('click', () => {
      logFilter = button.dataset.logFilter;
      $$('#log-filter [data-log-filter]').forEach((item) => {
        const active = item.dataset.logFilter === logFilter;
        item.classList.toggle('active', active);
        item.setAttribute('aria-pressed', active ? 'true' : 'false');
      });
      renderLogRows();
    });
  });

  loadLog();
}

async function loadLog() {
  const list = $('#log-list');
  if (!list) return;
  list.innerHTML = '<div class="empty">Загрузка…</div>';

  try {
    const response = await api('/api/events?limit=50');
    if (!response.ok) {
      list.innerHTML = '<div class="empty">Ошибка ' + response.status + '</div>';
      return;
    }
    const events = await response.json();
    logEvents = Array.isArray(events) ? events.slice().reverse() : [];
    renderLogRows();
  } catch (_) {
    logEvents = [];
    list.innerHTML = '<div class="empty">НЕТ СВЯЗИ.</div>';
  }
}

function renderLogRows() {
  const list = $('#log-list');
  if (!list) return;

  const filtered = ux.filterEvents(logEvents, logFilter);
  const count = $('#log-count');
  if (count) {
    count.textContent = logEvents.length
      ? `Показано ${filtered.length} из ${logEvents.length}`
      : '';
  }

  if (filtered.length === 0) {
    list.innerHTML = logEvents.length
      ? '<div class="empty">Нет событий выбранного уровня</div>'
      : '<div class="empty">Событий нет</div>';
    return;
  }

  list.textContent = '';
  filtered.forEach((event) => {
    const row = document.createElement('div');
    row.className = 'log-row';

    const message = document.createElement('div');
    message.className = 'log-msg';

    const typeName = ux.eventLevel(event);
    const type = document.createElement('span');
    type.className = 'log-type ' + typeName;
    type.textContent = typeName;
    message.appendChild(type);

    const text = document.createElement('span');
    text.textContent = event.msg || '';
    message.appendChild(text);
    row.appendChild(message);

    const when = event.ts ? new Date(event.ts * 1000).toLocaleString('ru-RU') : '';

    if (event.ts) {
      const time = document.createElement('div');
      time.className = 'log-time';
      time.textContent = when;
      row.appendChild(time);
    }

    list.appendChild(row);

    const copyText = `${when} ${typeName} ${event.msg || ''}`.trim();
    attachSwipeAction(row, {
      label: 'Копировать',
      danger: false,
      removeOnAction: false,
      onAction: async () => {
        try {
          await navigator.clipboard.writeText(copyText);
          haptic('light');
          toast('Событие скопировано');
          return true;
        } catch (_) {
          haptic('error');
          toast('Буфер обмена недоступен');
          return false;
        }
      }
    });
  });
}

// ------------------------------------------------------------------
// Установка PWA
// ------------------------------------------------------------------
window.addEventListener('beforeinstallprompt', (event) => {
  event.preventDefault();
  deferredPrompt = event;
  const button = $('#install-btn');
  if (button) {
    button.hidden = false;
    button.classList.remove('hidden');
  }
  updateInstallHint();
});

window.addEventListener('appinstalled', () => {
  deferredPrompt = null;
  const button = $('#install-btn');
  if (button) {
    button.hidden = true;
    button.classList.add('hidden');
  }
  updateInstallHint();
  toast('Приложение установлено');
});

// ------------------------------------------------------------------
// Инициализация
// ------------------------------------------------------------------
async function init() {
  loadTempHistory();
  ux.init({ toast, modeTitle, onSimulator: setSimulator });
  uxV3.init({
    state,
    api,
    postJson,
    toast,
    modeTitle,
    escapeHtml,
    volumeMl,
    stageName: (index) => STAGE_NAMES[index] || '—',
    runAction,
    showPage,
    pollState,
    ux
  });
  deviceSettings.init({
    api,
    postJson,
    toast,
    escapeHtml,
    editParam: openParamEditor,
    onSaved: () => { loadHardwareProfile(); }
  });
  window.addEventListener('pagehide', saveTempHistory);
  document.addEventListener('visibilitychange', () => {
    if (document.hidden) saveTempHistory();
  });

  $('#install-btn')?.addEventListener('click', promptInstall);

  window.addEventListener('popstate', router);

  document.addEventListener('click', (event) => {
    const tabLink = event.target.closest('[data-tab]');
    if (tabLink) {
      event.preventDefault();
      showGroup(tabLink.dataset.tab);
      return;
    }

    const pageLink = event.target.closest('[data-page-link]');
    if (pageLink) {
      event.preventDefault();
      showPage(pageLink.dataset.pageLink);
      return;
    }

    const setupAction = event.target.closest('[data-setup-action]');
    if (setupAction) {
      showPage('network');
      return;
    }

    const button = event.target.closest('[data-action]');
    if (button) runAction(button.dataset.action);
  });

  window.addEventListener('online', () => { setStatus(true); connectWS(); });
  window.addEventListener('offline', () => setStatus(false));

  window.addEventListener('resize', () => {
    if (currentPage === 'dashboard') initChart();
  });

  if ('serviceWorker' in navigator) {
    window.addEventListener('load', () => {
      // Регистрируем после первой отрисовки: precache не должен соревноваться
      // с загрузкой оболочки и первыми запросами /api/*.
      setTimeout(() => {
        navigator.serviceWorker.register('/sw.js').catch(() => {});
      }, 2000);
    });
  }

  await detectSetupMode();
  ux.setSetupMode(setupMode);

  router();
  connectWS();
  pollState();
  pollSelection();
  loadParamDefs();
  loadStorageStatus();
  // WebSocket delivers 1 Hz live state. REST only reconciles state when the
  // stream is unavailable; parameter definitions reload on process changes.
  setInterval(pollState, 4000);
  setInterval(monitorWS, 2000);
  setInterval(pollSelection, 1000);
  setInterval(loadStorageStatus, 60000);

  window.addEventListener('session-restore', () => showPage('dashboard'));

  initTabSwipe({
    getGroup: currentGroup,
    onSwitch: (group) => showGroup(group)
  });

  initEdgeBack({
    onBack: () => {
      if (currentPage.startsWith('group:')) {
        showPage('dashboard');
      } else if (history.length > 1) {
        history.back();
      } else {
        showPage('dashboard');
      }
    }
  });

  initPullToRefresh({
    enabled: () => currentPage === 'dashboard',
    onRefresh: () => pollState()
  });

  // Обновляем производные значения (объём, фракция) на открытой странице.
  setInterval(() => {
    if (document.hidden) return;
    if (currentPage === 'fraction') updateFractionsLive();
    else renderLiveValues();
  }, 1000);
}

document.addEventListener('DOMContentLoaded', init);
