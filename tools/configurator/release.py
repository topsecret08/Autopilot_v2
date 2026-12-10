"""Загрузка последнего релиза прошивки с GitHub и проверка SHA256SUMS."""

from __future__ import annotations

import hashlib
import json
import urllib.error
import urllib.request
import zipfile
from pathlib import Path

from .core import DeviceError
from .i18n import t
from . import store

REPO = "topsecret08/automatika_v2"
LATEST_API = f"https://api.github.com/repos/{REPO}/releases/latest"
ASSET_SUFFIX = ".zip"
SUMS_NAME = "SHA256SUMS.txt"


def releases_dir() -> Path:
    return store.CONFIG_DIR / "releases"


def fetch_latest_release(api_url: str = LATEST_API, timeout: float = 15.0) -> dict:
    request = urllib.request.Request(
        api_url, headers={"Accept": "application/vnd.github+json",
                          "User-Agent": "automatika-configurator"})
    try:
        with urllib.request.urlopen(request, timeout=timeout) as resp:
            return json.loads(resp.read().decode("utf-8", "replace"))
    except urllib.error.HTTPError as exc:
        if exc.code == 404:
            raise DeviceError(t("опубликованных релизов пока нет")) from exc
        raise DeviceError(t("GitHub HTTP {code}", code=exc.code)) from exc
    except (urllib.error.URLError, OSError, ValueError) as exc:
        raise DeviceError(t("нет доступа к GitHub: {error}", error=exc)) from exc


def pick_release_asset(release: dict) -> tuple[str, str, str]:
    """(версия, имя архива, ссылка) для архива прошивки из релиза."""
    tag = str(release.get("tag_name", "")).strip()
    assets = release.get("assets", []) or []
    candidates = []
    for asset in assets:
        name = str(asset.get("name", ""))
        lower = name.lower()
        if not lower.endswith(ASSET_SUFFIX):
            continue
        if "license" in lower:
            continue
        url = str(asset.get("browser_download_url", ""))
        if not url.startswith("https://"):
            raise DeviceError(t("Ссылка релиза не HTTPS"))
        score = 0
        if "firmware" in lower:
            score += 3
        if "automatika" in lower:
            score += 2
        if lower.startswith("automatika-"):
            score += 1
        candidates.append((score, name, url))
    if candidates:
        candidates.sort(key=lambda x: (-x[0], x[1]))
        _, name, url = candidates[0]
        return tag, name, url
    names = [str(a.get("name", "")) for a in assets]
    hint = t(" Доступные assets: {names}", names=", ".join(names[:8])) if names else ""
    raise DeviceError(
        t("В релизе {tag} нет архива прошивки (.zip).{hint} "
          "Скачайте ZIP прошивки вручную и выберите папку.",
          tag=tag or "latest", hint=hint))


def download(url: str, dest: Path, timeout: float = 60.0) -> Path:
    dest.parent.mkdir(parents=True, exist_ok=True)
    request = urllib.request.Request(url, headers={"User-Agent": "automatika-configurator"})
    try:
        with urllib.request.urlopen(request, timeout=timeout) as resp, dest.open("wb") as out:
            while True:
                chunk = resp.read(64 * 1024)
                if not chunk:
                    break
                out.write(chunk)
    except (urllib.error.URLError, OSError) as exc:
        raise DeviceError(t("загрузка не удалась: {error}", error=exc)) from exc
    return dest


def extract(archive: Path, dest: Path) -> Path:
    dest.mkdir(parents=True, exist_ok=True)
    root = dest.resolve()
    with zipfile.ZipFile(archive) as zf:
        for member in zf.namelist():
            target = (dest / member).resolve()
            if root not in target.parents and target != root:
                raise DeviceError(t("небезопасный путь в архиве: {member}",
                                     member=member))
        zf.extractall(dest)
    return dest


def verify_sums(folder: Path) -> int:
    """Сверяет файлы с SHA256SUMS.txt. Возвращает число проверенных файлов."""
    sums = folder / SUMS_NAME
    if not sums.is_file():
        raise DeviceError(t("нет {name} в архиве прошивки", name=SUMS_NAME))
    checked = 0
    for line in sums.read_text(encoding="utf-8").splitlines():
        parts = line.split(maxsplit=1)
        if len(parts) != 2:
            continue
        expected, name = parts[0].lower(), parts[1].strip().lstrip("*")
        target = folder / name
        if not target.is_file():
            continue
        digest = hashlib.sha256(target.read_bytes()).hexdigest()
        if digest != expected:
            raise DeviceError(t("контрольная сумма не совпала: {name}",
                                 name=name))
        checked += 1
    if checked == 0:
        raise DeviceError(t("в SHA256SUMS нет ни одного файла из архива"))
    return checked


def fetch_release_folder(tag_hint: str = "") -> tuple[str, Path]:
    """Скачивает и проверяет последний релиз. Возвращает (тег, папка с файлами)."""
    release = fetch_latest_release()
    tag, name, url = pick_release_asset(release)
    folder = releases_dir() / (tag or "latest")
    archive = download(url, folder.parent / name)
    extract(archive, folder)
    archive.unlink(missing_ok=True)
    verify_sums(folder)
    return tag or tag_hint, folder
