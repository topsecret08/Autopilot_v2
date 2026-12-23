"""Regression tests for the mandatory task startup barrier."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


class StartupReadinessTests(unittest.TestCase):
    def test_wait_for_critical_tasks_uses_bounded_watchdog_readiness(self):
        source = read("main/main.c")
        start = source.index("static bool wait_for_critical_tasks(")
        end = source.index("\nstatic void expansion_sensors_task", start)
        helper = source[start:end]
        self.assertIn("STARTUP_READY_TIMEOUT_MS 10000U", source)
        self.assertIn("STARTUP_READY_POLL_MS      100U", source)
        self.assertIn("wd_healthy()", helper)
        self.assertIn("esp_timer_get_time() < deadline_us", helper)
        self.assertIn("vTaskDelay(pdMS_TO_TICKS(STARTUP_READY_POLL_MS))", helper)

    def test_system_started_and_selftest_follow_readiness_gate(self):
        source = read("main/main.c")
        gate = source.index("xEventGroupSetBits(startup_gate, BIT0);")
        wait = source.index("if (!wait_for_critical_tasks())", gate)
        failure = source.index("ctrl_safety_startup_failed();", wait)
        ready_log = source.index("System started (dual-core)", wait)
        selftest = source.index("selftest_run_all();", wait)
        self.assertLess(gate, wait)
        self.assertLess(wait, failure)
        self.assertLess(failure, ready_log)
        self.assertLess(ready_log, selftest)

    def test_readiness_timeout_fails_safe_and_returns(self):
        source = read("main/main.c")
        gate = source.index("if (!wait_for_critical_tasks())")
        block_end = source.index("\n    }", gate)
        block = source[gate:block_end]
        self.assertIn("EVENT_EMERGENCY", block)
        self.assertIn("ctrl_safety_startup_failed()", block)
        self.assertIn("return;", block)
        self.assertLess(block.index("ctrl_safety_startup_failed()"), block.index("events_log("))


    def test_safety_stays_closed_until_first_full_monitor_pass(self):
        source = read("main/control/ctrl_safety.c")
        self.assertIn("static volatile bool s_monitor_ready = false;", source)

        init_start = source.index("void ctrl_safety_init(")
        init_end = source.index("\nstatic bool s_startup_failed", init_start)
        self.assertIn("s_monitor_ready = false", source[init_start:init_end])

        ok_start = source.index("bool ctrl_safety_ok(")
        ok_end = source.index("\nvoid ctrl_safety_trigger(", ok_start)
        self.assertIn("s_ok && s_monitor_ready && !s_startup_failed",
                      source[ok_start:ok_end])

        reset_start = source.index("esp_err_t ctrl_safety_reset(")
        reset_end = source.index("\n// Кнопка E-STOP", reset_start)
        reset_body = source[reset_start:reset_end]
        self.assertIn("if (!s_monitor_ready)", reset_body)
        self.assertLess(reset_body.index("if (!s_monitor_ready)"),
                        reset_body.index("process_state_t *st = state_get()"))

        task_start = source.index("void ctrl_safety_task(")
        task_body = source[task_start:]
        ready = task_body.index("s_monitor_ready = true")
        first_wait = task_body.index("vTaskDelay(pdMS_TO_TICKS(SAFETY_PERIOD_MS))")
        self.assertLess(task_body.index('WD_FEED("safety")'), ready)
        self.assertLess(task_body.index("estop_is_pressed()"), ready)
        self.assertLess(task_body.index("level_sensor_poll()"), ready)
        self.assertLess(task_body.index("ctrl_finish_poll()"), ready)
        self.assertLess(task_body.index("abv_update(cube, p_hpa)"), ready)
        self.assertLess(ready, first_wait)

        # First-pass fault detection must not depend on the readiness gate,
        # otherwise the gate itself would suppress those fault checks.
        fault_checks = task_body[
            task_body.index("if (hal_mcp23017_faulted())"):
            task_body.index("hal_ext_watchdog_kick();")
        ]
        self.assertIn("if (s_ok) ctrl_safety_trigger(\\"MCP23017_IO\\")",
                      fault_checks)
        self.assertIn("hal_relay_faulted() && s_ok", fault_checks)
        self.assertIn("ctrl_valves_faulted() && s_ok", fault_checks)
        self.assertNotIn("ctrl_safety_ok()", fault_checks)


if __name__ == "__main__":
    unittest.main()
