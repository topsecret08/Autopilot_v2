"""Файл настроек конфигуратора: экспорт, импорт и TF-карта.

Чистые функции без tkinter — используются GUI и unit-тестами.

Файл настроек — JSON со схемой SCHEMA_VERSION. На TF-карте он лежит в
`<корень карты>/config/automatika-settings.json`, картинки панели — в
`<корень карты>/images/`.
"""

from __future__ import annotations

import json
import shutil
from pathlib import Path
from typing import Any, Iterable

from .i18n import t

SCHEMA_VERSION = 1
SECTIONS = ("control", "wifi", "mqtt", "telegram")
SECRET_KEYS = {
    "wifi": ("pass",),
    "mqtt": ("pass",),
    "telegram": ("token", "webhook_secret"),
}
CARD_CONFIG_DIR = "config"
CARD_SETTINGS_NAME = "automatika-settings.json"
CARD_IMAGES_DIR = "images"
IMAGE_SUFFIXES = (".png", ".bmp", ".gif")


class SettingsError(ValueError):
    """Файл настроек или папка карты не подходят."""


def build_settings(host: str = "", control: dict | None = None,
                   wifi: dict | None = None, mqtt: dict | None = None,
                   telegram: dict | None = None,
                   include_secrets: bool = True) -> dict:
    """Собрать файл настроек из значений формы."""
    data: dict[str, Any] = {
        "schema": SCHEMA_VERSION,
        "app": "Automatika configurator",
        "host": str(host or ""),
        "control": dict(control or {}),
        "wifi": dict(wifi or {}),
        "mqtt": dict(mqtt or {}),
        "telegram": dict(telegram or {}),
    }
    if not include_secrets:
        for section, keys in SECRET_KEYS.items():
            for key in keys:
                data[section].pop(key, None)
    return data


def dump_settings(data: dict) -> str:
    return json.dumps(data, ensure_ascii=False, indent=2) + "\n"


def parse_settings(text: str) -> dict:
    """Разобрать и проверить файл настроек."""
    if not text.strip():
        raise SettingsError(t("пустой файл настроек"))
    try:
        raw = json.loads(text)
    except ValueError as exc:
        raise SettingsError(t("файл настроек не JSON")) from exc
    if not isinstance(raw, dict):
        raise SettingsError(t("в файле настроек нужен объект JSON"))
    schema = raw.get("schema", SCHEMA_VERSION)
    if not isinstance(schema, int) or isinstance(schema, bool):
        raise SettingsError(t("поле schema должно быть числом"))
    if schema < 1 or schema > SCHEMA_VERSION:
        raise SettingsError(t("неизвестная версия файла настроек: {schema}",
                               schema=schema))

    result: dict[str, Any] = {"schema": schema, "host": str(raw.get("host") or "")}
    for section in SECTIONS:
        value = raw.get(section)
        if value is None:
            value = {}
        if not isinstance(value, dict):
            raise SettingsError(t("раздел {section} повреждён",
                                  section=section))
        result[section] = {str(k): v for k, v in value.items() if v is not None}
    return result


def write_settings_file(path: str | Path, data: dict) -> Path:
    target = Path(path)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(dump_settings(data), encoding="utf-8")
    return target


def read_settings_file(path: str | Path) -> dict:
    try:
        text = Path(path).read_text(encoding="utf-8")
    except OSError as exc:
        raise SettingsError(t("файл не прочитан: {error}", error=exc)) from exc
    return parse_settings(text)


def card_root(path: str | Path) -> Path:
    """Проверить, что это папка карты или съёмного диска."""
    root = Path(path)
    if not root.exists():
        raise SettingsError(t("папка карты не найдена"))
    if not root.is_dir():
        raise SettingsError(t("это не папка карты"))
    return root


def card_settings_path(root: str | Path) -> Path:
    return Path(root) / CARD_CONFIG_DIR / CARD_SETTINGS_NAME


def card_images_dir(root: str | Path) -> Path:
    return Path(root) / CARD_IMAGES_DIR


def write_card(root: str | Path, data: dict) -> Path:
    """Записать файл настроек на карту."""
    base = card_root(root)
    target = card_settings_path(base)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(dump_settings(data), encoding="utf-8")
    return target


def read_card(root: str | Path) -> dict:
    base = card_root(root)
    target = card_settings_path(base)
    if not target.is_file():
        raise SettingsError(t("на карте нет {path}",
                              path=f"{CARD_CONFIG_DIR}/{CARD_SETTINGS_NAME}"))
    return read_settings_file(target)


def copy_images(root: str | Path, files: Iterable[str | Path]) -> list[Path]:
    """Скопировать картинки панели в папку images на карте."""
    base = card_root(root)
    folder = card_images_dir(base)
    folder.mkdir(parents=True, exist_ok=True)
    copied: list[Path] = []
    for item in files:
        source = Path(item)
        if not source.is_file():
            raise SettingsError(t("картинка не найдена: {name}",
                                  name=source.name))
        if source.suffix.lower() not in IMAGE_SUFFIXES:
            raise SettingsError(t("поддерживаются PNG, BMP и GIF: {name}",
                                  name=source.name))
        target = folder / source.name
        shutil.copy2(source, target)
        copied.append(target)
    return copied


def list_card_images(root: str | Path) -> list[Path]:
    folder = card_images_dir(root)
    if not folder.is_dir():
        return []
    return sorted(p for p in folder.iterdir()
                  if p.is_file() and p.suffix.lower() in IMAGE_SUFFIXES)
