# Changes summary (v2.2.0)

Protocol bumped to 2.2.0 (CAN + Wi-Fi), backward-incompatible.

## Protocol
- New CAN HMI commands: PROFILE_LIST/SAVE/LOAD/DELETE, PID_SET/GET/AUTOTUNE_START/STOP, OTA_BEGIN/CHUNK/END/STATUS/ROLLBACK, MODE_SETTINGS_GET/SET/RESET, WIFI_CONFIG_SET, GET_MODE_SETTINGS.
- New ACK kinds and error codes.
- Valve open/close time now uint16 (0.1s, up to 6553.5s).

## Controller (main)
- can_hmi.c: SET_PARAM maps all 11 params via param_registry; RESUME, OVERFLOW_RESET, GET_PARAM; stub handlers for v2.2 commands.
- param_registry.c: valve time max 6553.5s.
- New structs: mode_settings.h, pid_params.h, profiles.h.
- profile_logic.c, ota_chunk_logic.c (host-testable).
- wifi_reserve.c/h: TCP server port 3333.

## HMI (firmware_hmi_project)
- hmi_can.c: parse_cmd_json maps v2.2 commands; valve time uint16.
- hmi_wifi_reserve.c/h: TCP client default 192.168.4.1:3333.

## Wi-Fi protocol
- protocol/wifi_hmi: AWH1 frames, CRC16, streaming parser, port/host/limit constants.

## Tests
- test/host/test_main.c + CMakeLists updated; host tests pass.
- PROTO TEST OK; versions consistent.
