# Software integration stack

This integration stack groups the asynchronous verification logging, EventBus
and event-journal concurrency work, watchdog lock-boundary changes, startup
readiness gate, process-state snapshots, command-side state locking, Lua state
snapshots, PID autotune publication locking, and session/OTA management
snapshots.

## Software validation

The CI pipeline is expected to cover host logic tests, static analysis,
Python tooling and generated documentation, PWA end-to-end tests, ESP32-S3
configuration profiles, firmware build, and CodeQL analysis.

A successful CI run is software/build validation only. It does not claim
physical ESP32-S3 runtime validation or validation of peripherals that are
not yet installed. Those checks can be recorded separately as the hardware
configuration becomes available.

## Concurrency boundary

State snapshots synchronize with writers that use `state_lock()` and
`state_unlock()`. They do not automatically synchronize legacy writers
that mutate state through `state_get()` without the lock. Avoid adding
blocking locks indiscriminately to real-time control paths; migrate remaining
writers field by field and review lock ordering before expanding coverage.
