#!/usr/bin/env python3
"""Блокировка нативного iOS-порта.

iOS-приложения для Autopilot нет и не планируется. PWA в Safari на
iPhone/iPad — это веб-клиент, а не порт, поэтому упоминания iOS в документации
разрешены. Проверка ищет признаки именно нативного проекта: каталоги и
файлы Xcode/Swift, артефакты *.ipa и исходники с UIKit/SwiftUI/Deployment Target.
"""

from __future__ import annotations

import argparse
import os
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
}

BANNED_DIR_PARTS = {"ios", "iphone", "ipad", "xcode"}
BANNED_FILE_NAMES = {"podfile", "cartfile", "info.plist"}
BANNED_SUFFIXES = (".swift", ".xcodeproj", ".xcworkspace", ".ipa", ".mm")

# Маркеры собираются из частей, чтобы сам скрипт не срабатывал на свои строки.
BANNED_CONTENT = (
    "UIKit" + "/" + "UIKit.h",
    "import " + "SwiftUI",
    "import " + "UIKit",
    "@" + "UIApplicationMain",
    "IPHONEOS" + "_DEPLOYMENT_TARGET",
)

TEXT_SUFFIXES = (
    ".c", ".h", ".cpp", ".hpp", ".m", ".swift",
    ".py", ".js", ".ts", ".kt", ".java",
    ".json", ".yml", ".yaml", ".md", ".txt", ".cmake", ".sh", ".ps1",
)


def find_violations(root: Path) -> list[str]:
    """Вернуть список найденных признаков нативного iOS-проекта."""
    found: list[str] = []
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = sorted(d for d in dirnames if d not in SKIP_DIRS)
        rel_dir = Path(dirpath).relative_to(root)

        for name in list(dirnames):
            if name.lower() in BANNED_DIR_PARTS:
                found.append(f"{rel_dir / name}: каталог нативного iOS-проекта")

        for name in sorted(filenames):
            rel = rel_dir / name
            low = name.lower()
            if low in BANNED_FILE_NAMES or low.endswith(BANNED_SUFFIXES):
                found.append(f"{rel}: файл или артефакт iOS")
            if name == Path(__file__).name or not name.endswith(TEXT_SUFFIXES):
                continue
            try:
                text = (Path(dirpath) / name).read_text(encoding="utf-8", errors="ignore")
            except OSError:
                continue
            for marker in BANNED_CONTENT:
                if marker in text:
                    found.append(f"{rel}: найден маркер {marker}")
    return found


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Запретить нативный iOS-порт (PWA в Safari разрешено).",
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
        print("Обнаружены признаки нативного iOS-порта (запрещено):", file=sys.stderr)
        for item in sorted(set(violations)):
            print(f"  - {item}", file=sys.stderr)
        print("iOS-приложения нет и не будет; используйте PWA.", file=sys.stderr)
        return 1
    print("Нативного iOS-порта нет: OK")
    return 0


if __name__ == "__main__":
    for _stream in (sys.stdout, sys.stderr):
        if hasattr(_stream, "reconfigure"):
            _stream.reconfigure(encoding="utf-8", errors="replace")
    raise SystemExit(main())
