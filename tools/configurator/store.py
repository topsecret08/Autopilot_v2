"""Сохранённые устройства конфигуратора."""

from __future__ import annotations

import json
import os
from pathlib import Path

CONFIG_DIR = Path.home() / ".autopilot"
CONFIG_PATH = CONFIG_DIR / "configurator.json"

DEFAULT_BUILD = {
    "repo_url": "https://github.com/topsecret08/Autopilot_v2.git",
    "branch": "main",
    "source_dir": str(Path.home() / ".autopilot" / "src" / "autopilot_v2"),
    "idf_shortcut": "",
}

DEFAULT_UI = {
    "lang": "ru",
    "card_dir": "",
}


def load() -> dict:
    data = {"devices": [], "last": {}}
    try:
        raw = json.loads(CONFIG_PATH.read_text(encoding="utf-8"))
        if isinstance(raw, dict):
            if isinstance(raw.get("devices"), list):
                data["devices"] = [
                    {k: v for k, v in item.items() if k != "api_key"}
                    for item in raw["devices"] if isinstance(item, dict)
                ]
            if isinstance(raw.get("last"), dict):
                data["last"] = {k: v for k, v in raw["last"].items()
                                if k != "api_key"}
            for key in ("build", "ui"):
                if isinstance(raw.get(key), dict):
                    data[key] = raw[key]
    except (OSError, ValueError):
        pass
    return data


def save(data: dict) -> None:
    CONFIG_DIR.mkdir(parents=True, exist_ok=True)
    CONFIG_PATH.write_text(
        json.dumps(data, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8")
    if os.name != "nt":
        try:
            os.chmod(CONFIG_PATH, 0o600)
        except OSError:
            pass


def load_build() -> dict:
    """Настройки вкладки «Сборка из исходников»."""
    data = dict(DEFAULT_BUILD)
    saved = load().get("build")
    if isinstance(saved, dict):
        for key in DEFAULT_BUILD:
            if key in saved:
                data[key] = saved[key]
    return data


def remember_build(repo_url: str, branch: str, source_dir: str,
                   idf_shortcut: str = "") -> dict:
    data = load()
    data["build"] = {
        "repo_url": repo_url,
        "branch": branch,
        "source_dir": source_dir,
        "idf_shortcut": idf_shortcut,
    }
    save(data)
    return data["build"]


def load_ui() -> dict:
    """Настройки интерфейса: язык и папка TF-карты."""
    data = dict(DEFAULT_UI)
    saved = load().get("ui")
    if isinstance(saved, dict):
        for key in DEFAULT_UI:
            value = saved.get(key)
            if isinstance(value, str):
                data[key] = value
    return data


def remember_ui(**kwargs) -> dict:
    data = load()
    ui = dict(DEFAULT_UI)
    saved = data.get("ui")
    if isinstance(saved, dict):
        for key in DEFAULT_UI:
            if isinstance(saved.get(key), str):
                ui[key] = saved[key]
    for key, value in kwargs.items():
        if key in ui and value is not None:
            ui[key] = str(value)
    data["ui"] = ui
    save(data)
    return ui


def remember(host: str) -> dict:
    data = load()
    devices = [item for item in data["devices"]
               if isinstance(item, dict) and item.get("host") != host]
    entry = {"host": host}
    devices.insert(0, entry)
    data["devices"] = devices[:12]
    data["last"] = {"host": host}
    save(data)
    return data
