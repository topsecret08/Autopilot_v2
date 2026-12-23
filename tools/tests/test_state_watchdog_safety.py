"""Regression checks for state snapshots and watchdog lock boundaries."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


class StateWatchdogSafetyTests(unittest.TestCase):
    def test_watchdog_emits_notifications_after_registry_unlock(self):
        source = read("main/core/watchdog.c")
        start = source.index("void wd_task(")
        end = source.index("\nvoid wd_stats_dump(", start)
        body = source[start:end]

        unlock = body.index("xSemaphoreGive(s_mtx)")
        first_log = body.index("events_log(EVENT_ERROR")
        self.assertLess(unlock, first_log)
        self.assertLess(first_log, body.index("events_log(EVENT_EMERGENCY"))
        self.assertLess(body.index("events_log(EVENT_EMERGENCY"),
                        body.index("vTaskDelay(pdMS_TO_TICKS(100))"))
        self.assertLess(body.index("vTaskDelay(pdMS_TO_TICKS(100))"),
                        body.index("esp_restart()"))

    def test_watchdog_public_calls_validate_name_and_initialization(self):
        source = read("main/core/watchdog.c")
        register = source[source.index("bool wd_register("):
                           source.index("\nvoid wd_feed(", source.index("bool wd_register("))]
        feed = source[source.index("void wd_feed("):
                       source.index("\nvoid wd_remove(", source.index("void wd_feed("))]
        self.assertIn("!s_mtx || !name || !name[0]", register)
        self.assertLess(register.index("!name"), register.index("strcmp"))
        self.assertIn("if (!s_mtx || !name) return;", feed)
        self.assertLess(feed.index("if (!s_mtx"), feed.index("xSemaphoreTake"))

    def test_background_readers_use_consistent_state_snapshots(self):
        readers = (
            "main/db/db_logger.c",
            "main/ai/anomaly.c",
            "main/core/session_recovery.c",
            "main/ota/ota_guard.c",
            "main/web/brewfather.c",
            "main/hal/hal_status_io.c",
            "main/hal/hal_usb.c",
            "main/script/lua_engine.c",
        )
        for path in readers:
            with self.subTest(path=path):
                source = read(path)
                self.assertIn("state_snapshot(", source)
                self.assertNotIn("state_get()", source)

    def test_remote_and_mqtt_publishers_use_snapshots(self):
        remote = read("main/web/remote.c")
        start = remote.index("void remote_task(")
        remote_body = remote[start:]
        self.assertIn("state_snapshot(&snapshot)", remote_body)
        self.assertNotIn("state_get()", remote_body)
        self.assertIn('"EMERGENCY:%.63s"', remote_body)

        start = remote.index("void remote_get_values(")
        end = remote.index("esp_err_t remote_init(", start)
        values_body = remote[start:end]
        self.assertIn("state_snapshot(&snapshot)", values_body)
        self.assertNotIn("state_get()", values_body)

        mqtt = read("main/web/mqtt_client.c")
        start = mqtt.index("void mqtt_publish_state(")
        end = mqtt.index("bool mqtt_is_connected(", start)
        mqtt_body = mqtt[start:end]
        self.assertIn("state_snapshot(&snapshot)", mqtt_body)
        self.assertNotIn("state_get()", mqtt_body)

    def test_alice_readiness_check_uses_snapshot(self):
        source = read("main/web/web_alice.c")
        start = source.index("static bool alice_hw_ready(")
        end = source.index("// Webhook Алисы присылает сервис Яндекс", start)
        body = source[start:end]
        self.assertIn("state_snapshot(&snapshot)", body)
        self.assertNotIn("state_get()", body)

    def test_state_snapshot_copies_under_state_mutex(self):
        source = read("main/core/state.c")
        start = source.index("void state_snapshot(")
        end = source.index("\nbool state_load(", start)
        body = source[start:end]
        self.assertIn("state_lock()", body)
        self.assertIn("memcpy(out, &s", body)
        self.assertIn("state_unlock()", body)

    def test_telegram_diagnostic_readers_use_state_snapshots(self):
        source = read("main/web/telegram_commands.c")
        ranges = (
            ("static void send_sensors(", "static void send_health("),
            ("static void send_autotune_status(", "static void send_about("),
            ("static void send_status(", "static void send_log("),
        )
        for start_marker, end_marker in ranges:
            with self.subTest(reader=start_marker):
                start = source.index(start_marker)
                end = source.index(end_marker, start)
                body = source[start:end]
                self.assertIn("state_snapshot(&snapshot)", body)
                self.assertNotIn("state_get()", body)

    def test_telegram_pause_resume_updates_are_locked(self):
        source = read("main/web/telegram_commands.c")
        start = source.index('if (strcmp(command, "pause")')
        end = source.index('if (strcmp(command, "power")', start)
        body = source[start:end]
        self.assertEqual(body.count("state_lock()"), 2)
        self.assertEqual(body.count("state_unlock()"), 2)
        self.assertIn("state_get()->is_paused = true", body)
        self.assertIn("state_get()->is_paused = false", body)

    def test_mqtt_command_uses_snapshot_and_locks_lifecycle_updates(self):
        source = read("main/web/mqtt_client.c")
        start = source.index("static void mqtt_handle_cmd(")
        end = source.index("static void mqtt_event_handler(", start)
        body = source[start:end]
        self.assertIn("state_snapshot(&snapshot)", body)
        self.assertNotIn("process_state_t *st = state_get()", body)
        self.assertIn("snapshot.type", body)
        self.assertEqual(body.count("state_lock()"), 3)
        self.assertEqual(body.count("state_unlock()"), 3)
        for field in ("is_running = true", "is_running = false",
                      "is_paused = false", "is_paused = true"):
            self.assertIn("state_get()->" + field, body)

    def test_can_hmi_actuator_test_guard_uses_state_snapshot(self):
        source = read("main/can_hmi.c")
        start = source.index("static bool act_test_allowed(")
        end = source.index("static bool act_test_level(", start)
        body = source[start:end]
        self.assertIn("state_snapshot(&snapshot)", body)
        self.assertNotIn("state_get()", body)
        for field in ("is_paused", "eq_lock_active", "flood_active"):
            self.assertIn("snapshot." + field, body)

    def test_watchdog_monitor_stack_has_room_for_deferred_notices(self):
        core = read("main/main.c")
        self.assertIn('SPAWN(wd_task,            "wd",        4096,', core)


if __name__ == "__main__":
    unittest.main()
