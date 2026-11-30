// Разбор ответа GET /api/storage/status для всех клиентов PWA.
// Модуль только нормализует capability-контракт: сетевых запросов здесь нет.

function asObject(value) {
  return value && typeof value === 'object' && !Array.isArray(value) ? value : {};
}

function asBool(value) {
  return value === true || value === 1 || value === 'true';
}

function bulkAvailable(value) {
  if (typeof value === 'string') return value.toLowerCase() === 'available';
  if (asObject(value)) return asBool(value.available) || value.status === 'available';
  return asBool(value);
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
  ].filter(Boolean);
}
