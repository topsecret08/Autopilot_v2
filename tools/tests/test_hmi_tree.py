"""Дерево меню должно совпадать с таблицами, которые использует LVGL."""
from pathlib import Path
import subprocess
import sys
import unittest


class HmiTreeTest(unittest.TestCase):
    def test_compiled_navigation_tables(self):
        root = Path(__file__).resolve().parents[2]
        subprocess.run([sys.executable, str(root / "firmware_hmi/tools/check_ui_coverage.py")],
                       check=True)
