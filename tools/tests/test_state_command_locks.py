"""Regression tests for command-side process-state synchronization."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


def section(source: str, start: str, end: str) -> str:
    begin = source.index(start)
    finish = source.index(end, begin + len(start))
    return source[begin:finish]


def assert_between(test: unittest.TestCase, source: str, start: str, end: str,
                   token: str) -> None:
    a = source.index(start)
    b = source.index(end, a + len(start))
    test.assertIn(token, source[a:b])


class StateCommandLockTests(unittest.TestCase):
    def test_process_lifecycle_uses_short_snapshot_and_write_boundaries(self):
        source = read("main/core/process_control.c")
        start = section(source, "esp_err_t process_control_start(", "\nvoid process_control_stop")
        self.assertIn("state_snapshot(&current)", start)
        self.assertIn("state_lock()", start)
        self.assertIn("state_unlock()", start)
        assert_between(self, start, "state_lock()", "state_unlock()", "s->is_running = true")
        self.assertNotIn("state_lock()", start[start.index("mode_set(m)"):start.index("state_lock()")])

        stop = section(source, "void process_control_stop(", "\nbool process_control_running")
        self.assertIn("state_lock()", stop)
        assert_between(self, stop, "state_lock()", "state_unlock()", "s->is_running = false")

    def test_mqtt_command_paths_use_common_lifecycle(self):
        source = read("main/web/mqtt_client.c")
        handler = section(source, "static void mqtt_handle_cmd(", "\nstatic void mqtt_event_handler")
        self.assertIn("process_control_start(NULL)", handler)
        self.assertIn("process_control_stop()", handler)
        pause = section(handler, 'strncmp(cmd, "pause"', 'strncmp(cmd, "power"')
        self.assertIn("state_lock()", pause)
        self.assertIn("state_unlock()", pause)
        self.assertEqual(handler.count("state_get()"), 1)

    def test_remote_mutations_are_locked_around_ram_updates_only(self):
        source = read("main/web/remote.c")
        start = section(source, "static bool process_start(", "\nstatic bool process_stop")
        self.assertIn("state_snapshot(&snapshot)", start)
        self.assertIn("state_snapshot(&start_snapshot)", start)
        self.assertIn("db_process_start", start)
        self.assertIn("state_lock()", start)
        self.assertIn("state_unlock()", start)
        stop = section(source, "static bool process_stop(", "\nbool remote_set_power_percent")
        assert_between(self, stop, "state_lock()", "state_unlock()", "st->is_running = false")

    def test_pid_autotune_gain_publication_is_locked(self):
        source = read("main/control/pid_autotune.c")
        init = section(source, "esp_err_t pid_autotune_init(", "\nbool pid_autotune_load_gains")
        assert_between(self, init, "state_lock()", "state_unlock()", "st->pid_tuned = true")

        task = source[source.index("void pid_autotune_task("):]
        publish_start = task.index("if (isfinite(kp)")
        publish_end = task.index("s_done = true;", publish_start)
        publish = task[publish_start:publish_end]
        assert_between(self, publish, "state_lock()", "state_unlock()", "st->pid_tuned = true")

    def test_telegram_and_parameter_setpoint_mutations_are_locked(self):
        telegram = read("main/web/telegram_commands.c")
        pause = section(telegram, 'if (strcmp(command, "pause") == 0)', 'if (strcmp(command, "power") == 0)')
        self.assertEqual(pause.count("state_lock()"), 2)
        self.assertEqual(pause.count("state_unlock()"), 2)
        setpoint = section(telegram, 'if (strcmp(command, "setpoint") == 0)', 'if (strcmp(command, "adaptive") == 0)')
        assert_between(self, setpoint, "state_lock()", "state_unlock()", "target_cube_t = value")

        params = read("main/control/param_registry.c")
        getter = section(params, "static float p_setpoint_get(", "static float p_boost_power_get")
        self.assertIn("state_snapshot(&snapshot)", getter)
        setter = section(params, "static void p_setpoint_set(", "static float p_boost_power_get")
        assert_between(self, setter, "state_lock()", "state_unlock()", "target_cube_t = v")


if __name__ == "__main__":
    unittest.main()
