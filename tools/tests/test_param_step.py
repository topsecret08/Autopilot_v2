from __future__ import annotations

import unittest

from tools.configurator.param_step import adjust_text, decimals_for_text, step_for_text


class ParamStepTest(unittest.TestCase):
    def test_decimals_from_text(self) -> None:
        self.assertEqual(decimals_for_text("12"), 0)
        self.assertEqual(decimals_for_text("2.3"), 1)
        self.assertEqual(decimals_for_text("78.50"), 2)
        self.assertEqual(decimals_for_text("0.0000004"), 6)

    def test_step_is_last_digit(self) -> None:
        self.assertAlmostEqual(step_for_text("12"), 1.0)
        self.assertAlmostEqual(step_for_text("2.3"), 0.1)
        self.assertAlmostEqual(step_for_text("78.50"), 0.01)

    def test_adjust_keeps_format(self) -> None:
        self.assertEqual(adjust_text("12", +1), "13")
        self.assertEqual(adjust_text("2.3", +1), "2.4")
        self.assertEqual(adjust_text("78.50", -1), "78.49")
        self.assertEqual(adjust_text("0.01", -1), "0.00")
        self.assertEqual(adjust_text("n/a", +1), "n/a")


if __name__ == "__main__":
    unittest.main()
