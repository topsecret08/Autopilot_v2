// Automatika PWA — слой удобства (UX).
//
// Здесь живёт всё, что не относится к телеметрии и командам устройства:
// мастер первого запуска, подтверждения опасных действий, звук и уведомления
// браузера, тема, режим наблюдателя, симулятор, история прогонов и экспорт
// журнала. Модуль намеренно не импортирует app.js: обратные вызовы приходят
// через init(), чтобы не плодить циклические зависимости.
//
// Настройки хранятся в localStorage и переживают перезапуск PWA.

export const UX_KEYS = {
  theme: 'automatika.ux.theme',
  sound: 'automatika.ux.sound',
  notify: 'automatika.ux.notify',
  observer: 'automatika.ux.observer',
  sim: 'automatika.ux.sim',
  wizard: 'automatika.ux.wizard',
  history: 'automatika.ux.history'
};

const HISTORY_MAX = 50;

const settings = {
  theme: 'dark',
  sound: true,
  notify: true,
  observer: false,
  sim: false
};

const wizardSteps = [
  ['E-STOP подключён и проверен',
   'Кнопка должна физически разрывать силовую цепь, а не только сигнал.'],
  ['Датчики температуры на месте',
   'Куб и колонна видны в разделе «Датчики», показания не −127 °C.'],
  ['Уровень жидкости в норме',
   'Приёмная ёмкость пуста, датчик уровня (если есть) работает.'],
  ['API-ключ записан',
   'Без ключа управление недоступно: Система → API-ключ.'],
  ['Аппарат не останется без присмотра',
   'Работающий нагрев нельзя оставлять без человека.']
];

let toastFn = () => {};
let modeTitleFn = (id) => (id ? String(id) : '—');
let simHandler = null;

let confirmEls = null;
let confirmResolve = null;
let wizardEls = null;
let settingsEls = null;
let firstRunEl = null;
let audioCtx = null;
let tracking = null;
let runStart = null;
let setupMode = false;

// Блокировка прокрутки под модальными окнами. Проверяем все .temp-modal,
// потому что app.js открывает свои модалки (журнал температур, параметры)
// тем же классом и сам управляет body.modal-open.
function syncModalLock() {
  document.body.classList.toggle(
    'modal-open',
    !!document.querySelector('.temp-modal.open')
  );
}

// ------------------------------------------------------------------
// localStorage
// ------------------------------------------------------------------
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
  try {
    localStorage.setItem(key, JSON.stringify(value));
  } catch (_) { /* приватный режим */ }
}

export function loadSettings() {
  settings.theme = read(UX_KEYS.theme, 'dark') === 'light' ? 'light' : 'dark';
  settings.sound = read(UX_KEYS.sound, true) !== false;
  settings.notify = read(UX_KEYS.notify, true) !== false;
  settings.observer = read(UX_KEYS.observer, false) === true;
  settings.sim = read(UX_KEYS.sim, false) === true;
  return { ...settings };
}

export function getSettings() {
  return { ...settings };
}

export function setSetting(name, value) {
  if (!(name in settings)) return;
  settings[name] = value;
  write(UX_KEYS[name], value);
  if (name === 'theme') applyTheme();
  syncSettingsUi();
}

// ------------------------------------------------------------------
// Тема
// ------------------------------------------------------------------
export function applyTheme() {
  const root = document.documentElement;
  const light = settings.theme === 'light';
  root.dataset.theme = settings.theme;
  const meta = document.querySelector('meta[name="theme-color"]');
  if (meta) {
    meta.setAttribute('content', light ? '#f4f6f8' : '#070b11');
  }
  const scheme = document.querySelector('meta[name="color-scheme"]');
  if (scheme) scheme.setAttribute('content', light ? 'light' : 'dark');
  const btn = document.getElementById('ux-theme-btn');
  if (btn) {
    btn.textContent = light ? '☀' : '☾';
    btn.setAttribute('aria-label', light ? 'Включить тёмную тему' : 'Включить светлую тему');
    btn.title = light ? 'Тёмная тема' : 'Светлая тема';
  }
}

export function toggleTheme() {
  setSetting('theme', settings.theme === 'light' ? 'dark' : 'light');
  toastFn(settings.theme === 'light' ? 'Светлая тема' : 'Тёмная тема');
}

// ------------------------------------------------------------------
// Звук и уведомления
// ------------------------------------------------------------------
function audio() {
  if (audioCtx) return audioCtx;
  const Ctor = window.AudioContext || window.webkitAudioContext;
  if (!Ctor) return null;
  try { audioCtx = new Ctor(); } catch (_) { audioCtx = null; }
  return audioCtx;
}

// Браузеры разрешают звук только после жеста. Вызываем из init() на первом
// касании/клике, чтобы последующие сигналы старта и аварий не терялись.
export function primeAudio() {
  const ctx = audio();
  if (!ctx) return;
  try {
    if (ctx.state === 'suspended') ctx.resume();
    const osc = ctx.createOscillator();
    const gain = ctx.createGain();
    gain.gain.value = 0.0001;
    osc.connect(gain);
    gain.connect(ctx.destination);
    osc.start();
    osc.stop(ctx.currentTime + 0.01);
  } catch (_) { /* звук недоступен — не критично */ }
}

export function beep(freq = 880, duration = 180) {
  if (!settings.sound) return;
  const ctx = audio();
  if (!ctx) return;
  try {
    if (ctx.state === 'suspended') ctx.resume();
    const osc = ctx.createOscillator();
    const gain = ctx.createGain();
    osc.type = 'sine';
    osc.frequency.value = freq;
    osc.connect(gain);
    gain.connect(ctx.destination);
    const now = ctx.currentTime;
    const end = now + duration / 1000;
    gain.gain.setValueAtTime(0.0001, now);
    gain.gain.exponentialRampToValueAtTime(0.16, now + 0.015);
    gain.gain.exponentialRampToValueAtTime(0.0001, end);
    osc.start(now);
    osc.stop(end + 0.02);
  } catch (_) { /* браузер заблокировал автозвук */ }
}

export function notify(title, body, { critical = false } = {}) {
  if (!settings.notify) return;
  if (!('Notification' in window)) return;
  if (Notification.permission !== 'granted') return;
  try {
    const n = new Notification(title, {
      body,
      icon: '/icons/icon-192.png',
      tag: 'automatika-ux',
      requireInteraction: !!critical
    });
    n.onclick = () => { try { window.focus(); } catch (_) {} };
  } catch (_) { /* некоторые WebView запрещают Notification */ }
}

export async function requestNotifyPermission() {
  if (!('Notification' in window)) {
    toastFn('Браузер не поддерживает уведомления');
    return 'unsupported';
  }
  if (Notification.permission === 'granted') return 'granted';
  if (Notification.permission === 'denied') {
    toastFn('Уведомления запрещены в настройках браузера');
    return 'denied';
  }
  try {
    const result = await Notification.requestPermission();
    if (result === 'granted') {
      toastFn('Уведомления браузера включены');
      notify('Automatika', 'Уведомления работают');
    }
    return result;
  } catch (_) {
    return 'denied';
  }
}

// ------------------------------------------------------------------
// Подтверждение действий
// ------------------------------------------------------------------
function ensureConfirm() {
  if (confirmEls) return confirmEls;
  const modal = document.createElement('div');
  modal.id = 'ux-confirm';
  modal.className = 'temp-modal';
  modal.innerHTML = `
    <div class="temp-sheet ux-sheet" role="dialog" aria-modal="true"
         aria-labelledby="ux-confirm-title">
      <div class="temp-head">
        <div>
          <div class="temp-title" id="ux-confirm-title">Подтвердите действие</div>
          <div class="temp-sub" id="ux-confirm-text"></div>
        </div>
      </div>
      <div class="btn-row mt-8">
        <button class="btn btn-secondary" type="button" id="ux-confirm-cancel">Отмена</button>
        <button class="btn btn-primary" type="button" id="ux-confirm-ok">Подтвердить</button>
      </div>
    </div>
  `;
  document.body.appendChild(modal);

  confirmEls = {
    modal,
    title: modal.querySelector('#ux-confirm-title'),
    text: modal.querySelector('#ux-confirm-text'),
    ok: modal.querySelector('#ux-confirm-ok'),
    cancel: modal.querySelector('#ux-confirm-cancel')
  };

  const finish = (value) => {
    modal.classList.remove('open');
    syncModalLock();
    const resolve = confirmResolve;
    confirmResolve = null;
    if (resolve) resolve(value);
  };

  confirmEls.ok.addEventListener('click', () => finish(true));
  confirmEls.cancel.addEventListener('click', () => finish(false));
  modal.addEventListener('click', (event) => {
    if (event.target === modal) finish(false);
  });
  document.addEventListener('keydown', (event) => {
    if (event.key === 'Escape' && modal.classList.contains('open')) finish(false);
  });

  return confirmEls;
}

export function confirmAction(title, text, { okText = 'Подтвердить', danger = false } = {}) {
  const els = ensureConfirm();
  if (confirmResolve) {
    const previous = confirmResolve;
    confirmResolve = null;
    previous(false);
  }
  els.title.textContent = title;
  els.text.textContent = text || '';
  els.ok.textContent = okText;
  els.ok.className = 'btn ' + (danger ? 'btn-danger' : 'btn-primary');
  els.modal.classList.add('open');
  syncModalLock();
  setTimeout(() => els.ok.focus(), 0);
  return new Promise((resolve) => { confirmResolve = resolve; });
}

// ------------------------------------------------------------------
// Мастер первого запуска
// ------------------------------------------------------------------
export function wizardDone() {
  return read(UX_KEYS.wizard, false) === true;
}

export function setSetupMode(value) {
  setupMode = !!value;
  if (setupMode) {
    if (firstRunEl) firstRunEl.classList.add('hidden');
    closeWizard(false);
  } else if (firstRunEl && !wizardDone()) {
    firstRunEl.classList.remove('hidden');
  }
}

function markWizardDone() {
  write(UX_KEYS.wizard, true);
  if (firstRunEl) firstRunEl.classList.add('hidden');
}

function closeWizard(markDone) {
  if (!wizardEls) return;
  wizardEls.modal.classList.remove('open');
  syncModalLock();
  if (markDone) markWizardDone();
}

export function openWizard() {
  ensureWizard();
  wizardEls.modal.classList.add('open');
  syncModalLock();
  setTimeout(() => wizardEls.done.focus(), 0);
}

function ensureWizard() {
  if (wizardEls) return wizardEls;
  const modal = document.createElement('div');
  modal.id = 'ux-wizard';
  modal.className = 'temp-modal';
  modal.innerHTML = `
    <div class="temp-sheet ux-sheet" role="dialog" aria-modal="true"
         aria-labelledby="ux-wizard-title">
      <div class="temp-head">
        <div>
          <div class="temp-title" id="ux-wizard-title">Мастер первого запуска</div>
          <div class="temp-sub">Отметьте, что уже готово. Это памятка, а не блокировка.</div>
        </div>
        <button class="btn-icon" type="button" id="ux-wizard-close" aria-label="Закрыть">×</button>
      </div>
      <div class="ux-wizard-list">
        ${wizardSteps.map(([title, hint], index) => `
          <label>
            <input type="checkbox" id="ux-wizard-check-${index}">
            <span><strong>${title}</strong><br><span class="temp-sub">${hint}</span></span>
          </label>`).join('')}
      </div>
      <div class="btn-row mt-8">
        <button class="btn btn-secondary" type="button" id="ux-wizard-skip">Пропустить</button>
        <button class="btn btn-primary" type="button" id="ux-wizard-done">Готово</button>
      </div>
    </div>
  `;
  document.body.appendChild(modal);

  wizardEls = {
    modal,
    done: modal.querySelector('#ux-wizard-done'),
    skip: modal.querySelector('#ux-wizard-skip'),
    close: modal.querySelector('#ux-wizard-close')
  };

  wizardEls.done.addEventListener('click', () => {
    markWizardDone();
    closeWizard(false);
    beep(880, 140);
    toastFn('Мастер первого запуска завершён');
  });
  wizardEls.skip.addEventListener('click', () => closeWizard(true));
  wizardEls.close.addEventListener('click', () => closeWizard(true));
  modal.addEventListener('click', (event) => {
    if (event.target === modal) closeWizard(false);
  });
  document.addEventListener('keydown', (event) => {
    if (event.key === 'Escape' && modal.classList.contains('open')) closeWizard(true);
  });

  return wizardEls;
}

function ensureFirstRun() {
  if (firstRunEl) return firstRunEl;
  const app = document.getElementById('app');
  if (!app || !app.parentNode) return null;

  firstRunEl = document.createElement('div');
  firstRunEl.id = 'ux-firstrun';
  firstRunEl.className = 'ux-firstrun content hidden';
  firstRunEl.setAttribute('role', 'status');
  firstRunEl.innerHTML = `
    <span class="ux-firstrun-text">Первый запуск? Пройдите короткий мастер:
      E-STOP, датчики, уровень, API-ключ.</span>
    <span class="ux-firstrun-actions">
      <button class="btn btn-primary" type="button" id="ux-firstrun-open">Открыть мастер</button>
      <button class="btn btn-secondary" type="button" id="ux-firstrun-skip"
              aria-label="Скрыть памятку">×</button>
    </span>
  `;
  app.parentNode.insertBefore(firstRunEl, app);

  firstRunEl.querySelector('#ux-firstrun-open').addEventListener('click', openWizard);
  firstRunEl.querySelector('#ux-firstrun-skip').addEventListener('click', () => {
    markWizardDone();
  });

  if (!wizardDone() && !setupMode) firstRunEl.classList.remove('hidden');
  return firstRunEl;
}

// ------------------------------------------------------------------
// История прогонов
// ------------------------------------------------------------------
export function historyEntries() {
  const list = read(UX_KEYS.history, []);
  return Array.isArray(list) ? list : [];
}

export function historyAdd(entry) {
  const list = historyEntries();
  list.unshift(entry);
  write(UX_KEYS.history, list.slice(0, HISTORY_MAX));
  renderHistory();
}

export function historyClear() {
  write(UX_KEYS.history, []);
  renderHistory();
  toastFn('История прогонов очищена');
}

export function historyRemove(index) {
  const list = historyEntries();
  if (index < 0 || index >= list.length) return;
  list.splice(index, 1);
  write(UX_KEYS.history, list);
  renderHistory();
}

function formatDate(iso) {
  try {
    return new Date(iso).toLocaleString('ru-RU', {
      day: '2-digit', month: '2-digit', year: 'numeric',
      hour: '2-digit', minute: '2-digit'
    });
  } catch (_) {
    return String(iso || '');
  }
}

function formatDuration(seconds) {
  const total = Math.max(0, Math.round(Number(seconds) || 0));
  const hours = Math.floor(total / 3600);
  const minutes = Math.floor((total % 3600) / 60);
  if (hours) return hours + ' ч ' + String(minutes).padStart(2, '0') + ' мин';
  if (minutes) return minutes + ' мин';
  return total + ' с';
}

function renderHistory() {
  if (!settingsEls) return;
  const list = settingsEls.history;
  const entries = historyEntries();
  if (!entries.length) {
    list.innerHTML = '<div class="empty">Пока нет записей.</div>';
    return;
  }
  list.textContent = '';
  entries.forEach((entry, index) => {
    const row = document.createElement('div');
    row.className = 'ux-history-row';

    const main = document.createElement('div');
    main.className = 'ux-history-main';

    const title = document.createElement('strong');
    title.textContent = formatDate(entry.date);

    const meta = document.createElement('span');
    meta.textContent = modeTitleFn(entry.mode)
      + ' · ' + formatDuration(entry.duration)
      + ' · собрано ' + Math.max(0, Math.round(Number(entry.volume) || 0)) + ' мл';

    main.appendChild(title);
    main.appendChild(meta);

    const remove = document.createElement('button');
    remove.type = 'button';
    remove.className = 'btn-icon ux-history-remove';
    remove.textContent = '×';
    remove.setAttribute('aria-label', 'Удалить запись истории');
    remove.addEventListener('click', () => historyRemove(index));

    row.appendChild(main);
    row.appendChild(remove);
    list.appendChild(row);
  });
}

function historyCsv() {
  const entries = historyEntries();
  if (!entries.length) {
    toastFn('История пуста');
    return;
  }
  const rows = [['Дата', 'Режим', 'Длительность, с', 'Собрано, мл']];
  entries.forEach((entry) => {
    rows.push([
      formatDate(entry.date),
      modeTitleFn(entry.mode),
      Math.max(0, Math.round(Number(entry.duration) || 0)),
      Math.max(0, Math.round(Number(entry.volume) || 0))
    ]);
  });
  downloadText('automatika-history.csv', rows.map((row) => row.join(';')).join('\n'),
               'text/csv;charset=utf-8');
  toastFn('История экспортирована');
}

// ------------------------------------------------------------------
// Журнал событий
// ------------------------------------------------------------------
export function eventLevel(event) {
  if (!event) return 'info';
  if (event.type === 3) return 'emergency';
  if (event.type === 2) return 'error';
  if (event.type === 1) return 'warning';
  return 'info';
}

export function filterEvents(events, level) {
  if (!Array.isArray(events)) return [];
  if (!level || level === 'all') return events;
  return events.filter((event) => eventLevel(event) === level);
}

export function exportEvents(events, baseName = 'automatika-events') {
  if (!Array.isArray(events) || !events.length) {
    toastFn('Событий для экспорта нет');
    return;
  }
  const lines = events.map((event) => {
    const when = event.ts ? new Date(event.ts * 1000).toLocaleString('ru-RU') : '';
    return (when + ' [' + eventLevel(event).toUpperCase() + '] ' + (event.msg || '')).trim();
  });
  downloadText(baseName + '.txt', lines.join('\n'), 'text/plain;charset=utf-8');
  toastFn('Журнал экспортирован');
}

function downloadText(name, text, mime) {
  try {
    // BOM помогает Excel и «Блокноту» не ломать кириллицу.
    const blob = new Blob(['\ufeff' + text], { type: mime });
    const url = URL.createObjectURL(blob);
    const link = document.createElement('a');
    link.href = url;
    link.download = name;
    link.rel = 'noopener';
    document.body.appendChild(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1500);
  } catch (_) {
    toastFn('Не удалось сохранить файл');
  }
}

// ------------------------------------------------------------------
// Настройки интерфейса (модальное окно)
// ------------------------------------------------------------------
function ensureSettings() {
  if (settingsEls) return settingsEls;
  const modal = document.createElement('div');
  modal.id = 'ux-settings';
  modal.className = 'temp-modal';
  modal.innerHTML = `
    <div class="temp-sheet ux-sheet" role="dialog" aria-modal="true"
         aria-labelledby="ux-settings-title">
      <div class="temp-head">
        <div>
          <div class="temp-title" id="ux-settings-title">Интерфейс</div>
          <div class="temp-sub">Тема, звук, уведомления и локальные данные.</div>
        </div>
        <button class="btn-icon" type="button" id="ux-settings-close" aria-label="Закрыть">×</button>
      </div>

      <div class="ux-settings">
        <label class="ux-row">
          <span>Светлая тема</span>
          <input type="checkbox" id="ux-set-theme">
        </label>
        <label class="ux-row">
          <span>Звуковые сигналы</span>
          <input type="checkbox" id="ux-set-sound">
        </label>
        <label class="ux-row">
          <span>Уведомления браузера</span>
          <input type="checkbox" id="ux-set-notify">
        </label>
        <div class="ux-row">
          <span>Разрешение на уведомления</span>
          <button class="btn btn-secondary" type="button" id="ux-set-permission">Разрешить</button>
        </div>
        <label class="ux-row">
          <span>Режим наблюдателя<br><span class="temp-sub">Только чтение, команды отключены</span></span>
          <input type="checkbox" id="ux-set-observer">
        </label>
        <label class="ux-row">
          <span>Симулятор<br><span class="temp-sub">Демо-данные, команды отключены</span></span>
          <input type="checkbox" id="ux-set-sim">
        </label>
        <div class="ux-row">
          <span>Мастер первого запуска</span>
          <button class="btn btn-secondary" type="button" id="ux-set-wizard">Открыть</button>
        </div>
        <div class="ux-row">
          <span>Интеграции</span>
          <a class="btn btn-secondary" href="/?page=network" data-page-link="network">Сеть и MQTT</a>
        </div>
      </div>

      <div class="section-title mt-8">История прогонов</div>
      <div id="ux-history" class="ux-history"></div>
      <div class="btn-row mt-8">
        <button class="btn btn-secondary" type="button" id="ux-history-csv">Экспорт CSV</button>
        <button class="btn btn-secondary" type="button" id="ux-history-clear">Очистить</button>
      </div>
      <p class="hint">История и настройки хранятся только в этом браузере.</p>
    </div>
  `;
  document.body.appendChild(modal);

  const byId = (id) => modal.querySelector('#' + id);
  settingsEls = {
    modal,
    theme: byId('ux-set-theme'),
    sound: byId('ux-set-sound'),
    notify: byId('ux-set-notify'),
    observer: byId('ux-set-observer'),
    sim: byId('ux-set-sim'),
    history: byId('ux-history')
  };

  byId('ux-settings-close').addEventListener('click', closeSettings);
  modal.addEventListener('click', (event) => {
    if (event.target === modal) closeSettings();
  });
  document.addEventListener('keydown', (event) => {
    if (event.key === 'Escape' && modal.classList.contains('open')) closeSettings();
  });

  settingsEls.theme.addEventListener('change', () => {
    setSetting('theme', settingsEls.theme.checked ? 'light' : 'dark');
  });
  settingsEls.sound.addEventListener('change', () => {
    setSetting('sound', settingsEls.sound.checked);
    if (settingsEls.sound.checked) beep(880, 160);
  });
  settingsEls.notify.addEventListener('change', async () => {
    if (settingsEls.notify.checked) {
      const result = await requestNotifyPermission();
      if (result !== 'granted') {
        settingsEls.notify.checked = false;
        setSetting('notify', false);
        return;
      }
    }
    setSetting('notify', settingsEls.notify.checked);
  });
  settingsEls.observer.addEventListener('change', () => {
    setSetting('observer', settingsEls.observer.checked);
    toastFn(settingsEls.observer.checked
      ? 'Режим наблюдателя включён'
      : 'Режим наблюдателя выключен');
  });
  settingsEls.sim.addEventListener('change', () => {
    setSetting('sim', settingsEls.sim.checked);
    if (typeof simHandler === 'function') simHandler(settingsEls.sim.checked);
  });

  byId('ux-set-permission').addEventListener('click', requestNotifyPermission);
  byId('ux-set-wizard').addEventListener('click', () => {
    closeSettings();
    openWizard();
  });
  byId('ux-history-csv').addEventListener('click', historyCsv);
  byId('ux-history-clear').addEventListener('click', historyClear);

  // Переход в «Сеть» не должен оставлять модалку поверх страницы: app.js
  // отрисует новую страницу, а окно настроек закроем здесь.
  modal.querySelector('[data-page-link]')?.addEventListener('click', closeSettings);

  syncSettingsUi();
  renderHistory();
  return settingsEls;
}

function syncSettingsUi() {
  if (!settingsEls) return;
  settingsEls.theme.checked = settings.theme === 'light';
  settingsEls.sound.checked = settings.sound;
  settingsEls.notify.checked = settings.notify;
  settingsEls.observer.checked = settings.observer;
  settingsEls.sim.checked = settings.sim;
}

export function openSettings() {
  ensureSettings();
  syncSettingsUi();
  renderHistory();
  settingsEls.modal.classList.add('open');
  syncModalLock();
  setTimeout(() => settingsEls.theme.focus(), 0);
}

function closeSettings() {
  if (!settingsEls) return;
  settingsEls.modal.classList.remove('open');
  syncModalLock();
}

export function isSettingsOpen() {
  return !!settingsEls?.modal.classList.contains('open');
}

// ------------------------------------------------------------------
// Отслеживание переходов процесса
// ------------------------------------------------------------------
export function track(snapshot) {
  if (!snapshot) return;
  const next = {
    running: !!snapshot.running,
    overflow: !!snapshot.overflow,
    estop: !!snapshot.estop,
    safety: snapshot.safety === undefined ? true : !!snapshot.safety,
    mode: snapshot.mode || '—',
    volume: Number(snapshot.volume) || 0
  };

  const previous = tracking;
  tracking = next;

  if (!previous) {
    if (next.running) {
      runStart = { at: Date.now(), mode: next.mode, volume: next.volume };
    }
    return;
  }

  if (!previous.running && next.running) {
    runStart = { at: Date.now(), mode: next.mode, volume: next.volume };
    beep(660, 200);
    notify('Automatika', 'Процесс запущен: ' + modeTitleFn(next.mode));
  }

  if (previous.running && !next.running) {
    const start = runStart || { at: Date.now(), mode: next.mode, volume: next.volume };
    historyAdd({
      date: new Date(start.at).toISOString(),
      mode: start.mode,
      duration: Math.max(0, Math.round((Date.now() - start.at) / 1000)),
      volume: Math.max(0, Math.round(next.volume - start.volume))
    });
    runStart = null;
    beep(440, 240);
    notify('Automatika', 'Процесс остановлен');
  }

  if (!previous.overflow && next.overflow) {
    beep(330, 450);
    notify('Automatika', 'ПЕРЕПОЛНЕНИЕ: клапаны закрыты, нагрев ограничен',
           { critical: true });
  }

  if (!previous.estop && next.estop) {
    beep(220, 600);
    notify('Automatika', 'E-STOP активен', { critical: true });
  }

  if (previous.safety && !next.safety) {
    beep(300, 500);
    notify('Automatika', 'Блокировка безопасности активна', { critical: true });
  }
}

// ------------------------------------------------------------------
// Инициализация
// ------------------------------------------------------------------
export function init(options = {}) {
  toastFn = options.toast || (() => {});
  modeTitleFn = options.modeTitle || ((id) => (id ? String(id) : '—'));
  simHandler = options.onSimulator || null;

  loadSettings();
  applyTheme();
  ensureConfirm();
  ensureSettings();
  ensureWizard();
  ensureFirstRun();

  // Звук разрешён только после жеста пользователя.
  document.addEventListener('pointerdown', primeAudio, { once: true, passive: true });

  const themeBtn = document.getElementById('ux-theme-btn');
  if (themeBtn) themeBtn.addEventListener('click', toggleTheme);

  const settingsBtn = document.getElementById('ux-settings-btn');
  if (settingsBtn) settingsBtn.addEventListener('click', openSettings);

  document.addEventListener('click', (event) => {
    const trigger = event.target.closest('[data-ux-settings]');
    if (trigger) openSettings();
  });

  if (settings.sim && typeof simHandler === 'function') simHandler(true);

  // На «чистом» адресе (/) мастер открывается сам; на прямых ссылках
  // (?page=..., ?tab=...) не мешает и остаётся только ненавязчивая памятка.
  if (!wizardDone() && !location.search && !setupMode) {
    setTimeout(() => {
      if (!wizardDone() && !setupMode) openWizard();
    }, 900);
  }
}
