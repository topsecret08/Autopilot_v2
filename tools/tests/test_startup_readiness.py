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


if __name__ == "__main__":
    unittest.main()
