"""Регрессия: скрипты проекта работают с UTF-8 без PYTHONUTF8.

На Windows по умолчанию используется локальная кодировка (cp1252): чтение файлов
без encoding и печать кириллицы в консоль падают с UnicodeDecodeError /
UnicodeEncodeError. Скрипты сами переводят stdout/stderr в UTF-8, а текстовый
ввод-вывод указывает encoding явно.
"""

import ast
import os
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# Скрипты, которые без аргументов безопасно выполнить в тесте. Скрипты, которым
# нужны аргументы или сеть (github_stats, generate_sdcard, autopilot_cli,
# check_build_size), покрыты статической проверкой ниже.
CHECK_SCRIPTS = [
    ["tools/check_docs_text.py"],
    ["tools/check_no_ios.py"],
    ["tools/gen_api_docs.py", "--check"],
    ["tools/gen_android_menu.py", "--check"],
]

# Скрипты, которые печатают кириллицу и обязаны переводить stdio в UTF-8.
STDIO_SCRIPTS = [
    "tools/autopilot_cli.py",
    "tools/check_build_size.py",
    "tools/check_docs_text.py",
    "tools/check_no_ios.py",
    "tools/gen_android_menu.py",
    "tools/gen_api_docs.py",
    "tools/github_stats.py",
    "generate_sdcard.py",
    "firmware_hmi/tools/check_ui_coverage.py",
]


SCAN_DIRS = ("tools", "firmware_hmi/tools", "protocol/tools")


def _python_files():
    for path in sorted(ROOT.glob("*.py")):
        yield path
    for rel in SCAN_DIRS:
        for path in sorted((ROOT / rel).rglob("*.py")):
            if "__pycache__" not in path.parts:
                yield path


def _text_io_without_encoding(path):
    tree = ast.parse(path.read_text(encoding="utf-8-sig"))
    found = []
    for node in ast.walk(tree):
        if not isinstance(node, ast.Call):
            continue
        func = node.func
        keywords = {kw.arg for kw in node.keywords}
        if isinstance(func, ast.Attribute) and func.attr in ("read_text", "write_text"):
            if "encoding" not in keywords:
                found.append(node.lineno)
        elif isinstance(func, ast.Name) and func.id == "open":
            mode = None
            if len(node.args) >= 2 and isinstance(node.args[1], ast.Constant):
                mode = node.args[1].value
            for kw in node.keywords:
                if kw.arg == "mode" and isinstance(kw.value, ast.Constant):
                    mode = kw.value.value
            binary = mode is not None and "b" in str(mode)
            if not binary and "encoding" not in keywords:
                found.append(node.lineno)
    return found


class Utf8IoTest(unittest.TestCase):
    def test_text_io_declares_encoding(self):
        problems = []
        for path in _python_files():
            for lineno in _text_io_without_encoding(path):
                problems.append(f"{path.relative_to(ROOT)}:{lineno}")
        self.assertEqual(problems, [], "текстовый ввод-вывод без encoding")

    def test_stdio_is_reconfigured_to_utf8(self):
        for rel in STDIO_SCRIPTS:
            src = (ROOT / rel).read_text(encoding="utf-8-sig")
            self.assertIn('reconfigure(encoding="utf-8"', src, rel)

    def test_checks_run_on_cp1252_console_without_pythonutf8(self):
        env = dict(os.environ)
        env.pop("PYTHONUTF8", None)
        env["PYTHONIOENCODING"] = "cp1252"
        for args in CHECK_SCRIPTS:
            with self.subTest(script=args[0]):
                res = subprocess.run(
                    [sys.executable, *args], cwd=ROOT, env=env,
                    capture_output=True, text=True, encoding="utf-8", errors="replace",
                )
                self.assertNotIn("UnicodeEncodeError", res.stderr)
                self.assertNotIn("UnicodeDecodeError", res.stderr)


if __name__ == "__main__":
    unittest.main()
