# Background readers and state snapshots

Read-only background and integration code should copy process state with
`state_snapshot()` and then use the local copy. Do not retain the pointer
returned by `state_get()` while formatting telemetry, building an export,
performing network work, or writing to storage.

The snapshot helper takes the recursive state mutex only long enough to copy
the structure. Call it from task / request context, not from an ISR or a
time-critical control loop. Never keep the mutex held while doing I/O.

## Important consistency boundary

This is a read-side migration, not a claim that every state access is now
race-free. A snapshot is serialized with writers that participate in
`state_lock()/state_unlock()`. Legacy writers that update fields through
`state_get()` without that lock are not made synchronized by changing the
reader. Several control and mode writers still follow their existing
single-field / task-ownership discipline and need a separate, field-by-field
migration. Do not add a blocking mutex indiscriminately to realtime control
paths.

Mixed modules deliberately retain `state_get()` in command handlers that
mutate process state. This change only converts their read-only telemetry or
reporting functions. OTA guard and session-manager lock ordering are also
left for a dedicated audit rather than introducing a new nested-lock edge
without a full call-graph review.

## Covered read-side paths

- Database measurement logger and session-recovery snapshots.
- Anomaly detector inputs and status LED / buzzer alarm state.
- MQTT and remote telemetry, Telegram status messages, and Alice webhook reads.
- BrewFather export and USB discovery response.
- Lua `autopilot.state()` reports running/paused/emergency from one snapshot.

The source regression test checks these read-only boundaries. ESP32-S3
runtime timing and concurrency still require on-device validation.


The regression suite intentionally separates read-only consumers from command
writers: it checks snapshot copies for telemetry/reporting paths while keeping
command mutations out of this read-side migration.
