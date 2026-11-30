# HMI TF Data Service Contract (draft for PR C)

Status: **draft, PR D in progress**. Purpose: define the contract for moving content/logs/history/backup ownership to HMI TF while keeping the controller as IO/CAN node.

Implementation status:
- Controller discovery bridge landed (`/api/storage/status` + configurable `hmi_data_service_base_url`).
- HMI skeleton landed: `GET /api/hmi-storage/status`, `GET /api/hmi-storage/manifest`, `GET /api/hmi-storage/file?domain=&path=&offset=&len=` (read-only, domain allowlist, path traversal guard, 16KB chunk cap, X-HMI-File-Size/Offset/Length headers, auth-gated when key configured; Wi-Fi IP event driven).
- HMI Wi-Fi bringup landed: STA creds in NVS (`hmi_wifi`), connect/retry/fallback AP `Automatika-HMI-Setup`, `GET/POST /api/hmi-storage/wifi` for status/config (auth-gated same as service). No full captive provisioning UI yet.
- Controller->HMI auth bridge (bringup): controller stores HMI data service base URL and optional API key in NVS; `/api/storage/status` probe sends `Authorization: Bearer <key>` when configured. HMI supports `auth_required` NVS flag; when set and key missing, requests are rejected. Production token flow/TLS hardening still TBD.

## Context

- Controller local SD is disabled; `/api/storage/status` reports `storage_owner=hmi_tf`, `storage_migrated_to_hmi=true`.
- Controller DB/verify DB may be unavailable on controller; API must degrade with machine-readable reasons.
- CAN is suitable for control/telemetry/small events, **not** for bulk file/DB/history/content serving.
- Current clients: PWA/web, Windows configurator, Android app, HMI panel.

## Goals

1. Make HMI TF the single source of truth for bulk data.
2. Give all clients a stable capability contract.
3. Avoid silent fallback to controller-local `/sdcard`.
4. Allow incremental rollout with compatibility aliases.

## Non-goals

- No bulk data transfer over CAN.
- No blind removal of legacy controller `/sdcard` constants before client/runtime gating.
- No security downgrade; data service must reuse existing auth/device pairing model.

## Capability model

`GET /api/storage/status` remains the discovery endpoint. Planned fields:

```json
{
  "storage_owner": "hmi_tf",
  "storage_migrated_to_hmi": true,
  "controller_sd_ready": false,
  "controller_db_ready": false,
  "controller_verify_db_ready": false,
  "source_of_truth": "hmi_tf",
  "capabilities": {
    "controller_local_sd": false,
    "controller_db": false,
    "controller_verify_db": false,
    "hmi_tf_owner": true,
    "hmi_data_service": "available|unavailable|unknown",
    "hmi_data_service_transport": "wifi_http|usb|none|unknown",
    "bulk_transfer": "available|unavailable"
  },
  "paths": {
    "controller_local": "/sdcard (disabled on controller)",
    "hmi_tf": "hmi_tf:/"
  },
  "data_service": {
    "owner": "hmi_tf",
    "base_url": "http://<hmi-host>/api/hmi-storage",
    "auth": "bearer_device_session",
    "version": 1
  }
}
```

Compatibility: keep existing top-level fields until clients migrate. New fields are additive.

## Transport decision

| Transport | Use | Verdict |
|---|---|---|
| CAN | commands, telemetry, small status/events, recipe apply ack | Keep; no bulk payloads |
| Wi-Fi HTTP (LAN/AP) | bulk content, manifests, logs/history chunks, backup upload/download | **Primary candidate** |
| USB (HMI/PC service) | local maintenance/export/import, offline recovery | Secondary candidate |
| SD card physical swap | manual recovery only | Out of contract |

Recommendation: **Wi-Fi HTTP data service on HMI**, discoverable through controller `/api/storage/status`. Controller may proxy small metadata requests; bulk bytes should go direct client <-> HMI when possible.

## Data domains

| Domain | Owner | Examples | Access pattern |
|---|---|---|---|
| Content | HMI TF | help, lessons, recipes, schemes, calc, images, lang | read-mostly, manifest + file fetch |
| Runtime logs | HMI TF | events.csv, process logs, screenshots | append/read, chunked download |
| History/DB | HMI TF | automatika.db, verify runs/traces, exports | query/chunked export, backup/restore |
| Config backup | HMI TF or client download | cfg.json, secrets opt-in | explicit export/import |
| Controller runtime config | Controller NVS/LFS | control params, Wi-Fi, calibration state | existing controller API |

## Minimal HMI data service API (proposed)

Bulk-endpoints требуют auth, если в HMI NVS задан `hmi_ds/api_key`. Пока ключ не задан, сервис работает в bringup-режиме (open) и должен использоваться только в доверенной сети. Все ответы включают `storage_owner=hmi_tf`.

- `GET /api/hmi-storage/status` — ready, mount, free/total KB, manifest, auth, capabilities (`file_read`, `file_write`, `manifest`, `logs`, `db_export`, `db_backup`, `bulk_transfer`).
- `GET /api/hmi-storage/manifest` — domain manifests/counts/versions/hashes.
- `GET /api/hmi-storage/file?domain=...&path=...&offset=&len=` — read-only bounded file read (≤16 КБ за запрос), content-type, `X-HMI-File-Size`/`X-HMI-Offset`/`X-HMI-Length`.
- `POST /api/hmi-storage/upload?domain=&path=&size=` — starts a staged upload for writable domains (`help`, `lessons`, `tests`, `recipes`, `imports`); returns `id`, `next_offset`, `chunk_max` (≤16 КБ), `url`; refuses to overwrite existing targets.
- `PUT /api/hmi-storage/upload/<id>` — raw chunk with `X-HMI-Offset` header (strict sequential, ≤16 КБ, total ≤1 MiB); returns `next_offset`/`complete`.
- `POST /api/hmi-storage/upload/<id>` — commits a complete upload: `rename()` temp → target, manifest refresh, audit record.
- `DELETE /api/hmi-storage/upload/<id>` — aborts and removes the staged file. Sessions expire after 5 minutes idle.
- `GET /api/hmi-storage/logs?file=events.csv&cursor=&limit=` — read-only chunked log read; `cursor` — байтовый offset, `limit` ≤16 КБ; ответные заголовки `X-HMI-File-Size`, `X-HMI-Offset`, `X-HMI-Length`, `X-HMI-Next-Cursor`, `X-HMI-Has-More`, `X-HMI-Log-File`.
- `GET /api/hmi-storage/db/export?table=...&format=csv|jsonl` — read-only chunked export (≤16 КБ per response), table allowlist; no raw full DB over constrained channels by default.
- `POST /api/hmi-storage/db/backup` — creates a consistent SQLite snapshot under `/history/backups`; returns `id` and download URL.
- `GET /api/hmi-storage/db/backup/:id?offset=&len=` — bounded chunked download (≤16 КБ per response) of a backup artifact.
- `POST /api/hmi-storage/import` — validated import bundle (целевой контракт; пока не реализовано). Текущая примитивная основа — staged upload выше: клиент проверяет дескриптор локально и загружает файлы в домен `imports`.

Реализовано на текущем этапе: `status` (schema v2 с `auth`/`capabilities`/`write`/`free_kb`/`total_kb`), `manifest`, `file` (только чтение, `offset`/`len`, лимит 16 КБ), `logs` (только чтение, `cursor`/`limit`, лимит 16 КБ), `db/export` (read-only, allowlist таблиц, CSV/JSONL), `db/backup` create/download (read-only snapshot), staged `upload` create/chunk/commit/abort, `wifi`. Остальные пункты выше — целевой контракт; клиенты PWA/Windows/Android читают `capabilities` из `/api/storage/status` и опираются на `capabilities.bulk_transfer`, не предполагая, что endpoint существует.

`GET /api/hmi-storage/status` additionally reports:
- `capabilities.file_write` / `capabilities.bulk_import` — true only when the opt-in flag, API key and TF mount are all present;
- `write` — discovery block: `enabled` (NVS opt-in), `require_auth`, `chunk_max`, `max_file_bytes`, writable `domains`.

## Error/reason codes

Machine-readable `code`/`reason` values:

- `storage_migrated_to_hmi` — controller local storage is not the owner.
- `hmi_data_service_unavailable` — HMI TF owner known, service unreachable.
- `hmi_data_service_unauthorized` — service reachable, auth missing/invalid.
- `bulk_transfer_unavailable` — requested bulk operation has no supported transport.
- `path_namespace_invalid` — caller used controller-local `/sdcard` path where HMI namespace is required.
- `db_op_not_supported_on_controller` — controller cannot execute DB operation after migration.
- `db_export_unsupported` — legacy reason kept for compatibility; newer clients should use `capabilities.db_export`/`db_backup` from `GET /api/hmi-storage/status` and the read-only DB export/backup endpoints.
- `write_not_enabled` — bulk write disabled (NVS `hmi_ds/write_enabled` unset, no API key, or TF not ready).
- `upload_not_found` / `upload_incomplete` / `upload_offset_mismatch` — unknown session, short upload, or non-sequential chunk.
- `file_too_large` / `upload_chunk_too_large` / `upload_size_exceeded` — size caps (1 MiB/file, 16 КБ/chunk).
- `upload_target_exists` — target already exists; uploads never overwrite by default.

Compatibility: keep `storage_owner`, `storage_migrated_to_hmi` booleans/strings already emitted.

## Security

- Reuse device API key/session/JWT model; no anonymous bulk reads outside local trusted provisioning flow.
- Role gate writes/backup/import/verify DB operations. Bulk write stays off unless NVS `hmi_ds/write_enabled=1` **and** `hmi_ds/api_key` + `auth_req=1` are set; bringup-open mode is read-only.
- Validate domain/path against a fixed allowlist (extension whitelist, no traversal/absolute paths); logs, DB, verify and manifest stay read-only.
- Staged uploads are written to `<target>.part-<id>` and published only on commit; sessions are single-writer, sequential, bounded (4 concurrent, 5 min idle timeout) and removed on abort/expiry.
- Audit log `/sdcard/logs/audit.csv`: action, domain/path, bytes, result reason code (no secrets, no API key values).
- Secrets in config export remain opt-in and redacted by default.

## Migration phases

1. **PR A done**: capability discovery in `/api/storage/status`.
2. **PR B in progress**: reason codes/compatibility in controller endpoints.
3. **PR C done / PR D1**: контракт и capability-поля фиксированы; PWA, конфигуратор и Android читают `/api/storage/status` и корректно показывают degraded-режим.
4. **PR D2 (read-only выполнено)**: `status` v2 (`auth`/`capabilities`/`free_kb`/`total_kb`), chunked `logs`, read-only DB export/backup через HMI Wi-Fi HTTP; прямое обращение клиентов к HMI остаётся capability-gated.
5. **PR E**: controller endpoint proxy/gating cleanup; remove legacy `/sdcard` assumptions from UI/runtime where safe.

## Open questions

- Auth bridge: does controller issue a short-lived token for direct HMI data service access?
- Discovery: HMI IP/hostname from controller state, mDNS, or static config?
- DB access: raw SQLite download allowed only for maintenance bundle, or export-only API?
- Offline mode: when HMI TF absent, which domains are read-only cached on controller LFS?