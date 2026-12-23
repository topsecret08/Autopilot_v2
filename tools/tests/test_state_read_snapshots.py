"""Regression tests for background process-state snapshot readers."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


def section(source: str, start: str, end: str) -> str:
    begin = source.index(start)
    finish = source.index(end, begin + len(start))
    return source[begin:finish]


class StateReadSnapshotTests(unittest.TestCase):
    def test_background_files_do_not_retain_live_state_pointer(self):
        paths = (
            "main/db/db_logger.c",
            "main/core/session_recovery.c",
            "main/hal/hal_status_io.c",
            "main/web/brewfather.c",
            "main/ai/anomaly.c",
            "main/hal/hal_usb.c",
        )
        for path in paths:
            with self.subTest(path=path):
                source = read(path)
                self.assertIn("state_snapshot(&snapshot)", source)
                self.assertNotIn("state_get()", source)

    def test_mixed_modules_snapshot_read_only_publishers(self):
        mqtt = read("main/web/mqtt_client.c")
        publish = section(mqtt, "void mqtt_publish_state(void)", "\nbool mqtt_is_connected")
        self.assertIn("state_snapshot(&snapshot)", publish)
        self.assertNotIn("state_get()", publish)

        remote = read("main/web/remote.c")
        values = section(remote, "void remote_get_values(", "\nesp_err_t remote_init")
        self.assertIn("state_snapshot(&snapshot)", values)
        self.assertNotIn("state_get()", values)
        task = remote[remote.index("void remote_task("):]
        self.assertIn("state_snapshot(&snapshot)", task)
        self.assertNotIn("state_get()", task)
        self.assertIn('"EMERGENCY:%.*s"', task)
        self.assertIn('(int)(sizeof(msg) - sizeof("EMERGENCY:"))', task)

        telegram = read("main/web/telegram_commands.c")
        checks = (
            section(telegram, "static void send_sensors(", "\nstatic void send_health("),
            section(telegram, "static void send_autotune_status(", "\nstatic void send_about("),
        )
        status_start = telegram.index("static void send_status(")
        status_end = telegram.index("\nstatic void ", status_start + 1)
        checks += (telegram[status_start:status_end],)
        for body in checks:
            self.assertIn("state_snapshot(&snapshot)", body)
            self.assertNotIn("state_get()", body)

        alice = read("main/web/web_alice.c")
        ready = section(alice, "static bool alice_hw_ready(", "\n// Webhook")
        self.assertIn("state_snapshot(&snapshot)", ready)
        self.assertNotIn("state_get()", ready)
        temperature = alice[alice.index('strstr(c, "температура")'):]
        self.assertIn("state_snapshot(&snapshot)", temperature)
        self.assertNotIn("state_get()", temperature.split("\n        } else {", 1)[0])

    def test_command_writers_are_not_migrated_as_readers(self):
        mqtt = read("main/web/mqtt_client.c")
        self.assertNotIn("process_state_t *st = state_get();", mqtt)
        self.assertIn("process_control_start(NULL)", mqtt)
        self.assertIn("process_control_stop()", mqtt)
        telegram = read("main/web/telegram_commands.c")
        self.assertIn("state_get()->target_cube_t = value;", telegram)
        remote = read("main/web/remote.c")
        self.assertIn("process_state_t *st = state_get();", remote)
        alice = read("main/web/web_alice.c")
        self.assertIn("state_get()->is_running = true;", alice)


if __name__ == "__main__":
    unittest.main()
