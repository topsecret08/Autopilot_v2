#!/usr/bin/env python3
"""Generate platform-specific design token files from design/tokens.json.

Usage:
  python tools/gen_design_tokens.py --write   # regenerate tracked artifacts
  python tools/gen_design_tokens.py --check   # fail if artifacts are stale

Everything is generated with the Python standard library only.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "design" / "tokens.json"

ARTIFACTS = {
    "css": ROOT / "littlefs" / "css" / "tokens.generated.css",
    "python": ROOT / "tools" / "configurator" / "generated_theme_tokens.py",
    "kotlin": ROOT / "android" / "app" / "src" / "main" / "java" / "com" /
              "automatika" / "autopilot" / "ui" / "ThemeTokens.kt",
    "c": ROOT / "firmware_hmi_project" / "main" / "design_tokens.h",
}

# tokens.css imports tokens.generated.css, so the generated file must also be
# embedded into the firmware, routed by the web server and cached offline.
# Otherwise every var(--ds-*) is undefined on the device even though --check
# reports the artifacts as current.
INTEGRATION = {
    ROOT / "main" / "CMakeLists.txt": ("${WEB_DIR}/css/tokens.generated.css",),
    ROOT / "main" / "web" / "web_server.c": (
        "_binary_tokens_generated_css_start",
        '.uri="/css/tokens.generated.css"',
    ),
    ROOT / "littlefs" / "sw.js": ("/css/tokens.generated.css",),
}

PY_COLOR_MAP = {
    "BG": "bg",
    "BG_ELEVATED": "bgElevated",
    "SIDEBAR": "bgElevated",
    "CARD": "surface",
    "CARD_ALT": "surfaceAlt",
    "SURFACE_HOVER": "surfaceHover",
    "BORDER": "border",
    "BORDER_STRONG": "borderStrong",
    "TEXT": "text",
    "MUTED": "textMuted",
    "SUBTLE": "textSubtle",
    "ACCENT": "accent",
    "ACCENT_HOVER": "accentHover",
    "ACCENT_PRESSED": "accentPressed",
    "ACCENT_SOFT": "accentSoftSolid",
    "DANGER": "danger",
    "SUCCESS": "success",
    "WARNING": "warning",
    "FOCUS": "focus",
    "INPUT_BG": "inputBg",
    "ON_ACCENT": "onAccent",
    "ON_ACCENT_CONTAINER": "onAccentContainer",
    "WARNING_CONTAINER": "warningContainer",
    "ON_WARNING": "onWarning",
    "ON_WARNING_CONTAINER": "onWarningContainer",
    "ON_DANGER": "onDanger",
    "DANGER_CONTAINER": "dangerSoftSolid",
    "ON_DANGER_CONTAINER": "onDangerContainer",
    "CONTROL_BG": "controlBg",
    "BUTTON_HOVER": "buttonHover",
    "BUTTON_DISABLED": "buttonDisabled",
    "ACCENT_DISABLED": "accentDisabled",
    "DANGER_BORDER": "dangerBorder",
    "DANGER_HOVER": "dangerHover",
    "DANGER_PRESSED": "dangerPressed",
    "SIDEBAR_ACTIVE": "sidebarActive",
}

KT_COLOR_MAP = {
    "PRIMARY": "accent",
    "ON_PRIMARY": "onAccent",
    "PRIMARY_CONTAINER": "accentSoftSolid",
    "ON_PRIMARY_CONTAINER": "onAccentContainer",
    "SECONDARY": "textMuted",
    "ON_SECONDARY": "bg",
    "SECONDARY_CONTAINER": "surfaceAlt",
    "ON_SECONDARY_CONTAINER": "text",
    "TERTIARY": "warning",
    "ON_TERTIARY": "bg",
    "TERTIARY_CONTAINER": "warningContainer",
    "ON_TERTIARY_CONTAINER": "onWarningContainer",
    "ERROR": "danger",
    "ON_ERROR": "onDanger",
    "ERROR_CONTAINER": "dangerSoftSolid",
    "ON_ERROR_CONTAINER": "onDangerContainer",
    "BACKGROUND": "bg",
    "ON_BACKGROUND": "text",
    "SURFACE": "surface",
    "ON_SURFACE": "text",
    "SURFACE_VARIANT": "surfaceAlt",
    "ON_SURFACE_VARIANT": "textMuted",
    "OUTLINE": "border",
    "OUTLINE_VARIANT": "borderStrong",
}


def kebab(name: str) -> str:
    out: list[str] = []
    for char in name:
        if char.isupper():
            out.append("-")
            out.append(char.lower())
        else:
            out.append(char)
    return "".join(out).replace("_", "-")


def camel_to_macro(name: str) -> str:
    return kebab(name).upper().replace("-", "_")


def css_font_stack(names: list[str]) -> str:
    return ", ".join(f'"{name}"' if " " in name else name for name in names)


def hex_to_argb(value: str) -> str:
    if not value.startswith("#") or len(value) != 7:
        raise ValueError(f"expected #RRGGBB color, got {value!r}")
    return "0xFF" + value[1:].upper()


def hex_to_c(value: str) -> str:
    if not value.startswith("#") or len(value) != 7:
        raise ValueError(f"expected #RRGGBB color, got {value!r}")
    return "0x" + value[1:].upper() + "U"


def css_tokens(data: dict[str, Any]) -> str:
    dark: dict[str, Any] = data["color"]["dark"]
    typography: dict[str, Any] = data["typography"]
    spacing: dict[str, Any] = data["spacing"]
    radius: dict[str, Any] = data["radius"]
    state: dict[str, Any] = data["state"]
    layout: dict[str, Any] = data["layout"]
    icon: dict[str, Any] = data["icon"]

    lines = [
        "/* Generated from design/tokens.json by tools/gen_design_tokens.py.",
        " * Do not edit by hand; run `python tools/gen_design_tokens.py --write`.",
        " */",
        ":root {",
    ]
    for name, value in dark.items():
        lines.append(f"  --ds-color-{kebab(name)}: {value};")
    lines.append("")
    for key, value in spacing.items():
        lines.append(f"  --ds-space-{key}: {value}px;")
    lines.append("")
    for name, value in radius.items():
        lines.append(f"  --ds-radius-{name}: {value}px;")
    lines.append("")
    fonts = typography["fontFamily"]
    lines.append(f"  --ds-font-ui: {css_font_stack(fonts.get('uiCssStack', fonts['ui']))};")
    lines.append(f"  --ds-font-mono: {css_font_stack(typography['fontFamily']['mono'])};")
    for name, spec in typography["scale"].items():
        key = kebab(name)
        lines.append(f"  --ds-font-{key}-size: {spec['size']}px;")
        lines.append(f"  --ds-font-{key}-line-height: {spec['lineHeight']};")
        lines.append(f"  --ds-font-{key}-weight: {spec['weight']};")
    lines.append("")
    for name, value in state.items():
        suffix = "px" if name.endswith("Width") else ""
        lines.append(f"  --ds-state-{kebab(name)}: {value}{suffix};")
    lines.append("")
    lines.append(f"  --ds-icon-stroke-width: {icon['strokeWidth']};")
    for size in icon["sizes"]:
        lines.append(f"  --ds-icon-size-{size}: {size}px;")
    lines.append("")
    for name, value in layout.items():
        lines.append(f"  --ds-layout-{kebab(name)}: {value}px;")
    lines.append("}")
    return "\n".join(lines) + "\n"


def python_tokens(data: dict[str, Any]) -> str:
    dark: dict[str, Any] = data["color"]["dark"]
    typography: dict[str, Any] = data["typography"]
    spacing: dict[str, Any] = data["spacing"]
    radius: dict[str, Any] = data["radius"]

    lines = [
        '"""Generated from design/tokens.json by tools/gen_design_tokens.py.',
        "",
        "Do not edit by hand; run `python tools/gen_design_tokens.py --write`.",
        '"""',
        "",
    ]
    for const, token in PY_COLOR_MAP.items():
        lines.append(f"{const} = {dark[token]!r}")
    lines.append("")
    fonts = typography["fontFamily"]
    lines.append(f"FONT_FAMILY = {fonts['ui'][0]!r}")
    lines.append(f"FONT_FALLBACK = {fonts['ui'][1]!r}")
    lines.append(f"MONO_FAMILY = {fonts['mono'][0]!r}")
    lines.append(f"MONO_FALLBACK = {fonts['mono'][1]!r}")
    lines.append("")
    for name, value in radius.items():
        lines.append(f"RADIUS_{camel_to_macro(name)} = {value}")
    lines.append("")
    for name, value in spacing.items():
        lines.append(f"SPACE_{name} = {value}")
    return "\n".join(lines) + "\n"


def kotlin_tokens(data: dict[str, Any]) -> str:
    dark: dict[str, Any] = data["color"]["dark"]
    lines = [
        "// Generated from design/tokens.json by tools/gen_design_tokens.py.",
        "// Do not edit by hand; run `python tools/gen_design_tokens.py --write`.",
        "package com.automatika.autopilot.ui",
        "",
        "object ThemeTokens {",
    ]
    for const, token in KT_COLOR_MAP.items():
        lines.append(f"    const val {const}: Long = {hex_to_argb(dark[token])}")
    lines.append("}")
    return "\n".join(lines) + "\n"


def c_tokens(data: dict[str, Any]) -> str:
    dark: dict[str, Any] = data["color"]["dark"]
    lines = [
        "/* Generated from design/tokens.json by tools/gen_design_tokens.py.",
        " * Do not edit by hand; run `python tools/gen_design_tokens.py --write`.",
        " */",
        "#pragma once",
        "",
    ]
    for name, value in dark.items():
        if not str(value).startswith("#"):
            continue
        lines.append(f"#define DT_COLOR_{camel_to_macro(name)} {hex_to_c(value)}")
    return "\n".join(lines) + "\n"


def generate(data: dict[str, Any]) -> dict[Path, str]:
    return {
        ARTIFACTS["css"]: css_tokens(data),
        ARTIFACTS["python"]: python_tokens(data),
        ARTIFACTS["kotlin"]: kotlin_tokens(data),
        ARTIFACTS["c"]: c_tokens(data),
    }


def check_integration() -> list[str]:
    """Verify generated CSS is reachable from the firmware PWA."""
    problems = []
    for path, needles in INTEGRATION.items():
        text = path.read_text(encoding="utf-8") if path.exists() else ""
        for needle in needles:
            if needle not in text:
                problems.append(f"{path.relative_to(ROOT)}: missing {needle}")
    return problems


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true", help="regenerate tracked files")
    parser.add_argument("--check", action="store_true", help="verify tracked files are current")
    args = parser.parse_args(argv)
    if args.write and args.check:
        parser.error("--write and --check are mutually exclusive")

    data = json.loads(SOURCE.read_text(encoding="utf-8"))
    expected = generate(data)

    if args.write:
        for path, content in expected.items():
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content, encoding="utf-8", newline="")
            print(f"wrote {path.relative_to(ROOT)}")
        return 0

    stale = []
    for path, content in expected.items():
        actual = path.read_text(encoding="utf-8") if path.exists() else ""
        if actual.replace("\r\n", "\n") != content:
            stale.append(str(path.relative_to(ROOT)))
    problems = check_integration()
    if stale:
        print("Design token artifacts are stale:", file=sys.stderr)
        for name in stale:
            print(f"  {name}", file=sys.stderr)
        print("Run: python tools/gen_design_tokens.py --write", file=sys.stderr)
    if problems:
        print("Generated CSS is not wired into the firmware PWA:", file=sys.stderr)
        for problem in problems:
            print(f"  {problem}", file=sys.stderr)
    if stale or problems:
        return 1
    print("Design token artifacts are up to date and wired into PWA")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
