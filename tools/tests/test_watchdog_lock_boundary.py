"""Regression tests for watchdog registry lock boundaries."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


class WatchdogLockBoundaryTests(unittest.TestCase):
    def test_watchdog_releases_registry_mutex_before_logging_or_restart(self):
        source = read("main/core/watchdog.c")
        start = source.index("void wd_task(")
        end = source.index("\nvoid wd_stats_dump", start)
        body = source[start:end]

        release = body.index("xSemaphoreGive(s_mtx)")
        first_log = body.index("events_log(")
        delay = body.index("vTaskDelay(pdMS_TO_TICKS(100))")
        restart = body.index("esp_restart()")
        self.assertLess(release, first_log)
        self.assertLess(release, delay)
        self.assertLess(release, restart)

    def test_watchdog_feed_and_registration_validate_arguments(self):
        source = read("main/core/watchdog.c")
        register = source[source.index("bool wd_register("):
                         source.index("\nvoid wd_feed", source.index("bool wd_register("))]
        feed = source[source.index("void wd_feed("):
                     source.index("\nvoid wd_remove", source.index("void wd_feed("))]
        self.assertIn("!s_mtx || !name || !name[0]", register)
        self.assertIn("!s_mtx || !name", feed)

    def test_watchdog_stack_has_headroom_for_diagnostics(self):
        main = read("main/main.c")
        self.assertIn(
            'SPAWN(wd_task,            "wd",        4096,',
            main,
        )

    def test_state_mutex_allocation_is_mandatory(self):
        source = read("main/core/state.c")
        init = source[source.index("void state_init("):
                      source.index("\nprocess_state_t* state_get", source.index("void state_init("))]
        self.assertIn("xSemaphoreCreateRecursiveMutex()", init)
        self.assertIn("ESP_ERROR_CHECK(s_mtx ? ESP_OK : ESP_ERR_NO_MEM)", init)


if __name__ == "__main__":
    unittest.main()
