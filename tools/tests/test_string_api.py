from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))

from tools import check_string_api  # noqa: E402


class TestStringApi(unittest.TestCase):
    def test_repository_is_clean(self):
        self.assertEqual(check_string_api.check(ROOT), [])

    def test_detects_unbounded_api(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "main").mkdir()
            (root / "main" / "bad.c").write_text(
                "void f(void) {\n  char a[4], b[4];\n  strcpy(a, b);\n}\n",
                encoding="utf-8",
            )
            errors = check_string_api.check(root)
            self.assertEqual(len(errors), 1)
            self.assertIn("bad.c:3", errors[0])

    def test_detects_invalid_utf8(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "main").mkdir()
            (root / "main" / "bad.c").write_bytes(b"char s[] = \"\xff\";\n")
            errors = check_string_api.check(root)
            self.assertTrue(any("invalid UTF-8" in error for error in errors))


if __name__ == "__main__":
    unittest.main()
