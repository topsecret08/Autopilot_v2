"""Regression tests for the EventBus and event-log concurrency boundary."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[2]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


class EventLoggingAsyncTests(unittest.TestCase):
    def test_event_bus_state_is_protected_and_callbacks_run_unlocked(self):
        source = read("main/core/event_bus.c")
        self.assertIn("static portMUX_TYPE g_lock", source)
        self.assertIn("portENTER_CRITICAL(&g_lock)", source)
        self.assertIn("portEXIT_CRITICAL(&g_lock)", source)

        publish = source[source.index("void event_bus_publish"):]
        unlock = publish.rfind("portEXIT_CRITICAL(&g_lock)")
        callback = publish.index("sinks[i](e)")
        self.assertGreaterEqual(unlock, 0)
        self.assertLess(unlock, callback)

    def test_event_log_only_updates_ram_and_enqueues(self):
        source = read("main/core/events.c")
        start = source.index("void events_log(")
        end = source.index("/* Safe snapshot", start)
        body = source[start:end]
        self.assertIn("xQueueSend(s_write_queue, &event, 0)", body)
        self.assertNotIn("sd_resilience_append", body)
        self.assertNotIn("ESP_LOGI", body)

    def test_event_writer_runs_on_background_core(self):
        source = read("main/main.c")
        self.assertIn('SPAWN(events_task,        "events",    STACK_EVENTS,      PRIO_EVENTS,       CORE_NETWORK_AI);', source)
        self.assertNotIn('SPAWN(events_task,        "events",    STACK_EVENTS,      PRIO_EVENTS,       CORE_REALTIME_UI);', source)

    def test_persistent_io_is_owned_by_events_task(self):
        source = read("main/core/events.c")
        start = source.index("void events_task(")
        worker = source[start:]
        self.assertIn("xQueueReceive(s_write_queue", worker)
        self.assertIn("sd_resilience_append(PATH_EVENTS", worker)
        self.assertIn('ESP_LOGI("EVENT"', worker)

    def test_raw_event_ring_pointer_is_not_exposed_or_used(self):
        header = read("main/core/events.h")
        self.assertNotIn("events_get", header)
        self.assertIn("events_read_recent", header)
        self.assertIn("events_read_recent", read("main/core/event_log.c"))
        self.assertIn("events_read_recent", read("main/web/telegram_commands.c"))

    def test_recent_snapshot_copies_under_mutex(self):
        source = read("main/core/events.c")
        start = source.index("int events_read_recent(")
        end = source.index("\nuint32_t events_persist_dropped", start)
        body = source[start:end]
        self.assertIn("xSemaphoreTake(mtx", body)
        self.assertIn("out[i] = ring", body)
        self.assertIn("xSemaphoreGive(mtx)", body)

    def test_csv_file_io_happens_after_ring_mutex_is_released(self):
        source = read("main/core/events.c")
        start = source.index("int events_save_csv(")
        end = source.index("\nint events_save_log", start)
        body = source[start:end]
        self.assertLess(body.index("xSemaphoreGive(mtx)"),
                        body.index('fopen(path, "w")'))


if __name__ == "__main__":
    unittest.main()
