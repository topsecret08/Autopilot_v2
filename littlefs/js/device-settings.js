// Autopilot PWA — настройки режима, датчиков и исполнителей из дашборда.
//
// Открывается кнопкой-шестерёнкой у блока дашборда (data-settings="…"):
//   mode      — что нужно текущему режиму (docs/design/MODES_DATA_MATRIX.md);
//   sensors   — роли 1-Wire, резерв, датчики процесса, порог ТСА;
//   actuators — исполнительные устройства и состояние регулятора;
//   params    — реестр /api/param.
//
// MODE_DATA — единственный список режимов: из него же дашборд строит плитки,
// поэтому набор режимов в листе и на дашборде совпадает с /api/hardware.
//
// Правила интерфейса: HMI_INTERFACE_RULES.md (цели ≥ 48 px, один акцент,
// цвет дублируется словом) и DESIGN_SYSTEM.md (единицы и диапазон рядом).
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

// Обязательный набор режима повторяет hw_profile_rules.c, чтобы лист
// показывал ровно то, по чему прошивка принимает решение о готовности.
// temp/dev — обязательные роли, tempAlt/devAlt — равнозначная замена.
export const MODE_DATA = [
  {
    id: 'distill', title: 'Дистилляция',
    svg: '<path d="M16 58h64v12a6 6 0 0 1-6 6H22a6 6 0 0 1-6-6z"/><path d="M24 58c0-16 12-24 24-24s24 8 24 24"/><path d="M48 34V18c0-4 8-6 16-6"/><path d="M64 12v8"/>',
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
    svg: '<rect x="36" y="14" width="18" height="56" rx="6"/><path d="M45 14c0-6 12-6 18-10"/><path d="M54 22h14M54 22v6M68 22v8"/><circle cx="72" cy="40" r="6"/><path d="M36 74h18M30 80h30"/>',
    temp: ['cube', 'column'], dev: ['reflux'], devAlt: ['reflux', 'valves'],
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
    svg: '<rect x="38" y="10" width="20" height="60" rx="8"/><path d="M48 70v10M36 80h24"/><path d="M58 22h16v12"/><path d="M24 50h14M24 58h14"/>',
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
    svg: '<path d="M30 14h30v22"/><path d="M28 36h34v38a6 6 0 0 1-6 6H34a6 6 0 0 1-6-6z"/><path d="M22 80h44M42 46h4"/><circle cx="76" cy="62" r="8"/><path d="M68 62h-6"/>',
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
    svg: '<path d="M22 32h22v20a11 11 0 0 1-22 0z"/><path d="M22 40h22M33 32v-8"/><path d="M58 24h18v26a9 9 0 0 1-18 0z"/><path d="M58 32h18"/><path d="M67 52v12M61 64h12"/>',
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
    svg: '<path d="M34 18h28v12c10 4 12 14 12 26 0 14-6 22-26 22s-26-8-26-22c0-12 2-22 12-26z"/><path d="M34 30h28"/><path d="M48 80v6M40 86h16"/>',
    temp: ['cube'], tempAlt: ['tank'], dev: [],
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
    svg: '<rect x="22" y="18" width="52" height="46" rx="6"/><path d="M22 40h52"/><path d="M34 52h28M34 58h20"/><path d="M48 64v12M38 80h20"/>',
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
    svg: '<rect x="28" y="26" width="40" height="50" rx="10"/><path d="M28 40h40"/><path d="M48 14v12"/><circle cx="40" cy="54" r="4"/><circle cx="57" cy="65" r="3"/><path d="M38 76h20"/>',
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

const TABS = {
  mode: { title: 'Режим', sub: 'Данные и функции режима', save: 'Закрыть', render: renderMode },
  sensors: { title: 'Датчики', sub: 'Роли датчиков и порог ТСА', save: 'Сохранить', render: renderSensors },
  actuators: { title: 'Исполнители', sub: 'Состав приводов и регулятор', save: 'Сохранить', render: renderActuators },
  params: { title: 'Параметры', sub: 'Значения из реестра параметров', save: 'Готово', render: renderParams },
};

const LABELS = new Map([...TEMP_ROLES, ...SENSOR_DEVS, ...ACTUATOR_DEVS]);

let ctx = null;
let modal = null;
let hw = null;
let cfg = null;
let paramData = null;
let diagSensors = [];
let ntcData = null;
let ntcLoading = false;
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

function labelOf(key) {
  return LABELS.get(key) || key;
}

function hasTemp(role) {
  const source = num(hw?.temp_src?.[role], 0);
  const onewire = num(hw?.temp?.[role], -1) >= 0 ||
    num(hw?.temp_backup?.[role], -1) >= 0;
  const ntc = num(hw?.temp_ntc?.[role], -1) >= 0 ||
    num(hw?.temp_ntc_backup?.[role], -1) >= 0;
  if (source === 0) return onewire;
  if (source === 1 || source === 2) return onewire || ntc;
  return false;
}

function deviceOn(key) {
  return !!(hw && hw.devices && hw.devices[key]);
}

function modeDef(id) {
  return MODE_DATA.find((m) => m.id === id) || MODE_DATA[0];
}

function modeStatus(id) {
  const list = Array.isArray(hw?.modes) ? hw.modes : [];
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
          ${Object.entries(TABS).map(([id, tab]) => `
            <button class="ds-tab" type="button" role="tab" data-ds-tab="${id}"
                    aria-selected="false" aria-controls="ds-body">${tab.title}</button>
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

  document.getElementById('ds-close')?.addEventListener('click', close);
  document.getElementById('ds-cancel')?.addEventListener('click', close);
  document.getElementById('ds-save')?.addEventListener('click', save);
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

  return modal;
}

function renderTabs() {
  modal.querySelectorAll('[data-ds-tab]').forEach((button) => {
    const selected = button.dataset.dsTab === activeTab;
    button.classList.toggle('active', selected);
    button.setAttribute('aria-selected', selected ? 'true' : 'false');
  });
  const saveBtn = document.getElementById('ds-save');
  if (saveBtn) saveBtn.textContent = TABS[activeTab].save;
}

function renderHeader() {
  const tab = TABS[activeTab];
  if (!tab) return;
  const title = document.getElementById('ds-title');
  if (title) title.textContent = `Настройки · ${tab.title}`;
  const sub = document.getElementById('ds-sub');
  if (sub) sub.textContent = tab.sub;
}

function selectOptions(count, value, sensors = []) {
  const byIdx = new Map((Array.isArray(sensors) ? sensors : []).map((s) => [Number(s.idx), s]));
  let html = `<option value="-1"${value < 0 ? ' selected' : ''}>—</option>`;
  for (let i = 0; i < count; i++) {
    const s = byIdx.get(i);
    const addr = s && s.address ? ` · ${s.address}` : '';
    const t = Number(s && s.temp);
    const temp = Number.isFinite(t) && t > -100 ? ` · ${t.toFixed(1)} °C` : '';
    html += `<option value="${i}"${i === value ? ' selected' : ''}>Датчик ${i + 1}${addr}${temp}</option>`;
  }
  return html;
}


function ntcSelectOptions(value) {
  let html = '<option value="-1"' + (value < 0 ? ' selected' : '') + '>—</option>';
  for (let i = 0; i < 8; i++) {
    const raw = Array.isArray(ntcData?.c) ? ntcData.c[i] : null;
    const temp = raw !== null && raw !== undefined && Number.isFinite(Number(raw))
      ? ' · ' + Number(raw).toFixed(1) + ' °C' : '';
    html += '<option value="' + i + '"' + (i === value ? ' selected' : '') +
      '>NTC / ADS1115 · канал ' + (i + 1) + temp + '</option>';
  }
  return html;
}

function tempRow(role, label, count) {
  const primary = num(hw?.temp?.[role], -1);
  const backup = num(hw?.temp_backup?.[role], -1);
  const ntc = num(hw?.temp_ntc?.[role], -1);
  const ntcBackup = num(hw?.temp_ntc_backup?.[role], -1);
  const configuredSource = num(hw?.temp_src?.[role], 0);
  const source = configuredSource === 1 || configuredSource === 2
    ? configuredSource : 0;
  const red = hw?.temp_redundancy?.[role] || {};
  const activeIdx = num(red.active_index, -1);
  const activeSource = red.active_source === 'ntc'
    ? (activeIdx >= 0 ? 'NTC · канал ' + (activeIdx + 1) : 'NTC')
    : red.active_source === 'onewire'
      ? (activeIdx >= 0 ? 'DS18B20 · датчик ' + (activeIdx + 1) : 'DS18B20')
      : 'ожидание первого достоверного измерения';
  const fallbackState = red.active_source === 'none'
    ? 'нет подтверждённого источника'
    : (red.active === 'backup'
      ? 'резервный источник используется'
      : 'основной источник');

  return '<div class="ds-row ds-temp-role">' +
    '<div class="ds-row-title">' + esc(label) + '</div>' +
    '<label class="ds-field"><span>Приоритетный тип датчика</span>' +
      '<select class="input" data-ds-temp-src="' + role + '" aria-label="' + esc(label) + ': приоритетный тип">' +
        '<option value="0"' + (source === 0 ? ' selected' : '') + '>Не выбран · legacy</option>' +
        '<option value="1"' + (source === 1 ? ' selected' : '') + '>DS18B20 · 1-Wire</option>' +
        '<option value="2"' + (source === 2 ? ' selected' : '') + '>NTC · ADS1115</option>' +
      '</select></label>' +
    '<div class="ds-selects">' +
      '<label class="ds-field"><span>DS18B20 · канал</span>' +
        '<select class="input" data-ds-temp="' + role + '" aria-label="' + esc(label) + ': DS18B20">' +
          selectOptions(count, primary, diagSensors) + '</select></label>' +
      '<label class="ds-field"><span>DS18B20 · резерв</span>' +
        '<select class="input" data-ds-temp-backup="' + role + '" aria-label="' + esc(label) + ': резерв DS18B20">' +
          selectOptions(count, backup, diagSensors) + '</select></label>' +
      '<label class="ds-field"><span>NTC · канал</span>' +
        '<select class="input" data-ds-temp-ntc="' + role + '" aria-label="' + esc(label) + ': NTC">' +
          ntcSelectOptions(ntc) + '</select></label>' +
      '<label class="ds-field"><span>NTC · резерв</span>' +
        '<select class="input" data-ds-temp-ntc-backup="' + role + '" aria-label="' + esc(label) + ': резерв NTC">' +
          ntcSelectOptions(ntcBackup) + '</select></label>' +
    '</div>' +
    '<div class="ds-note">Активный датчик: ' + esc(activeSource) + ' · ' + esc(fallbackState) +
      (red.bias_valid ? ' · поправка резерва ' + Number(red.bias).toFixed(2) + ' °C' : '') +
    '</div></div>';
}

function checkRow(key, label, on) {
  return `
    <label class="ds-check">
      <input type="checkbox" data-ds-dev="${key}" ${on ? 'checked' : ''}>
      <span>${esc(label)}</span>
    </label>`;
}

function checkRows(list) {
  return list.map(([key, label]) => checkRow(key, label, deviceOn(key))).join('');
}

function readinessList(items) {
  return `<ul class="ds-list">${items.map(([label, ok]) => `
    <li class="${ok ? 'ds-ok' : 'ds-bad'}">${ok ? '✓' : '—'} ${esc(label)}
      <span class="ds-word">${ok ? 'есть' : 'нет'}</span></li>`).join('')}</ul>`;
}

function renderMode() {
  const def = modeDef(modeId || hw?.modes?.[0]?.id || MODE_DATA[0].id);
  modeId = def.id;
  const status = modeStatus(def.id);

  const tempsOut = (def.temp || []).map((role) => [
    `Датчик: ${labelOf(role)}`,
    hasTemp(role) || (def.tempAlt || []).some(hasTemp)
  ]);
  const devsOut = (def.dev || []).map((key) => [
    labelOf(key),
    (def.devAlt || [key]).some(deviceOn)
  ]);

  const ready = status
    ? `<div class="ds-status ${status.ready ? 'ds-ok' : 'ds-bad'}">${
      status.ready
        ? '✓ Режим готов к запуску'
        : `— Не готов: ${esc(status.reason || 'не хватает оборудования')}`}</div>`
    : '<div class="ds-note">Готовность режима проверяется по /api/hardware.</div>';

  return `
    <label class="ds-field ds-mode-select">
      <span>Режим</span>
      <select class="input" id="ds-mode">
        ${MODE_DATA.map((m) => `<option value="${m.id}"${m.id === def.id ? ' selected' : ''}>${esc(m.title)}</option>`).join('')}
      </select>
    </label>
    ${ready}
    <div class="ds-block">
      <div class="ds-block-title">Обязательные данные</div>
      ${readinessList([...tempsOut, ...devsOut])}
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



function ntcFreshCount(fallback = hw?.ntc_online) {
  if (ntcData && Array.isArray(ntcData.c)) {
    return ntcData.c.filter((value) =>
      value !== null && value !== undefined && Number.isFinite(Number(value))
    ).length;
  }
  return Math.max(0, num(fallback, 0));
}

function ntcDiagnosticsMarkup() {
  if (!ntcData || !Array.isArray(ntcData.c))
    return '<div class="ds-note" data-ntc-loading>' +
      (ntcLoading ? 'Проверка каналов NTC…' : 'Диагностика NTC недоступна') + '</div>';

  return ntcData.c.map((raw, idx) => {
    const valid = raw !== null && raw !== undefined && Number.isFinite(Number(raw));
    const present = Array.isArray(ntcData.present) && ntcData.present[idx] === 1;
    const value = valid ? Number(raw).toFixed(2) + ' °C' : 'нет данных';
    return '<div class="ds-kv" data-ntc-channel="' + idx + '"><span>NTC · канал ' +
      (idx + 1) + ' · ' + (present || valid ? 'измерение доступно' : 'нет достоверного измерения') +
      '</span><b>' + value + '</b></div>';
  }).join('');
}

function loadNtcDiagnostics() {
  if (!ctx || ntcLoading || ntcData !== null) return;
  ntcLoading = true;
  ctx.api('/api/ntc').then(async (response) => {
    if (!response.ok) return null;
    return response.json().catch(() => null);
  }).then((data) => {
    ntcData = data || {};
  }).catch(() => {
    ntcData = {};
  }).finally(() => {
    ntcLoading = false;
    if (activeTab === 'sensors' && modal?.classList.contains('open')) {
      const diag = modal.querySelector('#ds-ntc-diagnostics');
      if (diag) diag.innerHTML = ntcDiagnosticsMarkup();
      const count = modal.querySelector('[data-ntc-fresh-count]');
      if (count) count.textContent = String(ntcFreshCount());
      modal.querySelectorAll('[data-ds-temp-ntc], [data-ds-temp-ntc-backup]')
        .forEach((select) => {
          const selected = Number(select.value);
          select.innerHTML = ntcSelectOptions(selected);
          select.value = String(selected);
        });
    }
  });
}

function renderSensors() {
  const count = Math.max(0, num(hw?.onewire_count, 0));
  const ntcDevices = Math.max(0, num(hw?.ntc_devices, 0));
  const ntcOnline = Math.max(0, num(hw?.ntc_online, 0));
  const ntcFresh = ntcFreshCount(ntcOnline);
  const tsa = Number(cfg?.tsa_threshold_c ?? 55);
  if (ntcData === null) loadNtcDiagnostics();
  const found = Array.isArray(diagSensors) && diagSensors.length
    ? diagSensors.map((s) => {
        const idx = Number(s.idx);
        const t = Number(s.temp);
        const temp = Number.isFinite(t) && t > -100 ? t.toFixed(1) + ' °C' : 'нет данных';
        return '<div class="ds-kv"><span>DS18B20 · датчик ' + (idx + 1) + ' · ' +
          esc(s.address || '—') + '</span><b>' + temp + '</b></div>';
      }).join('')
    : '<div class="ds-note">DS18B20 не найдены. Проверьте шину 1-Wire и подтяжку 4,7 кОм.</div>';
  const ntcRows = ntcDiagnosticsMarkup();

  return '<div class="ds-block">' +
      '<div class="ds-block-title">Состояние измерительных модулей</div>' +
      '<div class="ds-kv"><span>DS18B20 · устройств</span><b>' + count + '</b></div>' +
      '<div class="ds-kv"><span>ADS1115 · модулей NTC</span><b>' +
        (ntcData && Number.isFinite(Number(ntcData.devices)) ? ntcData.devices : ntcDevices) +
        ' / 2</b></div>' +
      '<div class="ds-kv"><span>NTC · свежих каналов</span><b data-ntc-fresh-count>' + ntcFresh + '</b></div>' +
      '<p class="ds-note">Канал считается доступным только при получении корректного температурного значения. Наличие ADS1115 само по себе не подтверждает исправность терморезистора.</p>' +
    '</div>' +
    '<div class="ds-block"><div class="ds-block-title">Проверка 8 каналов NTC</div>' +
      '<div id="ds-ntc-diagnostics">' + ntcRows + '</div>' +
    '</div>' +
    '<div class="ds-block"><div class="ds-block-title">Найденные DS18B20</div>' + found + '</div>' +
    '<div class="ds-block">' +
      '<div class="ds-block-title">Температурные роли и резервирование</div>' +
      TEMP_ROLES.map(([role, label]) => tempRow(role, label, count)).join('') +
      '<p class="hint">Для каждой роли задайте приоритетный тип и каналы DS18B20/NTC. При отказе основного источника контроллер использует доступный резерв и фиксирует переключение в журнале.</p>' +
    '</div>' +
    '<div class="ds-block"><div class="ds-block-title">Датчики процесса</div>' +
      '<div class="ds-checks">' + checkRows(SENSOR_DEVS) + '</div></div>' +
    '<div class="ds-block"><div class="ds-block-title">ТСА — защита от отсутствия охлаждения</div>' +
      '<label class="ds-field"><span>Порог отключения нагрева, °C</span>' +
        '<input class="input" id="ds-tsa" type="number" min="30" max="120" step="0.5" value="' + tsa + '">' +
      '</label>' +
      '<p class="hint">Если ТСА включена и её температура ≥ порога, нагрев отключается.</p></div>';
}


function renderActuators() {
  const outDev = Number(cfg?.out_dev ?? -1);
  const outName = outDev === 0 ? 'ШИМ' : outDev === 1 ? 'UART / РМЦ' : outDev === 2 ? 'Аналог 0–5 В' : 'не задан';
  const regReady = cfg?.regulator_ready ? 'готов' : (cfg?.regulator_error || 'не готов');

  return `
    <div class="ds-block">
      <div class="ds-block-title">Исполнители</div>
      <div class="ds-checks">${checkRows(ACTUATOR_DEVS)}</div>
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
  if (!list.length) return '<div class="ds-note">Параметры недоступны: нет связи.</div>';

  const rows = list.map((p) => {
    const decimals = Number.isFinite(Number(p.decimals)) ? Number(p.decimals) : 1;
    const value = Number(p.value);
    const shown = Number.isFinite(value) ? value.toFixed(decimals) : '—';
    const disabled = !p.editable;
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

  return `
    <div class="ds-block">
      <div class="ds-block-title">Параметры отбора</div>
      ${rows}
      ${paramData?.running ? '<p class="hint">Процесс запущен: параметры с пометкой «только при остановке» недоступны.</p>' : ''}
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

  const tab = TABS[activeTab];
  body.innerHTML = tab.render();
  renderHeader();

  body.querySelectorAll('[data-ds-param]').forEach((button) => {
    button.addEventListener('click', () => {
      close();
      ctx?.editParam?.(button.dataset.dsParam);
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
// Данные и сохранение
// ------------------------------------------------------------------
async function loadData() {
  if (!ctx) return;
  hw = null;
  cfg = null;
  paramData = null;
  diagSensors = [];
  ntcData = null;
  ntcLoading = false;

  const [hwResp, cfgResp, paramResp, diagResp] = await Promise.allSettled([
    ctx.api('/api/hardware'),
    ctx.api('/api/config'),
    ctx.api('/api/param'),
    ctx.api('/api/diag/sensors')
  ]);

  const read = async (result) => (
    result.status === 'fulfilled' && result.value.ok
      ? result.value.json().catch(() => null)
      : null
  );

  let diag = null;
  [hw, cfg, paramData, diag] = await Promise.all([
    read(hwResp), read(cfgResp), read(paramResp), read(diagResp)
  ]);
  diagSensors = Array.isArray(diag) ? diag : [];
}

function selectedValue(selector) {
  const node = document.querySelector(selector);
  return node ? Number(node.value) : -1;
}

function checkedValue(key) {
  return !!document.querySelector(`[data-ds-dev="${key}"]`)?.checked;
}

// Собираем только поля активной вкладки: POST /api/hardware меняет переданные
// ключи, поэтому сохранение приводов не должно затирать карту датчиков.
function collectPayload() {
  if (activeTab === 'sensors') {
    const payload = {
      temp: {}, temp_backup: {}, temp_ntc: {}, temp_ntc_backup: {},
      temp_src: {}, devices: {}
    };
    for (const [role, label] of TEMP_ROLES) {
      const primary = selectedValue('[data-ds-temp="' + role + '"]');
      const backup = selectedValue('[data-ds-temp-backup="' + role + '"]');
      const ntc = selectedValue('[data-ds-temp-ntc="' + role + '"]');
      const ntcBackup = selectedValue('[data-ds-temp-ntc-backup="' + role + '"]');
      const source = selectedValue('[data-ds-temp-src="' + role + '"]');
      if (primary >= 0 && primary === backup) {
        return { error: 'Роль «' + label + '»: DS18B20 основной и резервный совпадают' };
      }
      if (ntc >= 0 && ntc === ntcBackup) {
        return { error: 'Роль «' + label + '»: NTC основной и резервный совпадают' };
      }
      if (source !== 0 && source !== 1 && source !== 2) {
        return { error: 'Роль «' + label + '»: недопустимый тип датчика' };
      }
      payload.temp[role] = primary;
      payload.temp_backup[role] = backup;
      payload.temp_ntc[role] = ntc;
      payload.temp_ntc_backup[role] = ntcBackup;
      payload.temp_src[role] = source;
    }
    for (const [key] of SENSOR_DEVS) payload.devices[key] = checkedValue(key);
    return { payload };
  }

  if (activeTab === 'actuators') {
    const devices = {};
    for (const [key] of ACTUATOR_DEVS) devices[key] = checkedValue(key);
    return { payload: { devices } };
  }

  return {}; // режим и параметры сохраняются своими запросами
}

async function save() {
  if (!ctx || !ctx.postJson) return;

  const { payload, error } = collectPayload();
  if (!payload) {
    if (error) ctx.toast(error);
    else close();
    return;
  }

  try {
    const response = await ctx.postJson('/api/hardware', payload);
    if (!response.ok) {
      ctx.toast(response.status === 403
        ? 'Оборудование нельзя менять во время процесса'
        : 'Не удалось сохранить оборудование');
      return;
    }

    const tsa = Number(document.getElementById('ds-tsa')?.value);
    if (activeTab === 'sensors' && Number.isFinite(tsa) && tsa >= 30 && tsa <= 120) {
      await ctx.postJson('/api/config', { tsa_threshold_c: tsa });
    }

    hw = await response.json().catch(() => hw);
    ntcData = null;
    ctx.toast('Оборудование сохранено');
    renderBody();
    ctx.onSaved?.();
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
  activeTab = TABS[tab] ? tab : 'mode';
  modal.classList.add('open');
  modal.setAttribute('aria-hidden', 'false');
  document.body.classList.add('modal-open');

  const body = document.getElementById('ds-body');
  if (body) body.innerHTML = '<div class="empty">Загрузка…</div>';
  renderTabs();
  renderHeader();

  await loadData();
  if (activeTab === 'mode' && hw?.modes?.length) modeId = hw.modes[0].id;
  renderBody();
  body?.focus({ preventScroll: true });
}

export function close() {
  if (!modal) return;
  modal.classList.remove('open');
  modal.setAttribute('aria-hidden', 'true');
  document.body.classList.remove('modal-open');
}
