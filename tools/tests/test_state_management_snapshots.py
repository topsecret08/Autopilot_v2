"""Regression tests for management-layer process-state snapshots."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


def section(source: str, start: str, end: str) -> str:
    begin = source.index(start)
    finish = source.index(end, begin + len(start))
    return source[begin:finish]


class ManagementStateSnapshotTests(unittest.TestCase):
    def test_session_manager_snapshots_before_its_own_mutex(self):
        source = read("main/core/session_manager.c")
        self.assertNotIn("state_get()", source)
        self.assertIn("sync_locked(const process_state_t *st)", source)

        starts = (
            "void session_minimize(void)",
            "void session_restore(void)",
            "void session_note_process_running(bool running)",
            "session_state_t session_get_state(void)",
        )
        for start in starts:
            with self.subTest(function=start):
                begin = source.index(start)
                end = source.index("\n}", begin) + 2
                body = source[begin:end]
                self.assertIn("state_snapshot(&snapshot)", body)
                self.assertLess(body.index("state_snapshot(&snapshot)"), body.index("lock()"))
                self.assertLess(body.index("lock()"), body.index("sync_locked(&snapshot)"))

    def test_ota_guard_resolves_process_state_before_reservation_mutex(self):
        source = read("main/ota/ota_guard.c")
        self.assertNotIn("state_get()", source)
        running = section(source, "static bool process_running_snapshot(", "\nstatic ota_guard_reason_t")
        self.assertIn("state_snapshot(&snapshot)", running)
        self.assertIn("session_is_running()", running)

        reason = section(source, "static ota_guard_reason_t current_reason(", "\nesp_err_t ota_guard_check")
        self.assertNotIn("state_snapshot", reason)
        self.assertNotIn("session_is_running", reason)

        check = section(source, "esp_err_t ota_guard_check(", "\nconst char *ota_guard_reason")
        self.assertLess(check.index("process_running_snapshot()"), check.index("current_reason("))

        reserve = section(source, "bool ota_guard_try_reserve(", "\nvoid ota_guard_release")
        self.assertLess(reserve.index("process_running_snapshot()"), reserve.index("guard_lock()"))
        self.assertLess(reserve.index("guard_lock()"), reserve.index("current_reason("))


if __name__ == "__main__":
    unittest.main()
