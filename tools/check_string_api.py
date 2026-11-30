#!/usr/bin/env python3
"""Запрет небезопасных string API и проверка UTF-8 в исходниках прошивки.

Использование: python tools/check_string_api.py [--root DIR]

Небезопасные вызовы (strcpy/strcat/sprintf) заменены на snprintf с
явным размером буфера. Скрипт не даёт им вернуться в main/.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BANNED = re.compile(r"\b(?:strcpy|strcat|sprintf)\s*\(")
SOURCE_EXT = {".c", ".h", ".cpp", ".hpp"}


def check(root: Path) -> list[str]:
    errors: list[str] = []
    main_dir = root / "main"
    if not main_dir.is_dir():
        return [f"missing directory: {main_dir}"]

    for path in sorted(main_dir.rglob("*")):
        if path.suffix not in SOURCE_EXT:
            continue
        rel = path.relative_to(root).as_posix()
        try:
            text = path.read_text(encoding="utf-8")
        except UnicodeDecodeError as exc:
            errors.append(f"{rel}: invalid UTF-8 ({exc})")
            continue
        for lineno, line in enumerate(text.splitlines(), 1):
            if BANNED.search(line):
                errors.append(f"{rel}:{lineno}: unbounded string API")
    return errors


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, default=ROOT)
    args = parser.parse_args(argv)

    errors = check(args.root)
    if errors:
        for error in errors:
            print(f"FAIL: {error}")
        return 1
    print("string API is bounded; all main/ sources are valid UTF-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
