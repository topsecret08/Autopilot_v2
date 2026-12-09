// Разбор ответа GET /api/storage/status для всех клиентов PWA.
// Модуль только нормализует capability-контракт: сетевых запросов здесь нет.

function asObject(value) {
  return value && typeof value === 'object' && !Array.isArray(value) ? value : {};
}

function asBool(value) {
  return value === true || value === 1 || value === 'true';
}

function asNumber(value) {
  const n = Number(value);
  return Number.isFinite(n) && n > 0 ? n : 0;
}

function bulkAvailable(value) {
  if (typeof value === 'string') return value.toLowerCase() === 'available';
  if (asObject(value)) return asBool(value.available) || value.status === 'available';
  return asBool(value);
}

/** Возможности сервиса HMI из data_service.hmi_capabilities. */
function normalizeHmiCaps(value) {
  const caps = asObject(value);
  return {
    probed: asBool(caps.probed),
    version: asNumber(caps.version),
    status: String(caps.status || ''),
    sdReady: asBool(caps.hmi_sd_ready),
    fileRead: asBool(caps.file_read),
    fileWrite: asBool(caps.file_write),
    manifest: asBool(caps.manifest),
    logs: asBool(caps.logs),
    dbExport: asBool(caps.db_export),
    dbBackup: asBool(caps.db_backup),
    bulkTransfer: asBool(caps.bulk_transfer),
    bulkImport: asBool(caps.bulk_import),
    writeEnabled: asBool(caps.write_enabled),
    authRequired: asBool(caps.auth_required),
    freeKb: asNumber(caps.free_kb),
    totalKb: asNumber(caps.total_kb),
    truncated: asBool(caps.truncated),
    probedAtMs: asNumber(caps.probed_at_ms),
    ageMs: asNumber(caps.age_ms),
  };
}

/** Нормализует ответ /api/storage/status в безопасную структуру для UI. */
export function parseStorageStatus(payload) {
  const data = asObject(payload);
  const caps = asObject(data.capabilities);
  const service = asObject(data.data_service);
  const auth = asObject(service.auth);

  return {
    owner: String(data.storage_owner || service.owner || 'unknown'),
    migrated: asBool(data.storage_migrated_to_hmi),
    controllerLocalSd: asBool(caps.controller_local_sd),
    controllerDb: asBool(caps.controller_db),
    hmiTfOwner: asBool(caps.hmi_tf_owner),
    hmiCanControl: asBool(caps.hmi_can_control),
    dataService: String(caps.hmi_data_service || service.status || 'unknown'),
    transport: String(service.transport || caps.hmi_data_service_transport || ''),
    bulkAvailable: bulkAvailable(caps.bulk_transfer),
    bulkRaw: caps.bulk_transfer === undefined ? null : caps.bulk_transfer,
    status: String(service.status || 'unknown'),
    reason: String(service.reason || data.reason || ''),
    baseUrl: String(service.base_url || ''),
    auth: typeof service.auth === 'string'
      ? { type: service.auth, required: asBool(service.auth) }
      : { type: String(auth.type || ''), required: asBool(auth.required) },
    hmiCapabilities: normalizeHmiCaps(service.hmi_capabilities),
    sourceOfTruth: String(data.source_of_truth || ''),
  };
}

/** Короткая подпись состояния хранилища для строк/карточек. */
export function storageStatusLabel(info) {
  if (!info) return 'Хранилище: нет данных';
  if (!info.migrated && info.owner !== 'hmi_tf') {
    return `Хранилище: ${info.owner} · ожидается HMI TF`;
  }
  if (info.bulkAvailable) {
    return `HMI TF · ${info.transport || 'wifi'} · данные доступны`;
  }
  return `HMI TF · сервис недоступен${info.reason ? `: ${info.reason}` : ''}`;
}

function yesNo(value) {
  return value ? 'да' : 'нет';
}

function sizeLabel(kb) {
  if (kb >= 1024 * 1024) return `${(kb / 1024 / 1024).toFixed(1)} ГБ`;
  if (kb >= 1024) return `${Math.round(kb / 1024)} МБ`;
  return `${kb} КБ`;
}

function ageLabel(ms) {
  if (!(ms > 0)) return '';
  if (ms < 1000) return `${Math.round(ms)} мс`;
  if (ms < 60000) return `${Math.round(ms / 1000)} с`;
  if (ms < 3600000) return `${Math.round(ms / 60000)} мин`;
  return `${Math.round(ms / 3600000)} ч`;
}

/** Строки про возможности сервиса HMI (data_service.hmi_capabilities). */
function hmiCapabilityLines(caps, baseUrl) {
  if (!caps || !caps.probed) {
    return baseUrl ? ['Сервис HMI: endpoint задан, возможности не получены'] : [];
  }
  const lines = [
    `Сервис HMI: ${caps.version ? `v${caps.version}` : 'версия ?'} · ${caps.status || '—'} · TF ${caps.sdReady ? 'готова' : 'не готова'}`,
    ageLabel(caps.ageMs) ? `Проба: ${ageLabel(caps.ageMs)} назад` : '',
    caps.truncated ? 'HMI: ответ обрезан, часть флагов может быть неполной' : '',
    `HMI файлы: чтение — ${yesNo(caps.fileRead)}, запись — ${yesNo(caps.fileWrite)}, manifest — ${yesNo(caps.manifest)}, логи — ${yesNo(caps.logs)}`,
    `HMI БД: export — ${yesNo(caps.dbExport)}, backup — ${yesNo(caps.dbBackup)}`,
    `HMI bulk: transfer — ${yesNo(caps.bulkTransfer)}, import — ${yesNo(caps.bulkImport)}, запись ${caps.writeEnabled ? 'включена' : 'выключена'}`,
    `HMI auth: ${caps.authRequired ? 'обязательна' : 'не требуется'}`,
  ];
  if (caps.totalKb > 0) {
    lines.push(`HMI TF: свободно ${sizeLabel(caps.freeKb)} из ${sizeLabel(caps.totalKb)}`);
  }
  return lines;
}

/** Развёрнутая подпись для страницы диагностики. */
export function storageStatusLines(info) {
  if (!info) return ['Хранилище: нет ответа /api/storage/status'];
  return [
    `Владелец: ${info.owner}`,
    `Источник данных: ${info.sourceOfTruth || '—'}`,
    `Bulk-передача: ${info.bulkAvailable ? 'доступна' : 'недоступна'}`,
    `Транспорт: ${info.transport || '—'}`,
    `CAN control: ${info.hmiCanControl ? 'готов' : 'нет'}`,
    `Статус сервиса: ${info.status}`,
    info.reason ? `Причина: ${info.reason}` : '',
    info.baseUrl ? `Data service: ${info.baseUrl}` : '',
    ...hmiCapabilityLines(info.hmiCapabilities, info.baseUrl),
  ].filter(Boolean);
}
