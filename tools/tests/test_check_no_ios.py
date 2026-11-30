"""В репозитории не должно быть нативного iOS-порта."""

import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import check_no_ios  # noqa: E402


class NoIOSPort(unittest.TestCase):
    def test_repository_has_no_ios_project(self):
        self.assertEqual(check_no_ios.main(["--root", str(ROOT)]), 0)

    def test_detects_ios_project(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "ios").mkdir()
            (root / "ios" / "App.swift").write_text(
                "import " + "SwiftUI\n", encoding="utf-8",
            )
            self.assertTrue(check_no_ios.find_violations(root))

    def test_docs_may_mention_ios(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "README.md").write_text(
                "iOS-приложения нет и не будет, используйте PWA в Safari.\n",
                encoding="utf-8",
            )
            self.assertEqual(check_no_ios.find_violations(root), [])


if __name__ == "__main__":
    unittest.main()
