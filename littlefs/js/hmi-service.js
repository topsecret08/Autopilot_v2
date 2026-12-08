// Прямой канал PWA ↔ сервис данных HMI.
//
// Контроллер не пересылает bulk-байты: GET /api/hmi/access отдаёт адрес и
// ключ сервиса HMI аутентифицированному клиенту, а этот модуль ходит в
// /api/hmi-storage уже напрямую. Ключ живёт только в памяти вкладки —
// ничего не пишем в localStorage.

export const HMI_ACCESS_PATH = '/api/hmi/access';
export const HMI_CHUNK_MAX = 16 * 1024;

export class HmiError extends Error {
  constructor(code, message, status = 0) {
    super(message || code);
    this.name = 'HmiError';
    this.code = code;
    this.status = status;
  }
}

export function normalizeBaseUrl(url) {
  return String(url || '').trim().replace(/\/+$/, '');
}

function apiHeaders(access, extra = {}) {
  const headers = Object.assign({ Accept: 'application/json' }, extra);
  if (access && access.apiKey) headers['X-API-Key'] = access.apiKey;
  return headers;
}

async function readErrorCode(response) {
  try {
    const data = await response.json();
    return String(data.code || data.error || data.reason || '').trim();
  } catch (_) {
    return '';
  }
}

/** Адрес и ключ сервиса HMI для текущей вкладки. */
export async function fetchHmiAccess({ apiKey = '', fetchImpl = fetch } = {}) {
  const headers = { Accept: 'application/json' };
  if (apiKey) headers['X-API-Key'] = apiKey;
  let response;
  try {
    response = await fetchImpl(HMI_ACCESS_PATH, { headers, cache: 'no-store' });
  } catch (_) {
    throw new HmiError('controller_unreachable', 'Контроллер недоступен');
  }
  if (!response.ok) {
    const code = (await readErrorCode(response)) || '';
    if (code) throw new HmiError(code, code, response.status);
    if (response.status === 401 || response.status === 403) {
      throw new HmiError('unauthorized', 'Нужен API-ключ контроллера', response.status);
    }
    throw new HmiError('hmi_access_failed', 'Не удалось получить доступ к HMI', response.status);
  }
  const data = await response.json();
  return {
    baseUrl: normalizeBaseUrl(data.base_url),
    apiKey: String(data.api_key || ''),
    authRequired: data.auth_required !== false,
  };
}

async function hmiFetch(access, path, options = {}, fetchImpl = fetch) {
  if (!access || !access.baseUrl) {
    throw new HmiError('hmi_service_not_configured', 'Сервис HMI не настроен');
  }
  let response;
  try {
    response = await fetchImpl(access.baseUrl + path, Object.assign({}, options, {
      headers: apiHeaders(access, options.headers || {}),
      cache: 'no-store',
    }));
  } catch (_) {
    throw new HmiError('hmi_unreachable', 'HMI недоступен по сети');
  }
  if (!response.ok) {
    /* HMI отдаёт машиночитаемый code (write_not_enabled, hmi_tf_not_ready…). */
    const code = (await readErrorCode(response)) || '';
    if (code) throw new HmiError(code, code, response.status);
    if (response.status === 401 || response.status === 403) {
      throw new HmiError('hmi_unauthorized', 'HMI отклонил ключ сервиса', response.status);
    }
    throw new HmiError('hmi_request_failed', 'Запрос к HMI не удался', response.status);
  }
  return response;
}

/** Построчный JSON (jsonl) из ответа HMI. Битые строки пропускаются. */
export function parseJsonl(text) {
  const rows = [];
  for (const line of String(text || '').split('\n')) {
    const trimmed = line.trim();
    if (!trimmed) continue;
    try {
      const row = JSON.parse(trimmed);
      if (row && typeof row === 'object') rows.push(row);
    } catch (_) { /* обрезанная/битая строка */ }
  }
  return rows;
}

/** Строки таблицы БД HMI (read-only export, allowlist на стороне HMI). */
export async function fetchTable(access, table = 'processes', { fetchImpl = fetch } = {}) {
  const path = `/api/hmi-storage/db/export?table=${encodeURIComponent(table)}&format=jsonl`;
  const response = await hmiFetch(access, path, {}, fetchImpl);
  return parseJsonl(await response.text());
}

/** Таблица БД HMI как CSV-текст (для скачивания). */
export async function fetchTableCsv(access, table = 'processes', { fetchImpl = fetch } = {}) {
  const path = `/api/hmi-storage/db/export?table=${encodeURIComponent(table)}&format=csv`;
  const response = await hmiFetch(access, path, {}, fetchImpl);
  return response.text();
}

/** Загрузка файла в writable-домен HMI: create → PUT chunks → commit. */
export async function uploadFile(access, file, {
  domain = 'recipes',
  name,
  onProgress,
  fetchImpl = fetch,
} = {}) {
  if (!file) throw new HmiError('file_required', 'Файл не выбран');
  const path = name || file.name;
  const query = new URLSearchParams({
    domain,
    path,
    size: String(file.size),
  });
  const created = await hmiFetch(access, `/api/hmi-storage/upload?${query}`, {
    method: 'POST',
  }, fetchImpl);
  const session = await created.json();
  const id = String(session.id || '');
  if (!id) throw new HmiError('upload_create_failed', 'HMI не выдал id сессии');
  const chunkMax = Math.min(Number(session.chunk_max) || HMI_CHUNK_MAX, HMI_CHUNK_MAX);
  let offset = Number(session.next_offset) || 0;

  while (offset < file.size) {
    const end = Math.min(offset + chunkMax, file.size);
    const chunk = file.slice(offset, end);
    const response = await hmiFetch(
      access,
      `/api/hmi-storage/upload/${encodeURIComponent(id)}?offset=${offset}`,
      { method: 'PUT', body: chunk, headers: { 'Content-Type': 'application/octet-stream' } },
      fetchImpl
    );
    const progress = await response.json();
    let next = Number(progress.next_offset);
    if (!Number.isFinite(next) || next <= offset) next = end;
    if (next > file.size) next = file.size;
    offset = next;
    if (typeof onProgress === 'function') onProgress(offset, file.size);
  }

  const committed = await hmiFetch(
    access,
    `/api/hmi-storage/upload/${encodeURIComponent(id)}`,
    { method: 'POST' },
    fetchImpl
  );
  return committed.json();
}
