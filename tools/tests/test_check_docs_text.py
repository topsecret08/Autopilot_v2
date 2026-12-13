"""Проверка текста на управляющие символы и битый UTF-8."""

import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

import check_docs_text  # noqa: E402


class DocsText(unittest.TestCase):
    def test_repository_is_clean(self):
        self.assertEqual(check_docs_text.main(["--root", str(ROOT)]), 0)

    def test_detects_escape_decoding_damage(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "SECURITY.md").write_bytes(
                b"build (\x08uild-info.json if available)\n"
                b"- \tools/keys/public.pem is fine\n",
            )
            violations = check_docs_text.find_violations(root)
            self.assertEqual(len(violations), 2)
            self.assertIn("0x08", violations[0])
            self.assertIn("табуляция", violations[1])

    def test_detects_nul_and_lone_cr(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "notes.md").write_bytes(b"a\x00b\n")
            (root / "README.md").write_bytes(b"a\r b\n")
            joined = "\n".join(check_docs_text.find_violations(root))
            self.assertIn("NUL", joined)
            self.assertIn("одиночный CR", joined)

    def test_allows_tabs_and_crlf(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "ok.md").write_bytes("a b\r\nстрока\r\n".encode())
            (root / "main.c").write_bytes(b"int main(void) {\n\treturn 0;\n}\n")
            self.assertEqual(check_docs_text.find_violations(root), [])

    def test_tab_in_prose_is_reported(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "CHANGELOG.md").write_bytes(b"TinyML. \tiny_ml/predict\n")
            joined = "\n".join(check_docs_text.find_violations(root))
            self.assertIn("табуляция", joined)


if __name__ == "__main__":
    unittest.main()
