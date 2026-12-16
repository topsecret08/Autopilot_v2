#!/usr/bin/env python3
"""Проверка текстовых файлов на управляющие символы и битый UTF-8.

Однажды документы проекта прошли через декодирование escape-последовательностей:
"`b" превратился в backspace, "`a" — в bell, "`t" — в табуляцию, "`v" —
в вертикальную табуляцию. В diff такие байты не видны, но ломают Markdown и
затрудняют поиск. Скрипт ловит C0-управляющие символы (кроме перевода строки),
табуляцию в прозе, одиночный CR, NUL и невалидный UTF-8.

Проверяются файлы, отслеживаемые git. Если git недоступен (например, тест во
временном каталоге), используется обход дерева с пропуском сборочных каталогов.
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

# Вендорные и сборочные каталоги не являются частью проекта.
SKIP_DIRS = {
    ".git",
    "build",
    "dist",
    "node_modules",
    "managed_components",
    "__pycache__",
    ".pytest_cache",
    ".gradle",
    "venv",
    ".venv",
    "licenses-app",
    "licenses",
    "sdcard",
}

TEXT_SUFFIXES = (
    ".c", ".h", ".cpp", ".hpp",
    ".py", ".js", ".ts", ".kt", ".kts", ".java",
    ".json", ".yml", ".yaml", ".md", ".txt", ".cmake", ".sh", ".ps1",
    ".html", ".css", ".csv",
)

TEXT_NAMES = {"Makefile", "LICENSE", "LICENSE.txt", "CMakeLists.txt"}

# C0-управляющие символы, которых не должно быть в тексте.
CONTROL_RE = re.compile(r"[\x00-\x08\x0b\x0c\x0e-\x1f\x7f]")
LONE_CR_RE = re.compile(r"\r(?!\n)")

MAX_REPORT = 50


def tracked_files(root: Path) -> list[Path] | None:
    """Файлы под контролем git, либо None, если git недоступен."""
    try:
        res = subprocess.run(
            ["git", "-C", str(root), "ls-files", "-z"],
            capture_output=True,
            check=True,
        )
    except (OSError, subprocess.CalledProcessError):
        return None
    return [Path(p) for p in res.stdout.decode("utf-8", "replace").split("\0") if p]


def walked_files(root: Path) -> list[Path]:
    """Обход дерева без git: всё, кроме сборочных каталогов."""
    files: list[Path] = []
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = sorted(d for d in dirnames if d not in SKIP_DIRS)
        rel_dir = Path(dirpath).relative_to(root)
        files.extend(rel_dir / name for name in sorted(filenames))
    return files


def find_violations(root: Path) -> list[str]:
    """Вернуть список найденных проблем в виде «путь:строка: описание»."""
    found: list[str] = []
    files = tracked_files(root)
    if files is None:
        files = walked_files(root)

    for rel in files:
        name = rel.name
        if name not in TEXT_NAMES and not name.endswith(TEXT_SUFFIXES):
            continue
        if any(part in SKIP_DIRS for part in rel.parts):
            continue

        path = root / rel
        # Файл мог быть удалён в рабочем дереве, но ещё числиться в индексе.
        if not path.is_file():
            continue
        # Табуляция допустима в коде и таблицах, но не в прозе.
        allow_tab = path.suffix.lower() not in {".md", ".txt"}
        try:
            raw = path.read_bytes()
        except OSError as exc:
            found.append(f"{rel}: не читается ({exc})")
            continue

        if b"\x00" in raw:
            line = raw[: raw.index(b"\x00")].count(b"\n") + 1
            found.append(f"{rel}:{line}: NUL-байт")
            continue

        try:
            text = raw.decode("utf-8")
        except UnicodeDecodeError as exc:
            line = raw[: exc.start].count(b"\n") + 1
            found.append(f"{rel}:{line}: невалидный UTF-8")
            continue

        for number, line_text in enumerate(text.split("\n"), start=1):
            for ch in CONTROL_RE.findall(line_text):
                found.append(f"{rel}:{number}: управляющий символ 0x{ord(ch):02x}")
            if not allow_tab and "\t" in line_text:
                found.append(f"{rel}:{number}: табуляция в текстовом файле")
            if len(found) >= MAX_REPORT:
                print(f"… остановлено на {MAX_REPORT} находках", file=sys.stderr)
                return found

        for match in LONE_CR_RE.finditer(text):
            number = text.count("\n", 0, match.start()) + 1
            found.append(f"{rel}:{number}: одиночный CR")
            if len(found) >= MAX_REPORT:
                print(f"… остановлено на {MAX_REPORT} находках", file=sys.stderr)
                return found
    return found


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Найти управляющие символы и битый UTF-8 в текстовых файлах.",
    )
    parser.add_argument(
        "--root",
        type=Path,
        default=ROOT,
        help="корень репозитория (по умолчанию — каталог tools/..)",
    )
    args = parser.parse_args(argv)

    violations = find_violations(args.root)
    if violations:
        print("Найдены управляющие символы в текстовых файлах:", file=sys.stderr)
        for item in violations:
            print(f"  - {item}", file=sys.stderr)
        print(
            "Похоже на повторное декодирование escape-последовательностей. "
            "Восстановите текст вручную, не прогоняйте файлы через замену escape.",
            file=sys.stderr,
        )
        return 1
    print("Управляющих символов нет: OK")
    return 0


if __name__ == "__main__":
    for _stream in (sys.stdout, sys.stderr):
        if hasattr(_stream, "reconfigure"):
            _stream.reconfigure(encoding="utf-8", errors="replace")
    raise SystemExit(main())
