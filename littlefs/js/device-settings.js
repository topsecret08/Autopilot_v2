// Automatika PWA — настройки режима, датчиков и исполнителей из дашборда.
//
// Открывается кнопкой-шестерёнкой у блока дашборда (data-settings="…"):
//   sensors   — роли 1-Wire, резерв, датчики процесса, порог ТСА;
//   actuators — исполнительные устройства и состояние регулятора;
//   params    — реестр /api/param;
//   mode      — что нужно текущему режиму (docs/design/MODES_DATA_MATRIX.md).
//
// Правила интерфейса: HMI_INTERFACE_RULES.md (цели ≥ 48 px, один акцент,
// цвет дублируется словом, не глубже двух уровней) и DESIGN_SYSTEM.md
// (единицы, диапазон и шаг рядом со значением).
//
// Модуль не импортирует app.js: api/postJson/toast/escapeHtml приходят
// через init(), как в ux-v3.js.

const TEMP_ROLES = [
  ['cube', 'Куб'],
  ['column', 'Царга'],
  ['jacket', 'Рубашка'],
  ['tank', 'Бак'],
  ['tsa', 'ТСА'],
];

const SENSOR_DEVS = [
  ['pressure', 'Давление в колонне'],
  ['vacuum', 'Датчик вакуума'],
  ['level', 'Датчик уровня'],
  ['scale', 'Весы HX711'],
  ['tsa', 'Контроль ТСА'],
];

const ACTUATOR_DEVS = [
  ['reflux', 'Флегмовый клапан'],
  ['cooling', 'Насос охлаждения'],
  ['water_valve', 'Клапан воды'],
  ['vacuum_pump', 'Вакуумный насос'],
  ['stirrer', 'Мешалка'],
  ['doser', 'Дозатор'],
  ['valves', 'Клапаны фракций'],
];

// Минимальный набор режима повторяет hw_profile_rules.c, чтобы лист
// показывал ровно то, по чему прошивка принимает решение о готовности.
const MODES = [
  {
    id: 'distill', title: 'Дистилляция',
    temp: ['cube'], dev: [],
    functions: [
      'Разгон на полной мощности, затем рабочая',
      'Отключение нагрева по T стоп (95–99 °C)',
      'Вода выключается через 2 мин после стопа',
      'Периодический отбор голов',
      'Стоп по отказу датчика и по ТСА'
    ],
    settings: ['T стоп', 'T включения воды', 'Рабочая мощность', 'Гистерезис', 'Период клапана']
  },
  {
    id: 'rectify', title: 'Ректификация',
    temp: ['cube', 'column'], dev: ['reflux'],
    devAlt: ['reflux', 'valves'],
    functions: [
      'Работа на себя и стабилизация колонны',
      'Головы → тело → хвосты',
      'Автоотбор по температуре с паузой',
      'Авто ±ШИМ при уходе температуры',
      'Авария ТСА и контроль давления'
    ],
    settings: ['T стабилизации и Δ', 'T стоп (Tтек + 0.1…0.4)', 'Мощность разгона/рабочая', 'Скорость отбора / ФЧ', 'Таймер голов', 'Декремент', 'T хвостов']
  },
  {
    id: 'nbk', title: 'НБК',
    temp: ['cube', 'column'], dev: ['doser'],
    functions: [
      'Автоподача браги: ΔT, T верха, спиртуозность или давление',
      'Регулировка мощности при подаче',
      'Промывка колонны',
      'Стоп по T конца 98 °C в течение 5 мин',
      'Авария по давлению парогенератора'
    ],
    settings: ['Способ подачи', 'Целевая T или Δ', 'T конца', 'Период регулировки', 'Мощность', 'Мин/макс подача']
  },
  {
    id: 'vacuum', title: 'Вакуумная перегонка',
    temp: ['cube'], dev: ['vacuum', 'vacuum_pump'],
    functions: [
      'Пуск насоса до уставки вакуума',
      'Стабилизация вакуума и контроль утечки',
      'Блокировка нагрева без вакуума',
      'Сброс вакуума при остановке',
      'Отбор по T при пониженном давлении'
    ],
    settings: ['Уставка вакуума, мбар', 'Гистерезис', 'Макс. давление', 'Задержка аварии', 'Мощность', 'T отбора']
  },
  {
    id: 'double', title: 'Двойная / дробная',
    temp: ['cube'], dev: [],
    functions: [
      'До 7 фракций по T или объёму',
      'Переключение клапанов или фракционника',
      'Своя мощность и скорость на фракцию',
      'Пауза при отклонении T и возврат на пониженной скорости'
    ],
    settings: ['Список фракций', 'T конца фракции', 'Мощность/скорость', 'Ёмкость приёмника']
  },
  {
    id: 'beer', title: 'Пивоварение',
    temp: ['cube'], dev: [],
    functions: [
      'Ступенчатое затирание по шагам',
      'Mash-out и кипячение 60–90 мин',
      'Пауза насоса каждые 10 мин',
      'Автоохлаждение до уставки',
      'Защита от сухого хода и перегрева'
    ],
    settings: ['Шаги: T + минуты', 'Мощность нагрева', 'Гистерезис 0–10 °C', 'Допуск между датчиками', 'Таймаут датчика', 'PID']
  },
  {
    id: 'pvk', title: 'ПВК',
    temp: ['jacket'], dev: [],
    functions: [
      'Нагрев рубашки',
      'Предупреждение 109 °C, авария 110 °C',
      'Блокировка ТЭНа при минимальном уровне',
      'Мешалка и подпитка'
    ],
    settings: ['T рубашки', 'T продукта', 'Гистерезис', 'Максимальная T', 'Минимальный уровень']
  },
  {
    id: 'ferment', title: 'Брожение',
    temp: ['cube'], tempAlt: ['tank'], dev: [],
    functions: [
      'Профиль шагов: температура и дни',
      'Нагрев и охлаждение без одновременного включения',
      'Диацетиловая пауза',
      'Cold crash',
      'Ограничение по давлению в ЦКТ'
    ],
    settings: ['Шаги профиля', 'Гистерезис охлаждения 0.3 °C', 'Гистерезис нагрева 0.3 °C', 'Порог давления 0.02 бар', 'Лимиты температуры']
  },
];

const TAB_TITLES = {
  mode: 'Режим',
  sensors: 'Датчики',
  actuators: 'Исполнители',
  params: 'Параметры',
};

let ctx = null;
let modal = null;
let hw = null;
let cfg = null;
let paramData = null;
let activeTab = 'mode';
let modeId = null;
let bound = false;

function esc(value) {
  return ctx && ctx.escapeHtml ? ctx.escapeHtml(String(value)) : String(value);
}

function num(value, fallback = -1) {
  const n = Number(value);
  return Number.isFinite(n) ? n : fallback;
}

function deviceOn(key) {
  return !!(hw && hw.devices && hw.devices[key]);
}

function modeDef(id) {
  return MODES.find((m) => m.id === id) || MODES[0];
}

function modeStatus(id) {
  const list = (hw && Array.isArray(hw.modes)) ? hw.modes : [];
  return list.find((m) => m && m.id === id) || null;
}

// ------------------------------------------------------------------
// Разметка
// ------------------------------------------------------------------
function ensureModal() {
  if (modal) return modal;

  document.body.insertAdjacentHTML('beforeend', `
    <div id="device-settings" class="temp-modal device-settings" role="dialog"
         aria-modal="true" aria-hidden="true" aria-labelledby="ds-title">
      <div class="temp-sheet ds-sheet">
        <div class="temp-head">
          <div>
            <div id="ds-title" class="temp-title">Настройки</div>
            <div id="ds-sub" class="temp-sub">Оборудование и режим</div>
          </div>
          <button id="ds-close" class="temp-close" type="button" aria-label="Закрыть">✕</button>
        </div>
        <div class="ds-tabs" role="tablist" aria-label="Разделы настроек">
          ${Object.entries(TAB_TITLES).map(([id, title]) => `
            <button class="ds-tab" type="button" role="tab" data-ds-tab="${id}"
                    aria-selected="false" aria-controls="ds-body">${title}</button>
          `).join('')}
        </div>
        <div id="ds-body" class="ds-body" role="tabpanel" tabindex="-1"></div>
        <div class="temp-actions">
          <button id="ds-save" class="btn btn-primary" type="button">Сохранить</button>
          <button id="ds-cancel" class="btn btn-secondary" type="button">Отмена</button>
        </div>
      </div>
    </div>
  `);

  modal = document.getElementById('device-settings');

  const close = () => {
    modal.classList.remove('open');
    modal.setAttribute('aria-hidden', 'true');
    document.body.classList.remove('modal-open');
  };

  document.getElementById('ds-close')?.addEventListener('click', close);
  document.getElementById('ds-cancel')?.addEventListener('click', close);
  modal.addEventListener('click', (event) => {
    if (event.target === modal) close();
  });
  document.addEventListener('keydown', (event) => {
    if (event.key === 'Escape' && modal.classList.contains('open')) close();
  });

  modal.querySelectorAll('[data-ds-tab]').forEach((button) => {
    button.addEventListener('click', () => {
      activeTab = button.dataset.dsTab;
      renderBody();
    });
  });

  document.getElementById('ds-save')?.addEventListener('click', () => {
    if (activeTab === 'params') {
      close();
      return;
    }
    saveHardware();
  });

  return modal;
}

function renderTabs() {
  if (!modal) return;
  modal.querySelectorAll('[data-ds-tab]').forEach((button) => {
    const selected = button.dataset.dsTab === activeTab;
    button.classList.toggle('active', selected);
    button.setAttribute('aria-selected', selected ? 'true' : 'false');
  });
  const save = document.getElementById('ds-save');
  if (save) save.textContent = activeTab === 'params' ? 'Готово' : 'Сохранить';
}

function selectOptions(count, value) {
  let html = `<option value="-1"${value < 0 ? ' selected' : ''}>—</option>`;
  for (let i = 0; i < count; i++) {
    html += `<option value="${i}"${i === value ? ' selected' : ''}>Датчик ${i + 1}</option>`;
  }
  return html;
}

function tempRow(role, label, count) {
  const primary = num(hw?.temp?.[role], -1);
  const backup = num(hw?.temp_backup?.[role], -1);
  const red = hw?.temp_redundancy?.[role] || {};
  const note = backup >= 0
    ? `<div class="ds-note">Резерв: ${red.active === 'backup'
      ? 'активен (основной отказал)' : 'готов'}${red.bias_valid
      ? `, поправка ${Number(red.bias).toFixed(2)} °C` : ''}</div>`
    : '';
  return `
    <div class="ds-row">
      <div class="ds-row-title">${esc(label)}</div>
      <div class="ds-selects">
        <label class="ds-field">
          <span>Основной</span>
          <select class="input" data-ds-temp="${role}"
                  aria-label="${esc(label)}: основной датчик">
            ${selectOptions(count, primary)}
          </select>
        </label>
        <label class="ds-field">
          <span>Резерв</span>
          <select class="input" data-ds-temp-backup="${role}"
                  aria-label="${esc(label)}: резервный датчик">
            ${selectOptions(count, backup)}
          </select>
        </label>
      </div>
      ${note}
    </div>`;
}

function checkRow(prefix, key, label, on) {
  return `
    <label class="ds-check">
      <input type="checkbox" id="${prefix}-${key}"
             data-ds-dev="${key}" ${on ? 'checked' : ''}>
      <span>${esc(label)}</span>
    </label>`;
}

function renderMode() {
  const def = modeDef(modeId || (hw && hw.modes?.[0]?.id) || 'distill');
  modeId = def.id;
  const status = modeStatus(def.id);

  const hasTemp = (role) => num(hw?.temp?.[role], -1) >= 0 || num(hw?.temp_backup?.[role], -1) >= 0;
  const needTemps = (def.temp || []).map((role) => {
    const label = (TEMP_ROLES.find(([key]) => key === role) || [role, role])[1];
    const ok = hasTemp(role) || (def.tempAlt || []).some(hasTemp);
    return `<li class="${ok ? 'ds-ok' : 'ds-bad'}">${ok ? '✓' : '—'} Датчик: ${esc(label)} <span class="ds-word">${ok ? 'есть' : 'нет'}</span></li>`;
  }).join('');

  const needDevs = (def.dev || []).map((key) => {
    const label = (ACTUATOR_DEVS.find(([k]) => k === key) || SENSOR_DEVS.find(([k]) => k === key) || [key, key])[1];
    const altOk = (def.devAlt || [key]).some(deviceOn);
    const ok = def.devAlt ? altOk : deviceOn(key);
    return `<li class="${ok ? 'ds-ok' : 'ds-bad'}">${ok ? '✓' : '—'} ${esc(label)} <span class="ds-word">${ok ? 'есть' : 'нет'}</span></li>`;
  }).join('');

  const ready = status
    ? `<div class="ds-status ${status.ready ? 'ds-ok' : 'ds-bad'}">
         ${status.ready ? '✓ Режим готов к запуску' : `— Не готов: ${esc(status.reason || 'не хватает оборудования')}`}
       </div>`
    : '<div class="ds-note">Готовность режима проверяется по /api/hardware.</div>';

  return `
    <label class="ds-field ds-mode-select">
      <span>Режим</span>
      <select class="input" id="ds-mode">
        ${MODES.map((m) => `<option value="${m.id}"${m.id === def.id ? ' selected' : ''}>${esc(m.title)}</option>`).join('')}
      </select>
    </label>
    ${ready}
    <div class="ds-block">
      <div class="ds-block-title">Обязательные данные</div>
      <ul class="ds-list">${needTemps}${needDevs}</ul>
    </div>
    <div class="ds-block">
      <div class="ds-block-title">Функции режима</div>
      <ul class="ds-list">${def.functions.map((f) => `<li>${esc(f)}</li>`).join('')}</ul>
    </div>
    <div class="ds-block">
      <div class="ds-block-title">Что настраивается</div>
      <ul class="ds-list">${def.settings.map((s) => `<li>${esc(s)}</li>`).join('')}</ul>
    </div>
    <p class="hint">Полная матрица данных по режимам — docs/design/MODES_DATA_MATRIX.md.</p>`;
}

function renderSensors() {
  const count = Math.max(0, num(hw?.onewire_count, 0));
  const rows = TEMP_ROLES.map(([role, label]) => tempRow(role, label, count)).join('');
  const devs = SENSOR_DEVS.map(([key, label]) => checkRow('ds-sensor', key, label, deviceOn(key))).join('');
  const tsa = Number(cfg?.tsa_threshold_c ?? 55);

  return `
    <div class="ds-block">
      <div class="ds-block-title">Датчики температуры (1-Wire)</div>
      ${count > 0 ? rows : '<div class="ds-note">На шине нет датчиков: проверьте подключение.</div>'}
      <p class="hint">Основной и резервный не могут быть одним датчиком. Резерв включается при отказе основного.</p>
    </div>
    <div class="ds-block">
      <div class="ds-block-title">Датчики процесса</div>
      <div class="ds-checks">${devs}</div>
    </div>
    <div class="ds-block">
      <div class="ds-block-title">ТСА — защита от отсутствия охлаждения</div>
      <label class="ds-field">
        <span>Порог отключения нагрева, °C</span>
        <input class="input" id="ds-tsa" type="number" min="30" max="120" step="0.5" value="${tsa}">
      </label>
      <p class="hint">Если ТСА включена и её температура ≥ порога, нагрев отключается.</p>
    </div>`;
}

function renderActuators() {
  const devs = ACTUATOR_DEVS.map(([key, label]) => checkRow('ds-act', key, label, deviceOn(key))).join('');
  const outDev = Number(cfg?.out_dev ?? -1);
  const outName = outDev === 0 ? 'ШИМ' : outDev === 1 ? 'UART / РМЦ' : outDev === 2 ? 'Аналог 0–5 В' : 'не задан';
  const regReady = cfg?.regulator_ready ? 'готов' : (cfg?.regulator_error || 'не готов');

  return `
    <div class="ds-block">
      <div class="ds-block-title">Исполнители</div>
      <div class="ds-checks">${devs}</div>
      <p class="hint">Отключённый привод не участвует в режиме и не блокирует пуск.</p>
    </div>
    <div class="ds-block">
      <div class="ds-block-title">Регулятор мощности</div>
      <div class="ds-kv"><span>Выход</span><b>${esc(outName)}</b></div>
      <div class="ds-kv"><span>Состояние</span><b>${esc(regReady)}</b></div>
      <div class="ds-kv"><span>Режим управления</span><b>${cfg?.ctrl_mode === 0 ? 'ШИМ (вкл/выкл)' : 'PID'}</b></div>
      <p class="hint">Тип выхода и PID меняются в разделе «Диагностика → Приводы» и параметром power.</p>
    </div>`;
}

function renderParams() {
  const list = Array.isArray(paramData?.params) ? paramData.params : [];
  if (!list.length) return '<div class="ds-note">Параметры недоступны: нет связи или ключа.</div>';

  const rows = list.map((p) => {
    const decimals = Number.isFinite(Number(p.decimals)) ? Number(p.decimals) : 1;
    const value = Number(p.value);
    const shown = Number.isFinite(value) ? value.toFixed(decimals) : '—';
    const disabled = p.editable === 0 || p.editable === false;
    return `
      <div class="ds-param">
        <div class="ds-param-main">
          <div class="ds-row-title">${esc(p.label || p.id)}</div>
          <div class="ds-param-sub">${esc(p.unit || '')} · ${esc(p.min)}…${esc(p.max)}</div>
        </div>
        <div class="ds-param-value">${shown}<span>${esc(p.unit || '')}</span></div>
        <button class="btn btn-small btn-secondary" type="button"
                data-ds-param="${esc(p.id)}" ${disabled ? 'disabled' : ''}>
          ${disabled ? 'заблокирован' : 'Изменить'}
        </button>
      </div>`;
  }).join('');

  const locked = paramData?.running
    ? '<p class="hint">Процесс запущен: параметры с пометкой «только при остановке» недоступны.</p>'
    : '';

  return `
    <div class="ds-block">
      <div class="ds-block-title">Параметры отбора</div>
      ${rows}
      ${locked}
    </div>`;
}

function renderBody() {
  if (!modal) return;
  renderTabs();
  const body = document.getElementById('ds-body');
  if (!body) return;

  if (!hw && activeTab !== 'params') {
    body.innerHTML = '<div class="empty">Загрузка…</div>';
    return;
  }

  if (activeTab === 'mode') body.innerHTML = renderMode();
  else if (activeTab === 'sensors') body.innerHTML = renderSensors();
  else if (activeTab === 'actuators') body.innerHTML = renderActuators();
  else body.innerHTML = renderParams();

  const title = document.getElementById('ds-title');
  if (title) title.textContent = `Настройки · ${TAB_TITLES[activeTab]}`;
  const sub = document.getElementById('ds-sub');
  if (sub) {
    sub.textContent = activeTab === 'mode'
      ? 'Данные и функции режима'
      : activeTab === 'params'
        ? 'Значения из реестра параметров'
        : 'Роли датчиков и состав приводов';
  }

  body.querySelectorAll('[data-ds-param]').forEach((button) => {
    button.addEventListener('click', () => {
      if (!ctx || !ctx.editParam) return;
      const id = button.dataset.dsParam;
      modal.classList.remove('open');
      modal.setAttribute('aria-hidden', 'true');
      document.body.classList.remove('modal-open');
      ctx.editParam(id);
    });
  });

  const modeSelect = document.getElementById('ds-mode');
  if (modeSelect) {
    modeSelect.addEventListener('change', () => {
      modeId = modeSelect.value;
      renderBody();
    });
  }
}

// ------------------------------------------------------------------
// Данные
// ------------------------------------------------------------------
async function loadData() {
  if (!ctx) return;
  const [hwResp, cfgResp, paramResp] = await Promise.allSettled([
    ctx.api('/api/hardware'),
    ctx.api('/api/config'),
    ctx.api('/api/param')
  ]);

  hw = null;
  cfg = null;
  paramData = null;

  if (hwResp.status === 'fulfilled' && hwResp.value.ok) {
    hw = await hwResp.value.json().catch(() => null);
  }
  if (cfgResp.status === 'fulfilled' && cfgResp.value.ok) {
    cfg = await cfgResp.value.json().catch(() => null);
  }
  if (paramResp.status === 'fulfilled' && paramResp.value.ok) {
    paramData = await paramResp.value.json().catch(() => null);
  }
}

function selectedValue(selector) {
  const node = document.querySelector(selector);
  return node ? Number(node.value) : -1;
}

async function saveHardware() {
  if (!ctx || !ctx.postJson) return;

  // Шлём только то, что есть на активной вкладке: POST /api/hardware меняет
  // переданные ключи и не трогает остальные, поэтому сохранение исполнителей
  // не должно затирать карту датчиков (и наоборот).
  const payload = { devices: {} };
  const hasTempSelects = !!document.querySelector('[data-ds-temp="cube"]');

  if (hasTempSelects) {
    payload.temp = {};
    payload.temp_backup = {};
    for (const [role] of TEMP_ROLES) {
      const primary = selectedValue(`[data-ds-temp="${role}"]`);
      const backup = selectedValue(`[data-ds-temp-backup="${role}"]`);
      if (primary >= 0 && backup === primary) {
        ctx.toast(`Роль «${role}»: основной и резервный — один датчик`);
        return;
      }
      payload.temp[role] = primary;
      payload.temp_backup[role] = backup;
    }
  }

  for (const [key] of [...SENSOR_DEVS, ...ACTUATOR_DEVS]) {
    const node = document.querySelector(`[data-ds-dev="${key}"]`);
    if (node) payload.devices[key] = !!node.checked;
  }

  try {
    const saved = await ctx.postJson('/api/hardware', payload);
    if (!saved.ok) {
      ctx.toast(saved.status === 403
        ? 'Оборудование нельзя менять во время процесса'
        : 'Не удалось сохранить оборудование');
      return;
    }

    const tsaNode = document.getElementById('ds-tsa');
    if (tsaNode) {
      const tsa = Number(tsaNode.value);
      if (Number.isFinite(tsa) && tsa >= 30 && tsa <= 120) {
        await ctx.postJson('/api/config', { tsa_threshold_c: tsa });
      }
    }

    hw = await saved.json().catch(() => hw);
    ctx.toast('Оборудование сохранено');
    renderBody();
    if (ctx.onSaved) ctx.onSaved();
  } catch (_) {
    ctx.toast('Не удалось сохранить');
  }
}

// ------------------------------------------------------------------
// Публичное API
// ------------------------------------------------------------------
export function init(context) {
  ctx = context || null;
  if (bound) return;
  bound = true;

  document.addEventListener('click', (event) => {
    const trigger = event.target.closest('[data-settings]');
    if (!trigger) return;
    event.preventDefault();
    open(trigger.dataset.settings);
  });
}

export async function open(tab = 'mode') {
  ensureModal();
  activeTab = TAB_TITLES[tab] ? tab : 'mode';
  modal.classList.add('open');
  modal.setAttribute('aria-hidden', 'false');
  document.body.classList.add('modal-open');

  const body = document.getElementById('ds-body');
  if (body) body.innerHTML = '<div class="empty">Загрузка…</div>';
  renderTabs();

  await loadData();
  if (activeTab === 'mode' && hw?.modes?.length) {
    modeId = hw.modes[0].id;
  }
  renderBody();
  document.getElementById('ds-body')?.focus({ preventScroll: true });
}

export function close() {
  if (!modal) return;
  modal.classList.remove('open');
  modal.setAttribute('aria-hidden', 'true');
  document.body.classList.remove('modal-open');
}

export const MODE_DATA = MODES;
