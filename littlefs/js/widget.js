// Automatika — виджет: только реальный /api/state, без демо-данных.
(function () {
  'use strict';

  var KEY = 'automatika.apiKey';
  var STAGE = [
    'Ожидание', 'Нагрев', 'Стабилизация', 'Головы', 'Тело',
    'Хвосты', 'Охлаждение', 'Готово', 'Проверка', 'Прогрев',
    'Работа', 'Ошибка'
  ];
  var MODE = {
    rectify: 'Ректификация', distill: 'Перегон', nbk: 'НБК', vacuum: 'Вакуум',
    double: 'Двойная', gabriel: 'Габриэль', beer: 'Пивоварение', pvk: 'ПВК',
    ferment: 'Брожение'
  };

  var el = {};
  var busy = false;

  function byId(id) { return document.getElementById(id); }

  function apiKey() {
    try { return localStorage.getItem(KEY) || ''; } catch (_) { return ''; }
  }

  function num(value) {
    return Number.isFinite(Number(value)) ? Number(value) : null;
  }

  function fmtTemp(value) {
    var n = num(value);
    return n === null ? '--.-' : n.toFixed(1);
  }

  function setStatus(kind, label) {
    var dot = el.status;
    if (!dot) return;
    dot.dataset.state = kind;
    dot.setAttribute('aria-label', label || 'Нет связи');
  }

  function render(data) {
    var col = fmtTemp(data.col);
    var cube = fmtTemp(data.cube);
    if (el.col) el.col.textContent = col;
    if (el.cube) el.cube.textContent = cube + ' °C';

    var power = num(data.power);
    if (el.power) el.power.textContent = power === null ? '—' : Math.round(power) + '%';

    var volume = (num(data.heads) || 0) + (num(data.body) || 0) + (num(data.tails) || 0);
    if (el.volume) el.volume.textContent = Math.round(volume) + ' мл';

    if (el.mode) el.mode.textContent = MODE[data.mode] || data.mode || '—';

    var stage = STAGE[Number(data.stage)] || '—';
    if (el.stage) {
      el.stage.textContent = (data.running ? (data.paused ? 'Пауза · ' : '') : '') + stage;
    }

    if (data.estop) {
      setStatus('off', 'E-STOP активен');
      if (el.note) el.note.textContent = 'E-STOP: цепь нагрева разорвана';
    } else if (data.safety === 0) {
      setStatus('off', 'Авария');
      if (el.note) el.note.textContent = 'Сработала защита, нагрев снят';
    } else if (data.overflow_latched) {
      setStatus('warn', 'Переполнение');
      if (el.note) el.note.textContent = 'Переполнение: клапаны отбора закрыты';
    } else {
      setStatus('on', 'Связь есть');
      if (el.note) {
        el.note.textContent = data.running
          ? (data.paused ? 'Процесс на паузе' : 'Процесс идёт')
          : 'Процесс не запущен';
      }
    }
  }

  function offline(message) {
    setStatus('off', 'Нет связи');
    if (el.note) el.note.textContent = message;
  }

  async function load() {
    if (busy) return;
    busy = true;
    var key = apiKey();
    if (!key) {
      offline('Нет API-ключа. Откройте основной интерфейс → Система → API-ключ.');
      busy = false;
      return;
    }
    try {
      var response = await fetch('/api/state', {
        cache: 'no-store',
        headers: { 'X-API-Key': key }
      });
      if (response.status === 401) {
        offline('Плата отклонила ключ. Проверьте его в основном интерфейсе.');
        return;
      }
      if (!response.ok) throw new Error(String(response.status));
      render(await response.json());
    } catch (_) {
      offline('Нет связи с платой. Проверьте Wi-Fi и питание.');
    } finally {
      busy = false;
    }
  }

  function init() {
    el = {
      status: byId('widget-status'),
      col: byId('widget-col'),
      cube: byId('widget-cube'),
      power: byId('widget-power'),
      volume: byId('widget-volume'),
      mode: byId('widget-mode'),
      stage: byId('widget-stage'),
      note: byId('widget-note')
    };
    byId('widget-refresh')?.addEventListener('click', load);
    load();
    setInterval(function () {
      if (!document.hidden) load();
    }, 2000);
    document.addEventListener('visibilitychange', function () {
      if (!document.hidden) load();
    });
  }

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
  } else {
    init();
  }
})();
