"""Обновление самого приложения Automatika.exe с GitHub.

Чистые функции (разбор версии, выбор файла, текст скрипта замены) покрыты
unit-тестами. Запуск замены работает только на Windows в собранном .exe.
"""

from __future__ import annotations

import os
import re
import subprocess
import sys
from pathlib import Path

from . import release
from .core import DeviceError
from .i18n import t
from .version import APP_VERSION

ASSET_SUFFIX = ".exe"
ASSET_PREFIX = "automatika"
UPDATES_DIR = "updates"


def parse_version(text: str) -> tuple[int, ...]:
    """'v1.2.0' и 'Automatika-v1.2.0.exe' -> (1, 2, 0)."""
    numbers = re.findall(r"\d+", str(text or ""))
    return tuple(int(part) for part in numbers[:4]) if numbers else ()


def is_newer(latest: str, current: str = APP_VERSION) -> bool:
    """Новая ли версия latest по сравнению с current."""
    new_version = parse_version(latest)
    old_version = parse_version(current)
    if not new_version or not old_version:
        return False
    width = max(len(new_version), len(old_version))
    new_padded = new_version + (0,) * (width - len(new_version))
    old_padded = old_version + (0,) * (width - len(old_version))
    return new_padded > old_padded


def pick_app_asset(release_data: dict) -> tuple[str, str, str]:
    """(тег, имя файла, ссылка) для Automatika-<версия>.exe из релиза."""
    tag = str(release_data.get("tag_name", "")).strip()
    assets = release_data.get("assets") or []
    candidates: list[tuple[int, str, str]] = []
    for asset in assets:
        name = str(asset.get("name", ""))
        lower = name.lower()
        if not lower.endswith(ASSET_SUFFIX):
            continue
        if not lower.startswith(ASSET_PREFIX):
            continue
        url = str(asset.get("browser_download_url", ""))
        if not url.startswith("https://"):
            raise DeviceError(t("ссылка на приложение не HTTPS"))
        score = 1
        if tag and tag.lower() in lower:
            score += 2
        candidates.append((score, name, url))
    if not candidates:
        raise DeviceError(
            t("в релизе {tag} нет файла Automatika .exe", tag=tag or "latest"))
    candidates.sort(key=lambda item: (-item[0], item[1]))
    _, name, url = candidates[0]
    return tag, name, url


def latest_app_release() -> dict:
    return release.fetch_latest_release()


def download_update(url: str, dest: str | Path) -> Path:
    return release.download(url, Path(dest))


def updates_dir(base: Path) -> Path:
    target = base / UPDATES_DIR
    target.mkdir(parents=True, exist_ok=True)
    return target


def replace_script_text(current_exe: str | Path, new_exe: str | Path) -> str:
    """Текст .bat: дождаться выхода приложения, заменить файл, запустить."""
    current = str(current_exe)
    new = str(new_exe)
    return (
        "@echo off\r\n"
        "setlocal\r\n"
        f'set "OLD={current}"\r\n'
        f'set "NEW={new}"\r\n'
        "set /a TRY=0\r\n"
        ":wait\r\n"
        "set /a TRY+=1\r\n"
        'move /y "%NEW%" "%OLD%" >nul 2>&1\r\n'
        "if errorlevel 1 (\r\n"
        "  if %TRY% GEQ 60 goto giveup\r\n"
        "  timeout /t 1 /nobreak >nul\r\n"
        "  goto wait\r\n"
        ")\r\n"
        'start "" "%OLD%"\r\n'
        "goto end\r\n"
        ":giveup\r\n"
        + t("echo Не удалось заменить файл. Новый файл: \"%NEW%\"\r\n")
        + "pause\r\n"
        ":end\r\n"
        "del \"%~f0\" >nul 2>&1\r\n"
    )


def write_replace_script(current_exe: str | Path, new_exe: str | Path) -> Path:
    current = Path(current_exe)
    script = current.with_name(current.stem + "-update.bat")
    script.write_text(replace_script_text(current, new_exe), encoding="utf-8")
    return script


def apply_update(new_exe: str | Path) -> Path:
    """Запустить замену запущенного .exe после выхода приложения."""
    if sys.platform != "win32":
        raise DeviceError(t("замена .exe доступна только на Windows"))
    if not getattr(sys, "frozen", False):
        raise DeviceError(t("приложение запущено из исходников: замена не нужна"))
    current = Path(sys.executable)
    script = write_replace_script(current, new_exe)
    flags = 0
    if hasattr(subprocess, "DETACHED_PROCESS"):
        flags = subprocess.DETACHED_PROCESS | subprocess.CREATE_NEW_PROCESS_GROUP
    subprocess.Popen(["cmd", "/c", str(script)], close_fds=True,
                     creationflags=flags, cwd=str(current.parent))
    return script


def current_executable() -> Path:
    return Path(sys.executable if getattr(sys, "frozen", False) else os.getcwd())
