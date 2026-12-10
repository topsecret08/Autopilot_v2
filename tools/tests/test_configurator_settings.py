"""Тесты файла настроек, TF-карты, обновления приложения и перевода."""

from __future__ import annotations

import ast
import tempfile
import unittest
from pathlib import Path

from tools.configurator import appupdate, i18n, settings_file, store

PKG = Path(__file__).resolve().parents[1] / "configurator"


def _call_strings(path: Path) -> list[str]:
    """Русские строки, переданные в t(...) внутри файла."""
    tree = ast.parse(path.read_text(encoding="utf-8"))
    strings: list[str] = []
    for node in ast.walk(tree):
        if not isinstance(node, ast.Call):
            continue
        func = node.func
        if not (isinstance(func, ast.Name) and func.id == "t"):
            continue
        if not node.args:
            continue
        strings.extend(_arg_strings(node.args[0]))
    return strings


def _arg_strings(node: ast.AST) -> list[str]:
    """Строки литерала t(...); для тернарного выражения — обе ветви."""
    if isinstance(node, ast.Constant) and isinstance(node.value, str):
        return [node.value]
    if isinstance(node, ast.IfExp):
        return _arg_strings(node.body) + _arg_strings(node.orelse)
    return []


class TestSettingsFile(unittest.TestCase):
    def _payload(self, secrets: bool = True) -> dict:
        return settings_file.build_settings(
            "automatika.local",
            {"hys": 0.5, "ctrl_mode": 1},
            {"ssid": "home", "pass": "secret"},
            {"uri": "mqtt://host", "user": "u", "pass": "p"},
            {"token": "t", "chat_id": "1", "webhook_secret": "w"},
            secrets,
        )

    def test_roundtrip(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "settings.json"
            settings_file.write_settings_file(path, self._payload())
            data = settings_file.read_settings_file(path)
        self.assertEqual(data["host"], "automatika.local")
        self.assertEqual(data["control"]["hys"], 0.5)
        self.assertEqual(data["wifi"]["pass"], "secret")

    def test_secrets_can_be_removed(self):
        data = self._payload(secrets=False)
        self.assertNotIn("pass", data["wifi"])
        self.assertNotIn("pass", data["mqtt"])
        self.assertNotIn("token", data["telegram"])
        self.assertNotIn("webhook_secret", data["telegram"])
        self.assertEqual(data["telegram"]["chat_id"], "1")

    def test_parse_rejects_broken_files(self):
        for bad in ("", "not json", "[]", '{"schema": 99}',
                    '{"schema": 1, "control": 5}'):
            with self.subTest(bad=bad):
                with self.assertRaises(settings_file.SettingsError):
                    settings_file.parse_settings(bad)

    def test_parse_drops_none_values(self):
        data = settings_file.parse_settings(
            '{"schema": 1, "control": {"hys": 1.0, "x": null}}')
        self.assertNotIn("x", data["control"])

    def test_card_write_read_and_images(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            target = settings_file.write_card(root, self._payload())
            self.assertEqual(target, root / "config" /
                             "automatika-settings.json")
            self.assertEqual(settings_file.read_card(root)["control"]["ctrl_mode"], 1)

            image = root / "panel.png"
            image.write_bytes(b"\x89PNG\r\n\x1a\n")
            copied = settings_file.copy_images(root, [image])
            self.assertEqual(copied[0].parent, root / "images")
            listed = settings_file.list_card_images(root)
            self.assertEqual([p.name for p in listed], ["panel.png"])

    def test_card_requires_folder(self):
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaises(settings_file.SettingsError):
                settings_file.read_card(Path(tmp) / "missing")
            with self.assertRaises(settings_file.SettingsError):
                settings_file.copy_images(Path(tmp), [Path(tmp) / "a.jpg"])

    def test_missing_card_settings(self):
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaises(settings_file.SettingsError):
                settings_file.read_card(tmp)


class TestAppUpdate(unittest.TestCase):
    def test_parse_version(self):
        self.assertEqual(appupdate.parse_version("v1.2.0"), (1, 2, 0))
        self.assertEqual(
            appupdate.parse_version("Automatika-v1.3.4.exe"), (1, 3, 4))
        self.assertEqual(appupdate.parse_version(""), ())

    def test_is_newer(self):
        self.assertTrue(appupdate.is_newer("v1.3.1", "1.3.0"))
        self.assertTrue(appupdate.is_newer("v1.4.0", "1.3.9"))
        self.assertFalse(appupdate.is_newer("v1.3.0", "1.3.0"))
        self.assertFalse(appupdate.is_newer("v1.2.9", "1.3.0"))
        self.assertFalse(appupdate.is_newer("", "1.3.0"))

    def test_pick_app_asset(self):
        release = {
            "tag_name": "v1.4.0",
            "assets": [
                {"name": "automatika-firmware-v1.4.0.zip",
                 "browser_download_url": "https://example.com/fw.zip"},
                {"name": "Automatika-v1.4.0.exe",
                 "browser_download_url": "https://example.com/app.exe"},
                {"name": "SHA256SUMS-app.txt",
                 "browser_download_url": "https://example.com/sums.txt"},
            ],
        }
        tag, name, url = appupdate.pick_app_asset(release)
        self.assertEqual(tag, "v1.4.0")
        self.assertEqual(name, "Automatika-v1.4.0.exe")
        self.assertEqual(url, "https://example.com/app.exe")

    def test_pick_app_asset_rejects_http(self):
        release = {"tag_name": "v1", "assets": [
            {"name": "Automatika-v1.exe", "browser_download_url": "http://x/y.exe"}]}
        with self.assertRaises(Exception):
            appupdate.pick_app_asset(release)

    def test_pick_app_asset_without_exe(self):
        with self.assertRaises(Exception):
            appupdate.pick_app_asset({"tag_name": "v1", "assets": []})

    def test_replace_script(self):
        text = appupdate.replace_script_text(
            r"C:\Apps\Automatika.exe", r"C:\Apps\Automatika-1.4.0.exe")
        self.assertIn(r"C:\Apps\Automatika.exe", text)
        self.assertIn(r"C:\Apps\Automatika-1.4.0.exe", text)
        self.assertIn("move /y", text)
        self.assertIn("start", text)


class TestI18n(unittest.TestCase):
    def setUp(self):
        i18n.set_language("ru")

    def tearDown(self):
        i18n.set_language("ru")

    def test_russian_is_default(self):
        self.assertEqual(i18n.get_language(), "ru")
        self.assertEqual(i18n.t("Быстрый старт"), "Быстрый старт")

    def test_english_translation(self):
        i18n.set_language("en")
        self.assertEqual(i18n.t("Быстрый старт"), "Quick start")
        self.assertEqual(i18n.t("Найдено: {count}", count=3), "Found: 3")

    def test_unknown_language_falls_back(self):
        self.assertEqual(i18n.set_language("de"), "ru")

    def test_unknown_text_is_kept(self):
        i18n.set_language("en")
        self.assertEqual(i18n.t("Произвольный текст"), "Произвольный текст")

    def test_every_gui_string_is_translated(self):
        missing = []
        for name in ("gui.py", "storage.py", "usb.py", "source_build.py",
                     "release.py", "core.py", "settings_file.py",
                     "appupdate.py"):
            for text in _call_strings(PKG / name):
                if not i18n.has_translation(text):
                    missing.append(f"{name}: {text}")
        self.assertEqual(missing, [], "Нет перевода: " + ", ".join(missing))

    def test_usb_and_build_messages_are_translated(self):
        """Сообщения USB и сборки есть в словаре и переводятся на английский."""
        texts = []
        for name in ("usb.py", "source_build.py", "release.py", "core.py",
                     "settings_file.py", "appupdate.py"):
            texts.extend(_call_strings(PKG / name))
        self.assertGreater(len(texts), 40)
        for text in texts:
            with self.subTest(text=text):
                self.assertTrue(i18n.has_translation(text))


class TestStoreUi(unittest.TestCase):
    def test_ui_settings_roundtrip(self):
        with tempfile.TemporaryDirectory() as tmp:
            old_dir, old_path = store.CONFIG_DIR, store.CONFIG_PATH
            store.CONFIG_DIR = Path(tmp)
            store.CONFIG_PATH = Path(tmp) / "configurator.json"
            try:
                self.assertEqual(store.load_ui()["lang"], "ru")
                store.remember_ui(lang="en")
                store.remember_ui(card_dir="D:\\")
                ui = store.load_ui()
                self.assertEqual(ui["lang"], "en")
                self.assertEqual(ui["card_dir"], "D:\\")
            finally:
                store.CONFIG_DIR, store.CONFIG_PATH = old_dir, old_path


if __name__ == "__main__":
    unittest.main()
