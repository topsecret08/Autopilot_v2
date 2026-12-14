#!/usr/bin/env python3
"""Проверка согласованности версий проекта.

VERSION.json — единственный источник истины. Скрипт проверяет:
  * сам JSON (версия/тег/совместимость);
  * сгенерированный main/version.h;
  * отсутствие дублей FW_VERSION в main/config.h;
  * что gen_release_metadata.py берёт версию из JSON;
  * что artifact firmware в CI использует версию из JSON.

Запуск: python tools/check_versions.py --check
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

try:  # и при `python tools/check_versions.py`, и при импорте как пакета
    from .gen_version_header import numeric_version
except ImportError:  # pragma: no cover - прямой запуск скрипта
    from gen_version_header import numeric_version

ROOT = Path(__file__).resolve().parents[1]
VERSION_JSON = ROOT / "VERSION.json"
VERSION_H = ROOT / "main" / "version.h"
CONFIG_H = ROOT / "main" / "config.h"
META_PY = ROOT / "tools" / "gen_release_metadata.py"
BUILD_YML = ROOT / ".github" / "workflows" / "build.yml"
GRADLE_KTS = ROOT / "android" / "app" / "build.gradle.kts"
PWA_MANIFEST = ROOT / "littlefs" / "manifest.json"
PWA_APP_JS = ROOT / "littlefs" / "js" / "app.js"
HMI_CMAKE = ROOT / "firmware_hmi_project" / "CMakeLists.txt"
ROOT_CMAKE = ROOT / "CMakeLists.txt"


def check() -> list[str]:
    errors: list[str] = []
    data = json.loads(VERSION_JSON.read_text(encoding="utf-8"))
    ctrl = data["controller"]
    hmi = data["hmi"]
    compat = data["compatibility"]

    try:
        ctrl_numeric = numeric_version(ctrl["version"])
        tag_numeric = numeric_version(ctrl["tag"])
    except ValueError as exc:
        errors.append(str(exc))
        ctrl_numeric = tag_numeric = (0, 0, 0)

    if ctrl_numeric != tag_numeric:
        errors.append(
            f"controller.version {ctrl['version']} != tag {ctrl['tag']}")
    if compat["controller_min"] != ctrl["version"]:
        errors.append("compatibility.controller_min != controller.version")
    if not hmi["version"].startswith(f"{hmi['tag'].lstrip('vV')}"):
        errors.append(f"hmi.version {hmi['version']} != tag {hmi['tag']}")
    if compat["hmi_min"] != hmi["version"]:
        errors.append("compatibility.hmi_min != hmi.version")
    if compat["protocol"] != data["protocol"]["version"]:
        errors.append("compatibility.protocol != protocol.version")

    header = VERSION_H.read_text(encoding="utf-8")
    match = re.search(r'^#define FW_VERSION\s+"([^"]+)"', header, re.M)
    if not match or match.group(1) != ctrl["version"]:
        errors.append("main/version.h FW_VERSION != VERSION.json controller.version")
    for macro, expected in (("FW_VERSION_MAJOR", ctrl_numeric[0]),
                            ("FW_VERSION_MINOR", ctrl_numeric[1]),
                            ("FW_VERSION_PATCH", ctrl_numeric[2])):
        found = re.search(rf"^#define {macro}\s+(\d+)", header, re.M)
        if not found or int(found.group(1)) != expected:
            errors.append(f"main/version.h {macro} != {expected}")

    config = CONFIG_H.read_text(encoding="utf-8")
    if re.search(r"^#define FW_VERSION\b", config, re.M):
        errors.append("main/config.h redefines FW_VERSION; include version.h instead")
    if '#include "version.h"' not in config:
        errors.append("main/config.h must include version.h")

    meta = META_PY.read_text(encoding="utf-8")
    if "VERSION.json" not in meta or "project_version" not in meta:
        errors.append("gen_release_metadata.py must read VERSION.json")

    workflow = BUILD_YML.read_text(encoding="utf-8")
    if not re.search(r"name:\s*autopilot-\$\{\{\s*steps\.ver\.outputs\.version\s*\}\}",
                     workflow):
        errors.append("firmware artifact name must come from VERSION.json")

    # APK выходит в той же версии, что контроллер: иначе обновление
    # приложения и прошивки расходится незаметно.
    gradle = GRADLE_KTS.read_text(encoding="utf-8")
    app_version = re.search(r'versionName\s*=\s*"([^"]+)"', gradle)
    expected_app = ctrl["version"].lstrip("vV")
    if not app_version:
        errors.append("android/app/build.gradle.kts: versionName not found")
    elif app_version.group(1) != expected_app:
        errors.append(
            f"android versionName {app_version.group(1)} != {expected_app}")
    version_code = re.search(r"versionCode\s*=\s*(\d+)", gradle)
    if not version_code or int(version_code.group(1)) < 1:
        errors.append("android/app/build.gradle.kts: versionCode must be >= 1")

    # HMI берёт PROJECT_VER из VERSION.json; проверяем, что хардкода нет.
    hmi_cmake = HMI_CMAKE.read_text(encoding="utf-8")
    if re.search(r'^set\(PROJECT_VER\s+"[0-9]', hmi_cmake, re.M):
        errors.append("firmware_hmi_project/CMakeLists.txt hardcodes PROJECT_VER")
    if "VERSION.json" not in hmi_cmake or "hmi.version" not in hmi_cmake:
        errors.append(
            "firmware_hmi_project/CMakeLists.txt must take PROJECT_VER from VERSION.json")

    # Контроллер тоже должен брать версию приложения из VERSION.json.
    root_cmake = ROOT_CMAKE.read_text(encoding="utf-8")
    if re.search(r'^set\(PROJECT_VER\s+"[0-9]', root_cmake, re.M):
        errors.append("CMakeLists.txt hardcodes PROJECT_VER")
    if "VERSION.json" not in root_cmake or "controller.version" not in root_cmake:
        errors.append("CMakeLists.txt must take PROJECT_VER from VERSION.json")

    # PWA едет вместе с прошивкой: её версия и манифест не должны отставать.
    try:
        manifest = json.loads(PWA_MANIFEST.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        errors.append(f"littlefs/manifest.json: {exc}")
    else:
        pwa_version = manifest.get("version")
        if pwa_version != expected_app:
            errors.append(
                f"littlefs/manifest.json version {pwa_version} != {expected_app}")

    app_js = PWA_APP_JS.read_text(encoding="utf-8")
    pwa_app = re.search(r"APP_VERSION\s*=\s*'([^']+)'", app_js)
    if not pwa_app or pwa_app.group(1) != ctrl["version"]:
        errors.append(
            "littlefs/js/app.js APP_VERSION != VERSION.json controller.version")

    return errors


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true", required=True)
    parser.parse_args(argv)

    errors = check()
    if errors:
        for error in errors:
            print(f"FAIL: {error}")
        return 1
    print("versions are consistent (VERSION.json is the source of truth)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
