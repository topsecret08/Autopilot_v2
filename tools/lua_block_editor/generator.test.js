/*
 * generator.test.js — минимальный тест без зависимостей.
 * Запуск: node generator.test.js
 */
'use strict';

const G = require('./generator.js');

let failed = 0;
function check(name, cond, extra) {
  if (cond) {
    console.log('OK   ' + name + (extra ? ' | ' + extra : ''));
  } else {
    failed++;
    console.log('FAIL ' + name + (extra ? ' | ' + extra : ''));
  }
}

const results = G.runSelfTests();
results.forEach(function (r) {
  check(r.name, r.ok, r.detail);
});

// Дополнительные проверки вложенности.
const nested = [];
const loop = G.makeBlock('repeat');
loop.params.times = 2;
const cond = G.makeBlock('if_temp');
cond.params.sensor = 'column';
cond.params.op = '>=';
cond.params.value = 70;
cond.params.children.then.push(G.makeBlock('power_off'));
cond.params.children.otherwise.push(G.makeBlock('log'));
cond.params.children.otherwise[0].params.text = 'ещё рано';
loop.params.children.push(cond);
nested.push(loop);

const built = G.build(nested, { path: '/lfs/scripts/nested.lua' });
check('Вложенный repeat', built.code.indexOf('for _r1 = 1, 2 do') >= 0);
check('Вложенный if', built.code.indexOf('if ((automatika.get_temp(1) or -999) >= 70) then') >= 0);
check('Вложенный else', built.code.indexOf('automatika.log("ещё рано")') >= 0);
check('Capabilities вложенных блоков',
  built.caps.indexOf('sensor.read:column') >= 0 &&
  built.caps.indexOf('actuator.write:heater') >= 0,
  built.caps.join(' '));

const valid = G.validate(nested, { path: '/lfs/scripts/nested.lua' });
check('Валидный путь', valid.ok, valid.errors.join('; '));

const bad = G.validate(nested, { path: '/lfs/scripts/../bad.lua' });
check('Путь с .. отклонён', !bad.ok);

const tooLongPath = G.validate(nested, { path: '/lfs/scripts/' + 'a'.repeat(120) + '.lua' });
check('Длинный путь отклонён', !tooLongPath.ok);

const pulseTemplate = G.makeTemplate('pulse_test');
check('Шаблон pulse_test', Array.isArray(pulseTemplate) && pulseTemplate.length === 3);

const stateBranch = G.makeBlock('if_state');
stateBranch.params.children.then.push(G.makeBlock('power_off'));
const stateCaps = G.capabilitiesFor([stateBranch]);
check('Capabilities внутри if_state', stateCaps.indexOf('actuator.write:heater') >= 0,
  stateCaps.join(' '));

const risingCaps = G.capabilitiesFor([{ type: 'temp_log', params: { sensor: 'rising_column' } }]);
check('Capabilities тренда колонны', risingCaps.indexOf('sensor.read:column') >= 0,
  risingCaps.join(' '));
const levelCaps = G.capabilitiesFor([{ type: 'temp_log', params: { sensor: 'level' } }]);
check('Уровень не требует capability', levelCaps.indexOf('sensor.read:level') < 0,
  levelCaps.join(' '));

const repeatSettings = { mode: 'repeat', modeSensor: 'cube', modeOp: '<', modeValue: 90,
  modeMax: 4, modeDelaySec: 0, path: '/lfs/scripts/mode.lua' };
const repeatValidate = G.validate([G.makeBlock('log')], repeatSettings);
check('Валидация режима повтора', repeatValidate.ok && repeatValidate.mode === 'repeat',
  repeatValidate.errors.join('; '));

console.log('\n' + (failed ? failed + ' тест(ов) провалено' : 'Все тесты пройдены'));
process.exit(failed ? 1 : 0);
