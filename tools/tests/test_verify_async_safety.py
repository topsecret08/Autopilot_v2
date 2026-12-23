"""Regression tests for the realtime safety / verification boundary."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


class VerifyAsyncSafetyTests(unittest.TestCase):
    def test_safety_escalation_precedes_event_publication_and_loop_logging(self):
        source = read("main/core/loop_verify_glue.c")
        body = source[source.index("void lv_escalate"):
                      source.index("\nvoid lv_tick")]
        safety = body.index("safety_gate_submit_flags")
        publish = body.index("event_bus_publish")
        queue_loop = body.index("shadow_log_loop")
        self.assertLess(safety, publish)
        self.assertLess(publish, queue_loop)
        self.assertNotIn("verify_db_log_loop", body)

    def test_critical_gate_triggers_safety_before_any_diagnostic_log(self):
        source = read("main/control/safety_gate.c")
        start = source.index("if (aggregate >= SAFETY_FLAG_CRITICAL)")
        end = source.index("if (aggregate >= SAFETY_FLAG_DEGRADE)", start)
        critical = source[start:end]
        trigger = critical.index('ctrl_safety_trigger("LOOP_VERIFY")')
        detail_log = critical.index("events_log")
        self.assertLess(trigger, detail_log)

    def test_event_bus_trace_sink_only_enqueues(self):
        source = read("main/main.c")
        start = source.index("static void verify_trace_sink")
        end = source.index("\nint64_t g_current_process_id", start)
        sink = source[start:end]
        self.assertIn("shadow_log_event", sink)
        self.assertNotIn("verify_db_", sink)

    def test_realtime_shadow_paths_do_not_start_sqlite_runs(self):
        source = read("main/verify/shadow.c")
        start = source.index("float shadow_compute")
        end = source.index("\nfloat shadow_pid_preview", start)
        self.assertNotIn("shadow_start_run", source[start:end])

        start = source.index("void shadow_log_adaptive")
        end = source.index("\nvoid shadow_request_run", start)
        self.assertNotIn("shadow_start_run", source[start:end])

    def test_shadow_writer_owns_trace_and_loop_sqlite_writes(self):
        source = read("main/verify/shadow.c")
        start = source.index("static void shadow_writer_task")
        end = source.index("\nesp_err_t shadow_init", start)
        worker = source[start:end]
        self.assertIn("verify_db_log_trace", worker)
        self.assertIn("verify_db_log_loop", worker)

        for function in ("shadow_log_event", "shadow_log_loop"):
            start = source.index("bool " + function)
            end = source.index("\n}", start) + 2
            body = source[start:end]
            self.assertIn("queue_message", body)
            self.assertNotIn("verify_db_", body)

    def test_queue_overflow_is_counted(self):
        source = read("main/verify/shadow.c")
        self.assertIn("s_queue_dropped++", source)
        self.assertIn("uint32_t shadow_queue_dropped(void)", source)


if __name__ == "__main__":
    unittest.main()
