"""Скачивание исходников, сборка ESP-IDF и прошивка из конфигуратора.

Сборка запускается только через установленный на компьютере ярлык
``IDF_v5.3.2_Powershell``: он задаёт окружение ESP-IDF 5.3.2. Прошивка
использует уже существующий ``usb.flash_usb`` — разделы и смещения не меняются.
"""

from __future__ import annotations

import os
import re
import shlex
import subprocess
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Sequence

from . import usb
from .core import DeviceError

REPO_URL = "https://github.com/topsecret08/automatika_v2.git"
BRANCH = "main"
TARGET = "esp32s3"
SHORTCUT_NAME = "IDF_v5.3.2_Powershell.lnk"
PROFILE_NAME = "Microsoft.v5.3.2.PowerShell_profile.ps1"
DEFAULT_SOURCE_DIR = Path.home() / ".automatika" / "src" / "automatika_v2"

LogFn = Callable[[str], None]

_CREATE_NO_WINDOW = getattr(subprocess, "CREATE_NO_WINDOW", 0)
_PROFILE_HINTS = (
    Path(r"C:\Espressif\tools") / PROFILE_NAME,
    Path(os.environ.get("IDF_TOOLS_PATH", r"C:\Espressif\tools")) / PROFILE_NAME,
    Path.home() / "Espressif" / "tools" / PROFILE_NAME,
)


@dataclass(frozen=True)
class IdfEnv:
    """Найденное окружение сборки: ярлык и профиль PowerShell."""

    shortcut: Path
    profile: Path
    shortcut_args: str = ""


def _ps_quote(text: str) -> str:
    """Кавычка для строки внутри PowerShell -Command."""
    return "'" + str(text).replace("'", "''") + "'"


def _shortcut_roots() -> list[Path]:
    roots = [
        Path.home() / "Desktop",
        Path(os.environ.get("PUBLICDESKTOP", r"C:\Users\Public\Desktop")),
        Path(os.environ.get("APPDATA", "")) / "Microsoft" / "Windows" / "Start Menu" / "Programs",
        Path(os.environ.get("PROGRAMDATA", r"C:\ProgramData"))
        / "Microsoft" / "Windows" / "Start Menu" / "Programs",
    ]
    return [root for root in roots if str(root) and str(root) != "."]


def shortcut_candidates(explicit: str | os.PathLike[str] | None = None) -> list[Path]:
    """Возможные расположения ярлыка IDF_v5.3.2_Powershell.lnk."""
    if explicit:
        return [Path(explicit).expanduser()]
    return [root / SHORTCUT_NAME for root in _shortcut_roots()]


def _profile_from_args(args: str) -> Path | None:
    match = re.search(r"[^'\"]*PowerShell_profile\.ps1", args, re.IGNORECASE)
    if not match:
        return None
    raw = match.group(0).strip().strip("'\"")
    return Path(raw).expanduser() if raw else None


def _read_shortcut_args(shortcut: Path) -> str:
    """Читает аргументы .lnk через WScript.Shell (только на Windows)."""
    if os.name != "nt":
        return ""
    script = (
        "$s = (New-Object -ComObject WScript.Shell).CreateShortcut("
        + _ps_quote(str(shortcut))
        + "); Write-Output $s.Arguments"
    )
    try:
        done = subprocess.run(
            ["powershell.exe", "-NoProfile", "-Command", script],
            capture_output=True, text=True, encoding="utf-8", errors="replace",
            timeout=15, creationflags=_CREATE_NO_WINDOW,
        )
    except (OSError, subprocess.SubprocessError):
        return ""
    return done.stdout.strip() if done.returncode == 0 else ""


def find_idf(explicit_shortcut: str | os.PathLike[str] | None = None) -> IdfEnv:
    """Находит ярлык IDF 5.3.2 и профиль окружения внутри него.

    Без ярлыка сборка не разрешена: это явное условие, чтобы не собрать
    прошивку в другом окружении ESP-IDF по ошибке.
    """
    shortcut = next((p for p in shortcut_candidates(explicit_shortcut)
                     if p.is_file()), None)
    if shortcut is None:
        raise DeviceError(
            "не найден ярлык IDF_v5.3.2_Powershell.lnk на Рабочем столе или в меню "
            "Пуск. Установите ESP-IDF 5.3.2 через ESP-IDF Tools Installer и "
            "перезапустите приложение"
        )

    args = _read_shortcut_args(shortcut)
    profile = _profile_from_args(args)
    candidates = ([profile] if profile is not None else []) + list(_PROFILE_HINTS)
    profile = next((p for p in candidates if p is not None and p.is_file()), None)
    if profile is None:
        raise DeviceError(
            f"ярлык {shortcut} найден, но профиль {PROFILE_NAME} не найден. "
            "Проверьте установку IDF_v5.3.2_Powershell"
        )
    return IdfEnv(shortcut=shortcut, profile=profile, shortcut_args=args)


def validate_repo_url(url: str) -> str:
    url = str(url).strip()
    if not re.fullmatch(r"(?:https://|git@)[\w.\-:/~]+", url):
        raise DeviceError("некорректный URL репозитория: " + (url or "пусто"))
    return url


def validate_branch(branch: str) -> str:
    branch = str(branch).strip()
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._/\-]*", branch):
        raise DeviceError("некорректная ветка: " + (branch or "пусто"))
    return branch


def validate_source_dir(path: str | os.PathLike[str]) -> Path:
    dest = Path(path).expanduser()
    try:
        resolved = dest.resolve()
    except OSError as exc:
        raise DeviceError("некорректная папка исходников: " + str(exc)) from exc
    if resolved == Path(resolved.anchor) or resolved == Path.home().resolve():
        raise DeviceError("папка исходников не может быть корнем диска или домашней папкой")
    if any(ord(ch) > 127 for ch in str(resolved)):
        raise DeviceError(
            "путь исходников содержит не-ASCII символы: idf.py может не собрать "
            "прошивку. Выберите папку без кириллицы, например C:\\projects\\automatika_v2")
    return dest


def clone_args(url: str, branch: str, dest: str | os.PathLike[str]) -> list[str]:
    """Аргументы git clone; параметры не попадают в командную строку оболочки."""
    return [
        "git", "clone", "--single-branch", "--branch", validate_branch(branch),
        "--depth", "1", validate_repo_url(url), str(validate_source_dir(dest)),
    ]


def build_command(profile: str | os.PathLike[str], target: str = TARGET) -> list[str]:
    """Команда PowerShell, загружающая профиль IDF 5.3.2 и собирающая прошивку."""
    profile_path = Path(profile).expanduser()
    if not profile_path.is_file():
        raise DeviceError("профиль IDF не найден: " + str(profile_path))
    body = "; ".join([
        ". " + _ps_quote(str(profile_path)),
        f"idf.py set-target {shlex.quote(target)}",
        "if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }",
        "idf.py build",
        "exit $LASTEXITCODE",
    ])
    return ["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass",
            "-Command", body]


def flash_args_preview(port: str, build_dir: str | os.PathLike[str]) -> list[str]:
    files = {name: Path(build_dir) / name for name, _offset, _limit in usb.FLASH_PARTS}
    return usb.build_flash_args(port, files)


def _quote_preview(arg: str) -> str:
    return shlex.quote(arg)


def pipeline_preview(url: str, branch: str, dest: str | os.PathLike[str],
                     profile: str | os.PathLike[str], port: str) -> str:
    """Точные действия, которые увидит пользователь перед подтверждением."""
    clone = " ".join(_quote_preview(a) for a in clone_args(url, branch, dest))
    build = " ".join(_quote_preview(a) for a in build_command(profile))
    flash = " ".join(_quote_preview(a) for a in flash_args_preview(port, Path(dest) / "build"))
    return "\n".join([
        f"1. {clone}",
        f"2. {build}",
        f"3. {flash}",
    ])


def _run(args: Sequence[str], cwd: Path, log: LogFn | None, label: str) -> None:
    try:
        proc = subprocess.Popen(
            list(args), cwd=str(cwd), stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, text=True, encoding="utf-8",
            errors="replace", bufsize=1, creationflags=_CREATE_NO_WINDOW,
        )
    except FileNotFoundError as exc:
        raise DeviceError(f"не найдена программа {args[0]}: {exc}") from exc
    except OSError as exc:
        raise DeviceError(f"не удалось запустить {args[0]}: {exc}") from exc

    if proc.stdout is None:  # pragma: no cover — всегда запрашиваем PIPE
        proc.wait()
        raise DeviceError(f"не удалось прочитать вывод {args[0]}")
    for line in proc.stdout:
        text = line.rstrip()
        if text and log is not None:
            log(text)
    code = proc.wait()
    if code != 0:
        raise DeviceError(f"{label} завершился с кодом {code}")


def _git(args: Sequence[str], cwd: Path, log: LogFn | None, label: str) -> None:
    _run(["git", "-C", str(cwd)] + list(args), cwd, log, label)


def _current_branch(root: Path) -> str:
    try:
        done = subprocess.run(
            ["git", "-C", str(root), "rev-parse", "--abbrev-ref", "HEAD"],
            capture_output=True, text=True, encoding="utf-8", errors="replace",
            timeout=15, creationflags=_CREATE_NO_WINDOW,
        )
    except (OSError, subprocess.SubprocessError):
        return ""
    return done.stdout.strip() if done.returncode == 0 else ""


def clone_repo(url: str, branch: str, dest: str | os.PathLike[str],
               log: LogFn | None = None) -> Path:
    """Клонирует репозиторий или переключает уже клонированный на нужную ветку."""
    root = validate_source_dir(dest)
    url = validate_repo_url(url)
    branch = validate_branch(branch)

    if root.exists():
        if not (root / ".git").is_dir():
            if any(root.iterdir()):
                raise DeviceError(
                    f"папка {root} не пуста и не является git-репозиторием")
            root.rmdir()
        else:
            current = _current_branch(root)
            if current and current != branch:
                if log:
                    log(f"Переключаю существующий репозиторий: {current} → {branch}")
                _git(["checkout", branch], root, log, "git checkout")
            elif log:
                log(f"Репозиторий уже есть: {root} (ветка {current or branch})")
            return root

    root.parent.mkdir(parents=True, exist_ok=True)
    if log:
        log(f"git clone {url} → {root} (ветка {branch})")
    _run(clone_args(url, branch, root), root.parent, log, "git clone")
    if not (root / ".git").exists():
        raise DeviceError("git clone не создал репозиторий: " + str(root))
    return root


def update_repo(dest: str | os.PathLike[str], branch: str,
                log: LogFn | None = None) -> Path:
    """Обновляет уже клонированный репозиторий только fast-forward."""
    root = validate_source_dir(dest)
    branch = validate_branch(branch)
    if not (root / ".git").is_dir():
        raise DeviceError("репозиторий не найден: " + str(root))
    _git(["fetch", "origin", branch], root, log, "git fetch")
    _git(["checkout", branch], root, log, "git checkout")
    _git(["pull", "--ff-only", "origin", branch], root, log, "git pull")
    return root


def prepare_source(url: str, branch: str, dest: str | os.PathLike[str],
                   log: LogFn | None = None, update: bool = False) -> Path:
    if update and Path(dest).expanduser().is_dir() and (Path(dest).expanduser() / ".git").is_dir():
        return update_repo(dest, branch, log)
    return clone_repo(url, branch, dest, log)


def build_source(dest: str | os.PathLike[str], profile: str | os.PathLike[str],
                 log: LogFn | None = None) -> Path:
    """Собирает прошивку через профиль IDF 5.3.2 и проверяет результат."""
    root = validate_source_dir(dest)
    if not (root / "CMakeLists.txt").is_file():
        raise DeviceError("в папке нет CMakeLists.txt: " + str(root))
    command = build_command(profile)
    if log:
        log("idf.py set-target " + TARGET + " && idf.py build (профиль "
            + str(profile) + ")")
    _run(command, root, log, "idf.py")
    build_dir = root / "build"
    files = usb.locate_artifacts(build_dir)
    usb.check_sizes(files)
    if log:
        log("Файлы прошивки готовы: " + str(build_dir))
    return build_dir
