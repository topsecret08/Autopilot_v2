# State mutations from command and API tasks

Use a short `state_lock()/state_unlock()` section when a command-side
operation changes a related group of process fields. Read values needed for
validation or reporting through `state_snapshot()`. Do not retain the
`state_get()` pointer across network, database, delay, event-log, or actuator
operations.

## Migrated command-side paths

- `process_control_start()/process_control_stop()`: snapshot the start
  decision, then lock only the final group of type/running/paused/scale fields.
  Mode setup, actuator commands, session notification, shadow lifecycle and
  logging remain outside the state mutex.
- MQTT start/stop delegate to the common process lifecycle. MQTT pause locks
  only the pause flag.
- Remote start/stop snapshot state for decisions and lock the grouped
  process-field writes and process-id publication. Database insertion stays
  outside the mutex.
- Telegram pause/resume and cube setpoint updates use short lock sections.
- The parameter registry reads the cube setpoint from a snapshot and serializes
  its scalar setter with other lock-participating readers.
- PID autotune publishes its four presentation fields (`pid_kp`, `pid_ki`,
  `pid_kd`, `pid_tuned`) under a short lock both when loading gains and when
  the autotune task completes. The gains are consumed by status/reporting
  paths, not by the realtime PID calculation.

## Deliberate exclusions

The mutex is not added indiscriminately to `ctrl_safety`, `ctrl_heater`,
mode update functions, valve drivers, overflow handling, or periodic fraction
control. Those paths run on control/safety scheduling paths and still contain
legacy single-field writes. A broad mutex migration there could block a
time-critical task and must be designed around field ownership or atomic
publication, not mechanical wrapping.

A snapshot is consistent with writers that participate in the same mutex
discipline. This PR narrows the unsynchronized command-side surface; it does
not claim that every legacy writer has been migrated. ESP32-S3 timing and
concurrency still require on-device validation.
