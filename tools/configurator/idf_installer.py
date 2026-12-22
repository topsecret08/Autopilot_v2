"""Download and launch the official Espressif installer for the pinned IDF."""

from __future__ import annotations

import os
import subprocess
import urllib.error
import urllib.request
from pathlib import Path
from typing import Callable

from .core import DeviceError
from .i18n import t

IDF_VERSION = "5.3.2"
INSTALLER_VERSION = "2.4.1"
INSTALLER_URL = (
    "https://dl.espressif.com/dl/idf-installer/"
    f"esp-idf-tools-setup-online-{INSTALLER_VERSION}.exe"
)
INSTALLER_FILENAME = f"esp-idf-tools-setup-online-{INSTALLER_VERSION}.exe"
MAX_INSTALLER_BYTES = 16 * 1024 * 1024
CHUNK_SIZE = 256 * 1024
LogFn = Callable[[str], None]
_CREATE_NO_WINDOW = getattr(subprocess, "CREATE_NO_WINDOW", 0)


def _ps_quote(value: str | os.PathLike[str]) -> str:
    """Quote a literal string for a PowerShell single-quoted expression."""
    return "'" + str(value).replace("'", "''") + "'"


def cache_directory(base: str | os.PathLike[str] | None = None) -> Path:
    """Return a per-user cache directory outside the one-file application bundle."""
    if base is not None:
        return Path(base).expanduser() / "Autopilot" / "installers"
    local = os.environ.get("LOCALAPPDATA")
    root = Path(local) if local else Path.home() / "AppData" / "Local"
    return root / "Autopilot" / "installers"


def verify_authenticode(path: str | os.PathLike[str]) -> str:
    """Require a valid Windows Authenticode signature from Espressif."""
    if os.name != "nt":
        raise DeviceError(t("проверка подписи установщика доступна только в Windows"))

    installer = Path(path).expanduser().resolve()
    if not installer.is_file():
        raise DeviceError(t("файл установщика не найден: {path}", path=installer))

    script = (
        "$sig = Get-AuthenticodeSignature -LiteralPath "
        + _ps_quote(installer)
        + "; "
        "if ($sig.Status -ne 'Valid') { "
        "Write-Error ('Недействительная подпись: ' + $sig.Status); exit 21 }; "
        "$subject = [string]$sig.SignerCertificate.Subject; "
        "if ($subject -notmatch '(?i)Espressif') { "
        "Write-Error ('Неизвестный издатель: ' + $subject); exit 22 }; "
        "Write-Output $subject"
    )
    try:
        result = subprocess.run(
            [
                "powershell.exe", "-NoProfile", "-NonInteractive",
                "-ExecutionPolicy", "Bypass", "-Command", script,
            ],
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=30,
            creationflags=_CREATE_NO_WINDOW,
        )
    except (OSError, subprocess.SubprocessError) as exc:
        raise DeviceError(
            t("не удалось проверить подпись установщика: {error}", error=exc)
        ) from exc

    if result.returncode != 0:
        details = (result.stderr or result.stdout).strip()
        raise DeviceError(
            t("подпись установщика Espressif не прошла проверку: {details}",
              details=details or result.returncode)
        )
    subject = result.stdout.strip()
    if "espressif" not in subject.casefold():
        raise DeviceError(t("издатель установщика не подтверждён: {subject}",
                            subject=subject or "—"))
    return subject


def download_installer(
    log: LogFn | None = None,
    cache_dir: str | os.PathLike[str] | None = None,
) -> Path:
    """Download the small official online installer and verify its publisher."""
    folder = cache_directory(cache_dir)
    target = folder / INSTALLER_FILENAME
    part = target.with_suffix(target.suffix + ".part")
    folder.mkdir(parents=True, exist_ok=True)

    if target.is_file():
        try:
            verify_authenticode(target)
            if log:
                log(t("Использую проверенный установщик: {path}", path=target))
            return target
        except DeviceError:
            target.unlink(missing_ok=True)

    if log:
        log(t("Скачиваю официальный установщик Espressif ({version})...",
              version=INSTALLER_VERSION))

    request = urllib.request.Request(
        INSTALLER_URL,
        headers={"User-Agent": "Autopilot-Configurator"},
    )
    try:
        with urllib.request.urlopen(request, timeout=45) as response:
            raw_length = response.headers.get("Content-Length", "")
            try:
                content_length = int(raw_length) if raw_length else 0
            except (TypeError, ValueError):
                content_length = 0
            if content_length > MAX_INSTALLER_BYTES:
                raise DeviceError(t("размер установщика неожиданно велик: {size} байт",
                                    size=content_length))

            received = 0
            last_reported = -10
            with part.open("wb") as stream:
                while True:
                    chunk = response.read(CHUNK_SIZE)
                    if not chunk:
                        break
                    received += len(chunk)
                    if received > MAX_INSTALLER_BYTES:
                        raise DeviceError(t("загрузка превысила допустимый размер"))
                    stream.write(chunk)
                    if log and content_length > 0:
                        percent = min(100, int(received * 100 / content_length))
                        if percent >= last_reported + 10:
                            log(t("Загрузка установщика: {percent}%", percent=percent))
                            last_reported = percent

        if content_length and received != content_length:
            raise DeviceError(
                t("загрузка установщика неполная: {received} из {expected} байт",
                  received=received, expected=content_length)
            )
        if received < 2 or part.read_bytes()[:2] != b"MZ":
            raise DeviceError(t("скачанный файл не похож на Windows EXE"))

        part.replace(target)
        signer = verify_authenticode(target)
        if log:
            log(t("Подпись проверена: {signer}", signer=signer))
        return target
    except (OSError, urllib.error.URLError, TimeoutError, ValueError, DeviceError) as exc:
        part.unlink(missing_ok=True)
        target.unlink(missing_ok=True)
        if isinstance(exc, DeviceError):
            raise
        raise DeviceError(t("не удалось скачать установщик ESP-IDF: {error}",
                            error=exc)) from exc


def installer_args(path: str | os.PathLike[str]) -> list[str]:
    """Build the interactive installer command with the project's exact IDF version."""
    installer = Path(path).expanduser().resolve()
    if not installer.is_file():
        raise DeviceError(t("файл установщика не найден: {path}", path=installer))
    return [str(installer), f"/IDFVERSION=v{IDF_VERSION}"]


def run_installer(path: str | os.PathLike[str], log: LogFn | None = None) -> int:
    """Run the signed GUI installer and wait for the user to finish its wizard."""
    installer = Path(path).expanduser().resolve()
    verify_authenticode(installer)
    args = installer_args(installer)
    if log:
        log(t("Запускаю установщик ESP-IDF v{version}. Выберите компоненты и завершите мастер.",
              version=IDF_VERSION))
    try:
        process = subprocess.Popen(args, cwd=str(installer.parent))
    except OSError as exc:
        raise DeviceError(t("не удалось запустить установщик ESP-IDF: {error}",
                            error=exc)) from exc
    code = process.wait()
    if code != 0:
        raise DeviceError(t("установщик ESP-IDF завершился с кодом {code}", code=code))
    if log:
        log(t("Мастер установки ESP-IDF завершён. Проверяю окружение..."))
    return code
