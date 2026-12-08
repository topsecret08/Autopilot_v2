#!/usr/bin/env python3
"""Генерация main/version.h из VERSION.json (единый источник версии).

Использование:
    python tools/gen_version_header.py --write
    python tools/gen_version_header.py --check   # для CI
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VERSION_JSON = ROOT / "VERSION.json"
VERSION_H = ROOT / "main" / "version.h"


def numeric_version(text: str) -> tuple[int, int, int]:
    match = re.match(r"^[vV]?(\d+)\.(\d+)\.(\d+)", text)
    if not match:
        raise ValueError(f"cannot parse version: {text!r}")
    return tuple(int(part) for part in match.groups())  # type: ignore[return-value]


def render(version: str) -> str:
    major, minor, patch = numeric_version(version)
    return (
        "// Сгенерировано tools/gen_version_header.py из VERSION.json.\n"
        "// Не редактировать вручную: VERSION.json — источник истины.\n"
        "#pragma once\n"
        f"#define FW_VERSION_MAJOR    {major}\n"
        f"#define FW_VERSION_MINOR    {minor}\n"
        f"#define FW_VERSION_PATCH    {patch}\n"
        f'#define FW_VERSION          "{version}"\n'
        f'#define FW_NAME             "Автоматика Автопилот {version}"\n'
        "#define FW_BUILD_DATE       __DATE__ \" \" __TIME__\n"
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser()
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--write", action="store_true")
    group.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)

    data = json.loads(VERSION_JSON.read_text(encoding="utf-8"))
    content = render(data["controller"]["version"])
    if args.check:
        current = VERSION_H.read_text(encoding="utf-8") if VERSION_H.exists() else ""
        if current != content:
            print("main/version.h is out of date; run gen_version_header.py --write")
            return 1
        print("main/version.h is up to date")
        return 0

    VERSION_H.write_text(content, encoding="utf-8")
    print(f"wrote {VERSION_H.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
