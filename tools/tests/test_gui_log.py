from __future__ import annotations

import tkinter as tk
import unittest

from tools.configurator.gui import _follow_log_end, _log_selection


class FakeLog:
    def __init__(self, text="", selection="", yview=(0.0, 1.0)):
        self.text = text
        self.selection = selection
        self._yview = yview

    def get(self, first, last):
        if first == "sel.first":
            if not self.selection:
                raise tk.TclError("no selection")
            return self.selection
        if first == "1.0" and last == "end-1c":
            return self.text
        raise AssertionError((first, last))

    def tag_ranges(self, tag):
        assert tag == "sel"
        return ("1.0", "1.5") if self.selection else ()

    def yview(self):
        return self._yview


class LogSelectionTest(unittest.TestCase):
    def test_selected_text_is_returned(self):
        self.assertEqual(_log_selection(FakeLog("line1\n", "line")), "line")

    def test_missing_selection_is_empty(self):
        self.assertEqual(_log_selection(FakeLog("line1\n")), "")

    def test_follow_end_when_at_bottom(self):
        self.assertTrue(_follow_log_end(FakeLog("line1\n")))

    def test_no_follow_when_text_selected(self):
        self.assertFalse(_follow_log_end(FakeLog("line1\n", "line")))

    def test_no_follow_when_scrolled_up(self):
        self.assertFalse(_follow_log_end(FakeLog("a\nb\nc\n", "", (0.0, 0.4))))


if __name__ == "__main__":
    unittest.main()
