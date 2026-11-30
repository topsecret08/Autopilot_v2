/*
 * generator.js — чистый генератор Lua из блоков для automatika_v2.
 * Нет зависимостей, работает в браузере и в Node.js.
 *
 * Публичный API:
 *   LuaBlockGen.BLOCK_DEFS
 *   LuaBlockGen.makeBlock(type)
 *   LuaBlockGen.build(blocks, options)
 *   LuaBlockGen.generateLua(blocks, options)
 *   LuaBlockGen.validate(blocks, options)
 *   LuaBlockGen.runSelfTests()
 */
(function (root, factory) {
  'use strict';
  var api = factory();
  if (typeof module === 'object' && module.exports) {
    module.exports = api;
  } else {
    root.LuaBlockGen = api;
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  var LIMITS = {
    SCRIPT_MAX_BYTES: 8192,   // main/config.h: LUA_SCRIPT_MAX_BYTES
    PATH_MAX: 128,            // main/script/lua_engine.h: LUA_SCRIPT_PATH_MAX
    DELAY_MAX_MS: 5000,       // l_delay() в lua_engine.c
    SCRIPT_TIME_MS: 15000     // LUA_SCRIPT_TIMEOUT_US в lua_engine.c
  };

  var CAP_ORDER = [
    'sensor.read:cube',
    'sensor.read:column',
    'sensor.read:level',
    'actuator.write:heater',
    'actuator.write:valve_body',
    'actuator.write:doser'
  ];

  var SENSORS = {
    cube:          { idx: 0, cap: 'sensor.read:cube',   label: 'Куб',              kind: 'temp' },
    column:        { idx: 1, cap: 'sensor.read:column', label: 'Колонна',          kind: 'temp' },
    rising_cube:   { idx: 0, cap: 'sensor.read:cube',   label: 'Тренд куба',       kind: 'rising' },
    rising_column: { idx: 1, cap: 'sensor.read:column', label: 'Тренд колонны',    kind: 'rising' },
    level:         { idx: 0, cap: null,                 label: 'Уровень (нет API)', kind: 'unavailable' }
  };

  var SENSOR_OPTIONS = [
    ['cube', 'Куб — температура'],
    ['column', 'Колонна — температура'],
    ['rising_cube', 'Куб — тренд (рост)'],
    ['rising_column', 'Колонна — тренд (рост)'],
    ['level', 'Уровень — недоступен в Lua']
  ];

  var MODE_LABELS = {
    once: 'Однократный запуск',
    repeat: 'Повтор до условия',
    estop: 'Стоп по E-STOP'
  };

  var FLOW_LABELS = {
    none: 'Не задан',
    distill: 'Перегонка',
    mash: 'Затор',
    strip: 'Отгонка',
    sterilize: 'Стерилизация'
  };

  var OPERATORS = ['<', '<=', '>', '>=', '==', '~='];

  var BLOCK_DEFS = [
    {
      type: 'temp_log',
      label: 'Показать температуру',
      group: 'Датчики',
      icon: '🌡️',
      fields: [
        {
          key: 'sensor',
          label: 'Датчик',
          type: 'select',
          default: 'cube',
          options: SENSOR_OPTIONS
        }
      ]
    },
    {
      type: 'state_log',
      label: 'Записать состояние',
      group: 'Датчики',
      icon: '📊',
      fields: []
    },
    {
      type: 'log_power',
      label: 'Показать текущую мощность',
      group: 'Датчики',
      icon: '⚡',
      fields: []
    },
    {
      type: 'log_millis',
      label: 'Записать время работы скрипта',
      group: 'Датчики',
      icon: '⏱️',
      fields: []
    },
    {
      type: 'log_all_sensors',
      label: 'Записать все датчики',
      group: 'Датчики',
      icon: '📡',
      fields: []
    },
    {
      type: 'wait',
      label: 'Подождать',
      group: 'Время',
      icon: '⏱️',
      fields: [
        { key: 'seconds', label: 'Секунд', type: 'number', default: 2, min: 0, max: 60, step: 0.5 }
      ]
    },
    {
      type: 'power',
      label: 'Задать мощность',
      group: 'Нагрев',
      icon: '🔥',
      fields: [
        { key: 'percent', label: 'Мощность, %', type: 'number', default: 50, min: 0, max: 100, step: 1 }
      ]
    },
    {
      type: 'power_off',
      label: 'Выключить нагрев',
      group: 'Нагрев',
      icon: '⏹️',
      fields: []
    },
    {
      type: 'power_pulse',
      label: 'Импульс мощности',
      group: 'Нагрев',
      icon: '⚡',
      fields: [
        { key: 'percent', label: 'Мощность, %', type: 'number', default: 40, min: 0, max: 100, step: 1 },
        { key: 'seconds', label: 'Длительность, сек', type: 'number', default: 3, min: 0, max: 60, step: 0.5 }
      ]
    },
    {
      type: 'power_ramp',
      label: 'Плавно изменить мощность',
      group: 'Нагрев',
      icon: '📈',
      fields: [
        { key: 'from', label: 'Было, %', type: 'number', default: 20, min: 0, max: 100, step: 1 },
        { key: 'to', label: 'Стало, %', type: 'number', default: 80, min: 0, max: 100, step: 1 },
        { key: 'steps', label: 'Шагов', type: 'number', default: 6, min: 1, max: 50, step: 1 },
        { key: 'stepSec', label: 'Пауза на шаг, сек', type: 'number', default: 1, min: 0, max: 5, step: 0.5 }
      ]
    },
    {
      type: 'dose',
      label: 'Дозировать',
      group: 'Дозатор',
      icon: '💧',
      fields: [
        { key: 'ml', label: 'Объём, мл', type: 'number', default: 50, min: 1, max: 5000, step: 1 },
        { key: 'rate', label: 'Скорость, мл/мин (0 = как в настройках)', type: 'number', default: 0, min: 0, max: 1000, step: 1 }
      ]
    },
    {
      type: 'if_temp',
      label: 'Если температура',
      group: 'Логика',
      icon: '🔀',
      container: 'if',
      fields: [
        {
          key: 'sensor',
          label: 'Датчик',
          type: 'select',
          default: 'cube',
          options: SENSOR_OPTIONS
        },
        {
          key: 'op',
          label: 'Условие',
          type: 'select',
          default: '>',
          options: OPERATORS.map(function (o) { return [o, o]; })
        },
        { key: 'value', label: 'Значение, °C', type: 'number', default: 80, min: -50, max: 300, step: 0.5 }
      ]
    },
    {
      type: 'if_state',
      label: 'Если состояние',
      group: 'Логика',
      icon: '🔀',
      container: 'if',
      fields: [
        {
          key: 'what',
          label: 'Что проверить',
          type: 'select',
          default: 'running',
          options: [['running', 'Процесс идёт'], ['paused', 'Пауза'], ['emergency', 'E-STOP / авария']]
        },
        {
          key: 'want',
          label: 'Ожидаемое значение',
          type: 'select',
          default: 'true',
          options: [['true', 'Да'], ['false', 'Нет']]
        }
      ]
    },
    {
      type: 'while_temp',
      label: 'Пока температура',
      group: 'Логика',
      icon: '🔁',
      container: 'list',
      fields: [
        {
          key: 'sensor',
          label: 'Датчик',
          type: 'select',
          default: 'cube',
          options: SENSOR_OPTIONS
        },
        {
          key: 'op',
          label: 'Условие',
          type: 'select',
          default: '<',
          options: OPERATORS.map(function (o) { return [o, o]; })
        },
        { key: 'value', label: 'Значение, °C', type: 'number', default: 85, min: -50, max: 300, step: 0.5 },
        { key: 'max', label: 'Максимум повторов', type: 'number', default: 10, min: 1, max: 200, step: 1 },
        { key: 'delaySec', label: 'Пауза между проверками, сек', type: 'number', default: 1, min: 0, max: 5, step: 0.5 }
      ]
    },
    {
      type: 'repeat',
      label: 'Повторить',
      group: 'Логика',
      icon: '🔂',
      container: 'list',
      fields: [
        { key: 'times', label: 'Сколько раз', type: 'number', default: 3, min: 1, max: 100, step: 1 }
      ]
    },
    {
      type: 'comment',
      label: 'Комментарий',
      group: 'Служебное',
      icon: '💬',
      fields: [
        { key: 'text', label: 'Текст', type: 'text', default: 'Новый шаг' }
      ]
    },
    {
      type: 'log',
      label: 'Записать в журнал',
      group: 'Служебное',
      icon: '📝',
      fields: [
        { key: 'text', label: 'Сообщение', type: 'text', default: 'Привет от блоков' }
      ]
    }
  ];

  var DEF_BY_TYPE = {};
  BLOCK_DEFS.forEach(function (def) { DEF_BY_TYPE[def.type] = def; });

  var DESCRIPTIONS = {
    temp_log: 'Записать в журнал температуру куба или колонны.',
    state_log: 'Записать run/pause/emergency из automatika.state().',
    log_power: 'Записать текущую мощность нагрева.',
    log_millis: 'Записать время с запуска скрипта.',
    log_all_sensors: 'Сразу записать куб, колонну и оба тренда.',
    wait: 'Пауза. Длинные паузы автоматически режутся на куски по 5 секунд.',
    power: 'Задать мощность нагрева. Safety/E-STOP может отклонить команду.',
    power_off: 'Выключить нагрев через safety gate.',
    power_pulse: 'Включить мощность на нужное время, затем выключить.',
    power_ramp: 'Плавно довести мощность от одного значения к другому.',
    dose: 'Дозировать объём через дозатор.',
    if_temp: 'Ветвление по температуре датчика.',
    if_state: 'Ветвление по состоянию процесса или E-STOP.',
    while_temp: 'Ограниченный цикл «пока температура …» с паузой.',
    repeat: 'Повторить вложенные действия несколько раз.',
    comment: 'Комментарий в сгенерированном коде.',
    log: 'Произвольное сообщение в журнал событий.'
  };

  var TEMPLATES = [
    {
      id: 'demo',
      label: 'Пример по умолчанию',
      description: 'Температура → пауза → нагрев → ожидание → выключение.',
      make: function () {
        var b = [];
        var t = makeBlock('temp_log'); t.params.sensor = 'cube'; b.push(t);
        var w = makeBlock('wait'); w.params.seconds = 2; b.push(w);
        var p = makeBlock('power'); p.params.percent = 60; b.push(p);
        var loop = makeBlock('while_temp');
        loop.params.sensor = 'cube';
        loop.params.op = '<';
        loop.params.value = 85;
        loop.params.max = 10;
        loop.params.delaySec = 1;
        var inner = makeBlock('wait'); inner.params.seconds = 1;
        loop.params.children.push(inner);
        b.push(loop);
        b.push(makeBlock('power_off'));
        b.push(makeBlock('state_log'));
        return b;
      }
    },
    {
      id: 'heat_to_temp',
      label: 'Разогрев до температуры',
      description: 'Нагреть до 85 °C, затем выключить и записать мощность.',
      make: function () {
        var b = [];
        var log = makeBlock('temp_log'); log.params.sensor = 'cube'; b.push(log);
        var p = makeBlock('power'); p.params.percent = 70; b.push(p);
        var loop = makeBlock('while_temp');
        loop.params.sensor = 'cube';
        loop.params.op = '<';
        loop.params.value = 85;
        loop.params.max = 20;
        loop.params.delaySec = 2;
        b.push(loop);
        b.push(makeBlock('power_off'));
        b.push(makeBlock('log_power'));
        return b;
      }
    },
    {
      id: 'dose_then_heat',
      label: 'Дозировать и нагреть',
      description: 'Доза 100 мл, пауза, нагрев 5 секунд, выключение.',
      make: function () {
        var b = [];
        var d = makeBlock('dose'); d.params.ml = 100; b.push(d);
        var w1 = makeBlock('wait'); w1.params.seconds = 2; b.push(w1);
        var p = makeBlock('power'); p.params.percent = 60; b.push(p);
        var w2 = makeBlock('wait'); w2.params.seconds = 5; b.push(w2);
        b.push(makeBlock('power_off'));
        b.push(makeBlock('log_power'));
        return b;
      }
    },
    {
      id: 'pulse_test',
      label: 'Тест импульса',
      description: 'Короткий импульс мощности и timestamps в журнале.',
      make: function () {
        var b = [];
        var pulse = makeBlock('power_pulse');
        pulse.params.percent = 40;
        pulse.params.seconds = 3;
        b.push(pulse);
        b.push(makeBlock('log_power'));
        b.push(makeBlock('log_millis'));
        return b;
      }
    },
    {
      id: 'safety_check',
      label: 'Проверка состояния',
      description: 'Показать состояние и отдельно отметить аварию.',
      make: function () {
        var b = [];
        b.push(makeBlock('state_log'));
        var branch = makeBlock('if_state');
        branch.params.what = 'emergency';
        branch.params.want = 'true';
        var alert = makeBlock('log'); alert.params.text = 'ВНИМАНИЕ: E-STOP активен';
        var ok = makeBlock('log'); ok.params.text = 'Аварии нет';
        branch.params.children.then.push(alert);
        branch.params.children.otherwise.push(ok);
        b.push(branch);
        b.push(makeBlock('log_millis'));
        return b;
      }
    },
    {
      id: 'flow_distill',
      label: 'Режим: Перегонка',
      description: 'Нагрев куба до 78 °C, контроль колонны, выключение.',
      flow: 'distill',
      make: function () {
        var b = [];
        var t = makeBlock('temp_log'); t.params.sensor = 'cube'; b.push(t);
        var p = makeBlock('power'); p.params.percent = 65; b.push(p);
        var loop = makeBlock('while_temp');
        loop.params.sensor = 'cube';
        loop.params.op = '<';
        loop.params.value = 78;
        loop.params.max = 15;
        loop.params.delaySec = 2;
        b.push(loop);
        var top = makeBlock('temp_log'); top.params.sensor = 'column'; b.push(top);
        b.push(makeBlock('power_off'));
        b.push(makeBlock('log_power'));
        return b;
      }
    },
    {
      id: 'flow_mash',
      label: 'Режим: Затор',
      description: 'Нагрев до 65 °C, выдержка, выключение.',
      flow: 'mash',
      make: function () {
        var b = [];
        var t = makeBlock('temp_log'); t.params.sensor = 'cube'; b.push(t);
        var p = makeBlock('power'); p.params.percent = 55; b.push(p);
        var loop = makeBlock('while_temp');
        loop.params.sensor = 'cube';
        loop.params.op = '<';
        loop.params.value = 65;
        loop.params.max = 15;
        loop.params.delaySec = 2;
        b.push(loop);
        var hold = makeBlock('wait'); hold.params.seconds = 3; b.push(hold);
        b.push(makeBlock('power_off'));
        b.push(makeBlock('state_log'));
        return b;
      }
    },
    {
      id: 'flow_strip',
      label: 'Режим: Отгонка',
      description: 'Быстрый нагрев, контроль верха до 90 °C, выключение.',
      flow: 'strip',
      make: function () {
        var b = [];
        var t = makeBlock('temp_log'); t.params.sensor = 'column'; b.push(t);
        var p = makeBlock('power'); p.params.percent = 85; b.push(p);
        var loop = makeBlock('while_temp');
        loop.params.sensor = 'column';
        loop.params.op = '<';
        loop.params.value = 90;
        loop.params.max = 15;
        loop.params.delaySec = 2;
        b.push(loop);
        b.push(makeBlock('power_off'));
        b.push(makeBlock('log_power'));
        return b;
      }
    },
    {
      id: 'flow_sterilize',
      label: 'Режим: Стерилизация',
      description: 'Нагрев до 95 °C, короткая выдержка, выключение.',
      flow: 'sterilize',
      make: function () {
        var b = [];
        var p = makeBlock('power'); p.params.percent = 80; b.push(p);
        var loop = makeBlock('while_temp');
        loop.params.sensor = 'cube';
        loop.params.op = '<';
        loop.params.value = 95;
        loop.params.max = 20;
        loop.params.delaySec = 2;
        b.push(loop);
        var hold = makeBlock('wait'); hold.params.seconds = 3; b.push(hold);
        b.push(makeBlock('power_off'));
        b.push(makeBlock('log_millis'));
        return b;
      }
    }
  ];

  var nextId = 1;

  function makeBlock(type) {
    var def = DEF_BY_TYPE[type];
    if (!def) throw new Error('Unknown block type: ' + type);
    var params = {};
    def.fields.forEach(function (f) { params[f.key] = f.default; });
    if (def.container === 'list') params.children = [];
    if (def.container === 'if') params.children = { then: [], otherwise: [] };
    return { id: nextId++, type: type, params: params };
  }

  function makeTemplate(id) {
    var tpl = TEMPLATES.filter(function (t) { return t.id === id; })[0];
    return tpl ? tpl.make() : null;
  }

  function num(value, fallback) {
    var n = parseFloat(value);
    return isFinite(n) ? n : fallback;
  }

  function clamp(value, min, max) {
    return Math.min(max, Math.max(min, value));
  }

  function luaString(value) {
    var str = value === null || value === undefined ? '' : String(value);
    var out = '"';
    for (var i = 0; i < str.length; i++) {
      var ch = str.charAt(i);
      var code = ch.charCodeAt(0);
      if (ch === '"') out += '\\"';
      else if (ch === '\\') out += '\\\\';
      else if (ch === '\n') out += '\\n';
      else if (ch === '\r') out += '\\r';
      else if (ch === '\t') out += '\\t';
      else if (code < 32 || code === 127) out += '\\' + String(code).padStart(3, '0');
      else out += ch;
    }
    return out + '"';
  }

  function commentText(value) {
    return String(value === null || value === undefined ? '' : value)
      .replace(/[\r\n]+/g, ' ')
      .trim();
  }

  function sensorOf(key) {
    return SENSORS[key] || SENSORS.cube;
  }

  function opOf(op) {
    return OPERATORS.indexOf(op) >= 0 ? op : '>';
  }

  function sensorKind(key) {
    return sensorOf(key).kind;
  }

  // Числовое выражение для чтения датчика. Возвращает -999, если API отказал в доступе.
  function sensorExpr(key) {
    var s = sensorOf(key);
    if (s.kind === 'unavailable') return 'nil';
    if (s.kind === 'rising') {
      return '(automatika.get_rising(' + s.idx + ') and 1 or 0)';
    }
    return '(automatika.get_temp(' + s.idx + ') or -999)';
  }

  function conditionExpr(params) {
    var expr = sensorExpr(params.sensor);
    if (expr === 'nil') return 'false';
    return expr + ' ' + opOf(params.op) + ' ' + num(params.value, 0);
  }

  function utf8Bytes(str) {
    if (typeof TextEncoder !== 'undefined') {
      return new TextEncoder().encode(str).length;
    }
    return unescape(encodeURIComponent(str)).length;
  }

  function capabilitiesFor(blocks, options) {
    var opts = options || {};
    var debug = !!opts.debug;
    var found = {};
    function add(cap) { if (cap) found[cap] = true; }
    function addSensorCap(key) {
      var s = sensorOf(key);
      if (s.kind !== 'unavailable') add(s.cap);
    }
    function walk(list) {
      (list || []).forEach(function (block) {
        if (!block || !DEF_BY_TYPE[block.type]) return;
        var p = block.params || {};
        switch (block.type) {
          case 'temp_log':
          case 'if_temp':
          case 'while_temp':
            addSensorCap(p.sensor);
            break;
          case 'log_all_sensors':
            addSensorCap('cube');
            addSensorCap('column');
            break;
          case 'power':
          case 'power_off':
          case 'power_pulse':
          case 'power_ramp':
            if (!debug) add('actuator.write:heater');
            break;
          case 'dose':
            if (!debug) add('actuator.write:doser');
            break;
          default:
            break;
        }
        if ((block.type === 'if_temp' || block.type === 'if_state') && p.children) {
          walk(p.children.then);
          walk(p.children.otherwise);
        } else if (p.children) {
          walk(p.children);
        }
      });
    }
    walk(blocks);
    if (opts.mode === 'repeat') addSensorCap(opts.modeSensor);
    return CAP_ORDER.filter(function (cap) { return found[cap]; });
  }

  function build(blocks, options) {
    var opts = options || {};
    var warnings = [];
    var mode = MODE_LABELS[opts.mode] ? opts.mode : 'once';
    var ctx = {
      lines: [],
      caps: capabilitiesFor(blocks, opts),
      warnings: warnings,
      loopCounter: 0,
      stateCounter: 0,
      totalDelayMs: 0,
      debug: !!opts.debug
    };

    ctx.lines.push('-- Сгенерировано блоковым редактором automatika_v2.');
    ctx.lines.push('-- Проверьте сценарий перед запуском на устройстве.');
    if (opts.flow && FLOW_LABELS[opts.flow] && opts.flow !== 'none') {
      ctx.lines.push('-- Режим работы: ' + FLOW_LABELS[opts.flow]);
    }
    ctx.lines.push('-- Режим сценария: ' + MODE_LABELS[mode]);
    if (ctx.debug) {
      ctx.lines.push('-- ЧЕРНОВИК: команды нагрев/дозатор заменены записью в журнал.');
    }
    ctx.lines.push(ctx.caps.length
      ? '-- @requires: ' + ctx.caps.join(' ')
      : '-- @requires:');
    ctx.lines.push('');

    // Сначала собираем тело сценария, затем при необходимости оборачиваем его в режим.
    var header = ctx.lines;
    ctx.lines = [];
    emitBlocks(blocks || [], ctx, '  ');
    var body = ctx.lines;
    ctx.lines = header;

    if (mode === 'repeat') {
      var wrapped = [];
      var maxIter = clamp(Math.round(num(opts.modeMax, 10)), 1, 200);
      var cond = conditionExpr({
        sensor: opts.modeSensor,
        op: opts.modeOp,
        value: opts.modeValue
      });
      wrapped.push('  for _m1 = 1, ' + maxIter + ' do');
      wrapped.push('    if not (' + cond + ') then break end');
      body.forEach(function (line) { wrapped.push('  ' + line); });
      var pauseMs = clamp(num(opts.modeDelaySec, 1) * 1000, 0, 15000);
      if (pauseMs > 0) {
        var delayLines = [];
        ctx.lines = delayLines;
        emitDelay(ctx, '    ', pauseMs);
        ctx.lines = header;
        delayLines.forEach(function (line) { wrapped.push(line); });
      }
      wrapped.push('  end');
      body = wrapped;
    }

    ctx.lines.push('local function main()');
    if (ctx.debug) {
      ctx.lines.push('  automatika.log("[DEBUG] Черновик: команды не отправляются")');
    }
    if (mode === 'estop') {
      ctx.lines.push('  local _e_run, _e_pause, _e_estop = automatika.state()');
      ctx.lines.push('  if _e_estop then');
      ctx.lines.push('    automatika.log("E-STOP активен: сценарий прерван")');
      ctx.lines.push('    return');
      ctx.lines.push('  end');
    }
    body.forEach(function (line) { ctx.lines.push(line); });
    ctx.lines.push('end');
    ctx.lines.push('');
    ctx.lines.push('main()');

    var code = ctx.lines.join('\n') + '\n';
    return {
      code: code,
      caps: ctx.caps,
      warnings: warnings,
      bytes: utf8Bytes(code),
      totalDelayMs: ctx.totalDelayMs,
      mode: mode,
      flow: opts.flow || 'none',
      debug: ctx.debug
    };
  }

  function generateLua(blocks, options) {
    return build(blocks, options).code;
  }

  function emitBlocks(blocks, ctx, indent) {
    (blocks || []).forEach(function (block) {
      if (!block || !DEF_BY_TYPE[block.type]) {
        ctx.warnings.push('Неизвестный блок пропущен.');
        return;
      }
      var p = block.params || {};
      switch (block.type) {
        case 'comment':
          ctx.lines.push(indent + '-- ' + (commentText(p.text) || '---'));
          break;

        case 'log':
          ctx.lines.push(indent + 'automatika.log(' + luaString(p.text || '') + ')');
          break;

        case 'temp_log': {
          var sensor = sensorOf(p.sensor);
          if (sensor.kind === 'unavailable') {
            ctx.warnings.push('Датчик уровня недоступен в Lua API — блок пропущен.');
            ctx.lines.push(indent + '-- Датчик уровня недоступен в Lua API');
          } else if (sensor.kind === 'rising') {
            ctx.lines.push(indent + 'automatika.log(' +
              luaString(sensor.label + ': ') + ' .. tostring(automatika.get_rising(' +
              sensor.idx + ')))');
          } else {
            ctx.lines.push(indent + 'automatika.log(' +
              luaString(sensor.label + ': ') + ' .. tostring(automatika.get_temp(' +
              sensor.idx + ')))');
          }
          break;
        }

        case 'state_log':
          ctx.lines.push(indent + 'local running, paused, emergency = automatika.state()');
          ctx.lines.push(indent + 'automatika.log("Состояние: run=" .. tostring(running) ..' +
            ' " pause=" .. tostring(paused) .. " estop=" .. tostring(emergency))');
          break;

        case 'wait':
          emitDelay(ctx, indent, num(p.seconds, 0) * 1000);
          break;

        case 'power':
          emitGuardCall(ctx, indent, 'automatika.set_percent(' +
            clamp(num(p.percent, 0), 0, 100) + ')', 'Мощность');
          break;

        case 'power_off':
          emitGuardCall(ctx, indent, 'automatika.set_percent(0)', 'Выключение нагрева');
          break;

        case 'power_pulse': {
          var pct = clamp(num(p.percent, 0), 0, 100);
          emitGuardCall(ctx, indent, 'automatika.set_percent(' + pct + ')', 'Импульс');
          emitDelay(ctx, indent, num(p.seconds, 0) * 1000);
          emitGuardCall(ctx, indent, 'automatika.set_percent(0)', 'Конец импульса');
          break;
        }

        case 'power_ramp': {
          var from = clamp(num(p.from, 0), 0, 100);
          var to = clamp(num(p.to, 0), 0, 100);
          var steps = clamp(Math.round(num(p.steps, 6)), 1, 50);
          var rv = '_p' + (++ctx.loopCounter);
          ctx.lines.push(indent + 'for ' + rv + ' = 0, ' + steps + ' do');
          ctx.lines.push(indent + '  local _pv = ' + from + ' + (' + (to - from) + ') * ' +
            rv + ' / ' + steps);
          emitGuardCall(ctx, indent + '  ', 'automatika.set_percent(_pv)', 'Плавный нагрев');
          emitDelay(ctx, indent + '  ', clamp(num(p.stepSec, 1) * 1000, 0, 15000));
          ctx.lines.push(indent + 'end');
          break;
        }

        case 'log_power':
          ctx.lines.push(indent + 'automatika.log("Мощность: " ..' +
            ' tostring(automatika.get_power()) .. "%")');
          break;

        case 'log_millis':
          ctx.lines.push(indent + 'automatika.log("Время скрипта: " ..' +
            ' tostring(automatika.millis()) .. " мс")');
          break;

        case 'log_all_sensors':
          ctx.lines.push(indent + 'automatika.log("Куб: " ..' +
            ' tostring(automatika.get_temp(0)) .. " | Колонна: " ..' +
            ' tostring(automatika.get_temp(1)))');
          ctx.lines.push(indent + 'automatika.log("Тренд куба: " ..' +
            ' tostring(automatika.get_rising(0)) .. " | Тренд колонны: " ..' +
            ' tostring(automatika.get_rising(1)))');
          break;

        case 'dose': {
          var ml = Math.max(1, num(p.ml, 1));
          var rate = num(p.rate, 0);
          var call = rate > 0
            ? 'automatika.dose(' + ml + ', ' + rate + ')'
            : 'automatika.dose(' + ml + ')';
          emitGuardCall(ctx, indent, call, 'Дозатор');
          break;
        }

        case 'if_temp': {
          var cond = conditionExpr(p);
          ctx.lines.push(indent + 'if (' + cond + ') then');
          emitBlocks(p.children && p.children.then, ctx, indent + '  ');
          if (p.children && p.children.otherwise && p.children.otherwise.length) {
            ctx.lines.push(indent + 'else');
            emitBlocks(p.children.otherwise, ctx, indent + '  ');
          }
          ctx.lines.push(indent + 'end');
          break;
        }

        case 'if_state': {
          var sv = '_s' + (++ctx.stateCounter);
          var key = p.what === 'paused' ? 2 : (p.what === 'emergency' ? 3 : 1);
          var want = p.want === 'false' ? 'false' : 'true';
          ctx.lines.push(indent + 'local ' + sv + '_run, ' + sv + '_pause, ' + sv +
            '_estop = automatika.state()');
          ctx.lines.push(indent + 'if ' + sv + '_' +
            (key === 1 ? 'run' : key === 2 ? 'pause' : 'estop') + ' == ' + want + ' then');
          emitBlocks(p.children && p.children.then, ctx, indent + '  ');
          if (p.children && p.children.otherwise && p.children.otherwise.length) {
            ctx.lines.push(indent + 'else');
            emitBlocks(p.children.otherwise, ctx, indent + '  ');
          }
          ctx.lines.push(indent + 'end');
          break;
        }

        case 'while_temp': {
          var loopVar = '_w' + (++ctx.loopCounter);
          var maxIter = clamp(Math.round(num(p.max, 10)), 1, 200);
          var breakCond = 'not (' + conditionExpr(p) + ')';
          ctx.lines.push(indent + 'for ' + loopVar + ' = 1, ' + maxIter + ' do');
          ctx.lines.push(indent + '  if ' + breakCond + ' then break end');
          emitBlocks(p.children, ctx, indent + '  ');
          var pauseMs = clamp(num(p.delaySec, 1) * 1000, 0, 15000);
          if (pauseMs > 0) emitDelay(ctx, indent + '  ', pauseMs);
          ctx.lines.push(indent + 'end');
          break;
        }

        case 'repeat': {
          var rvar = '_r' + (++ctx.loopCounter);
          var times = clamp(Math.round(num(p.times, 3)), 1, 100);
          ctx.lines.push(indent + 'for ' + rvar + ' = 1, ' + times + ' do');
          emitBlocks(p.children, ctx, indent + '  ');
          ctx.lines.push(indent + 'end');
          break;
        }

        default:
          ctx.warnings.push('Блок "' + block.type + '" пропущен.');
      }
    });
  }

  function emitDelay(ctx, indent, ms) {
    var total = Math.max(0, Math.round(num(ms, 0)));
    if (total <= 0) return;
    ctx.totalDelayMs += total;
    if (ctx.totalDelayMs > LIMITS.SCRIPT_TIME_MS) {
      ctx.warnings.unshift('Сумма задержек ' + (ctx.totalDelayMs / 1000) +
        ' с превышает лимит времени скрипта 15 с.');
    }
    var left = total;
    while (left > 0) {
      var chunk = Math.min(left, LIMITS.DELAY_MAX_MS);
      ctx.lines.push(indent + 'automatika.delay(' + chunk + ')');
      left -= chunk;
    }
  }

  function emitGuardCall(ctx, indent, call, blockLabel) {
    if (ctx.debug) {
      ctx.lines.push(indent + 'automatika.log(' +
        luaString('[DEBUG] ' + blockLabel + ': ' + call) + ')');
      return;
    }
    var varName = '_ok' + (ctx.lines.length + 1);
    ctx.lines.push(indent + 'local ' + varName + ', ' + varName + '_why = ' + call);
    ctx.lines.push(indent + 'if not ' + varName + ' then');
    ctx.lines.push(indent + '  automatika.log(' +
      luaString(blockLabel + ' отклонён: ') + ' .. tostring(' + varName + '_why))');
    ctx.lines.push(indent + 'end');
  }

  function validate(blocks, options) {
    var opts = options || {};
    var errors = [];
    var path = opts.path || '';
    var built = build(blocks, opts);

    if (!path) {
      errors.push('Укажите путь скрипта.');
    } else {
      if (path.length >= LIMITS.PATH_MAX) {
        errors.push('Путь длиннее ' + (LIMITS.PATH_MAX - 1) + ' символов.');
      }
      if (path.indexOf('..') >= 0) {
        errors.push('Путь не должен содержать "..".');
      }
      if (!/^\/lfs\/scripts\/[A-Za-z0-9_\-]+\.lua$/.test(path)) {
        errors.push('Путь должен быть вида /lfs/scripts/имя.lua (только латиница, цифры, _ и -).');
      }
    }

    if (!blocks || !blocks.length) {
      built.warnings.push('Сценарий пустой — он ничего не сделает.');
    }

    if (built.bytes > LIMITS.SCRIPT_MAX_BYTES) {
      errors.push('Размер скрипта ' + built.bytes + ' байт больше лимита ' +
        LIMITS.SCRIPT_MAX_BYTES + ' байт.');
    }

    return {
      ok: errors.length === 0,
      errors: errors,
      warnings: built.warnings,
      caps: built.caps,
      bytes: built.bytes,
      code: built.code,
      totalDelayMs: built.totalDelayMs,
      mode: built.mode,
      flow: built.flow,
      debug: built.debug
    };
  }

  function assert(name, condition, detail) {
    return { name: name, ok: !!condition, detail: detail || '' };
  }

  function runSelfTests() {
    var results = [];
    var b = [];
    b.push(makeBlock('temp_log'));
    b[0].params.sensor = 'cube';
    b.push(makeBlock('wait'));
    b[1].params.seconds = 7;
    b.push(makeBlock('power'));
    b[2].params.percent = 60;
    var built = build(b, { path: '/lfs/scripts/test.lua' });

    results.push(assert('Генерация кода', built.code.indexOf('local function main()') >= 0));
    results.push(assert('Вызов get_temp(0)', built.code.indexOf('automatika.get_temp(0)') >= 0));
    results.push(assert('Вызов set_percent(60)', built.code.indexOf('automatika.set_percent(60)') >= 0));
    results.push(assert('Разбиение delay 7с на 5с+2с',
      built.code.indexOf('automatika.delay(5000)') >= 0 &&
      built.code.indexOf('automatika.delay(2000)') >= 0));
    results.push(assert('Capabilities', built.caps.indexOf('sensor.read:cube') >= 0 &&
      built.caps.indexOf('actuator.write:heater') >= 0, built.caps.join(' ')));
    results.push(assert('Размер < 8 КБ', built.bytes < LIMITS.SCRIPT_MAX_BYTES, built.bytes + ' bytes'));

    var w = [makeBlock('while_temp')];
    w[0].params.sensor = 'column';
    w[0].params.max = 5;
    var whileCode = generateLua(w);
    results.push(assert('Ограниченный цикл while',
      whileCode.indexOf('for _w1 = 1, 5 do') >= 0 &&
      whileCode.indexOf('break') >= 0));

    var goodPath = validate(b, { path: '/lfs/scripts/demo.lua' });
    var badPath = validate(b, { path: '/sdcard/scripts/demo.lua' });
    results.push(assert('Путь /lfs/scripts разрешён', goodPath.ok, goodPath.errors.join('; ')));
    results.push(assert('Путь /sdcard/scripts отклонён', !badPath.ok));

    var escaped = generateLua([{ type: 'log', params: { text: 'a"b\\c\n' } }]);
    results.push(assert('Экранирование строки', escaped.indexOf('"a\\"b\\\\c\\n"') >= 0));

    var extra = [];
    var pulse = makeBlock('power_pulse');
    pulse.params.percent = 40;
    pulse.params.seconds = 3;
    extra.push(pulse);
    extra.push(makeBlock('log_power'));
    extra.push(makeBlock('log_millis'));
    var extraCode = generateLua(extra);
    results.push(assert('Импульс мощности',
      extraCode.indexOf('automatika.set_percent(40)') >= 0 &&
      extraCode.indexOf('automatika.set_percent(0)') >= 0 &&
      extraCode.indexOf('automatika.get_power()') >= 0 &&
      extraCode.indexOf('automatika.millis()') >= 0));

    var ramp = makeBlock('power_ramp');
    ramp.params.from = 20;
    ramp.params.to = 80;
    ramp.params.steps = 4;
    var rampCode = generateLua([ramp]);
    results.push(assert('Плавный нагрев',
      rampCode.indexOf('for _p1 = 0, 4 do') >= 0 &&
      rampCode.indexOf('automatika.set_percent(_pv)') >= 0));

    var branch = makeBlock('if_state');
    branch.params.what = 'emergency';
    branch.params.want = 'true';
    var branchCode = generateLua([branch]);
    results.push(assert('Условие по состоянию',
      branchCode.indexOf('automatika.state()') >= 0 &&
      branchCode.indexOf('_s1_estop == true') >= 0));

    results.push(assert('Шаблоны', TEMPLATES.length >= 4 && !!makeTemplate('pulse_test')));

    var rising = makeBlock('temp_log');
    rising.params.sensor = 'rising_cube';
    var risingCode = generateLua([rising]);
    results.push(assert('Датчик тренда', risingCode.indexOf('automatika.get_rising(0)') >= 0));

    var all = generateLua([makeBlock('log_all_sensors')]);
    results.push(assert('Все датчики сразу',
      all.indexOf('automatika.get_temp(1)') >= 0 &&
      all.indexOf('automatika.get_rising(1)') >= 0));

    var level = makeBlock('temp_log');
    level.params.sensor = 'level';
    var levelBuilt = build([level], { path: '/lfs/scripts/level.lua' });
    results.push(assert('Уровень помечен недоступным',
      levelBuilt.warnings.some(function (w) { return w.indexOf('недоступен') >= 0; }) &&
      levelBuilt.caps.indexOf('sensor.read:level') < 0));

    var debugBuilt = build(b, { path: '/lfs/scripts/debug.lua', debug: true });
    results.push(assert('Черновик без реальных команд',
      debugBuilt.code.indexOf('[DEBUG]') >= 0 &&
      debugBuilt.code.indexOf('local _ok') < 0 &&
      debugBuilt.caps.indexOf('actuator.write:heater') < 0));

    var repeatBuilt = build([makeBlock('log')], {
      mode: 'repeat',
      modeSensor: 'rising_column',
      modeOp: '==',
      modeValue: 1,
      modeMax: 3,
      modeDelaySec: 1,
      path: '/lfs/scripts/repeat.lua'
    });
    results.push(assert('Режим повтора до условия',
      repeatBuilt.code.indexOf('for _m1 = 1, 3 do') >= 0 &&
      repeatBuilt.code.indexOf('automatika.get_rising(1)') >= 0 &&
      repeatBuilt.caps.indexOf('sensor.read:column') >= 0));

    var estopBuilt = build([makeBlock('log')], { mode: 'estop' });
    results.push(assert('Режим стопа по E-STOP',
      estopBuilt.code.indexOf('_e_estop') >= 0 &&
      estopBuilt.code.indexOf('return') >= 0));

    var flowTpl = makeTemplate('flow_distill');
    results.push(assert('Режим работы: перегонка',
      Array.isArray(flowTpl) && flowTpl.length >= 5 &&
      TEMPLATES.some(function (t) { return t.flow === 'distill'; })));

    return results;
  }

  return {
    LIMITS: LIMITS,
    CAP_ORDER: CAP_ORDER,
    SENSORS: SENSORS,
    SENSOR_OPTIONS: SENSOR_OPTIONS,
    MODE_LABELS: MODE_LABELS,
    FLOW_LABELS: FLOW_LABELS,
    DEFAULT_SETTINGS: {
      mode: 'once',
      flow: 'none',
      debug: false,
      modeSensor: 'cube',
      modeOp: '<',
      modeValue: 85,
      modeMax: 10,
      modeDelaySec: 1
    },
    OPERATORS: OPERATORS,
    BLOCK_DEFS: BLOCK_DEFS,
    DEF_BY_TYPE: DEF_BY_TYPE,
    DESCRIPTIONS: DESCRIPTIONS,
    TEMPLATES: TEMPLATES,
    makeTemplate: makeTemplate,
    makeBlock: makeBlock,
    capabilitiesFor: capabilitiesFor,
    build: build,
    generateLua: generateLua,
    validate: validate,
    luaString: luaString,
    runSelfTests: runSelfTests
  };
});
