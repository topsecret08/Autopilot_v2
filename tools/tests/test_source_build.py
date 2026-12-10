from __future__ import annotations

import io
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools.configurator import source_build, usb
from tools.configurator.core import DeviceError


def _touch(path: Path) -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b"x" * 16)
    return path


class IdfDetectionTest(unittest.TestCase):
    def test_requires_shortcut(self):
        with mock.patch.object(source_build, "shortcut_candidates", return_value=[]):
            with self.assertRaises(DeviceError) as ctx:
                source_build.find_idf()
        self.assertIn("IDF_v5.3.2_Powershell", str(ctx.exception))

    def test_profile_is_taken_from_shortcut_arguments(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            shortcut = _touch(root / source_build.SHORTCUT_NAME)
            profile = _touch(root / source_build.PROFILE_NAME)
            args = f'-NoProfile -Command "& {{. \'{profile}\'}}"'
            with mock.patch.object(source_build, "shortcut_candidates",
                                   return_value=[shortcut]):
                with mock.patch.object(source_build, "_read_shortcut_args",
                                       return_value=args):
                    env = source_build.find_idf()
        self.assertEqual(env.shortcut, shortcut)
        self.assertEqual(env.profile, profile)
        self.assertIn(str(profile), env.shortcut_args)

    def test_falls_back_to_known_profile_when_args_are_empty(self):
        with tempfile.TemporaryDirectory() as tmp:
            shortcut = _touch(Path(tmp) / source_build.SHORTCUT_NAME)
            profile = _touch(Path(tmp) / "fallback" / source_build.PROFILE_NAME)
            hints = (profile,)
            with mock.patch.object(source_build, "shortcut_candidates",
                                   return_value=[shortcut]):
                with mock.patch.object(source_build, "_read_shortcut_args",
                                       return_value=""):
                    with mock.patch.object(source_build, "_PROFILE_HINTS", hints):
                        env = source_build.find_idf()
        self.assertEqual(env.profile, profile)


class ArgumentValidationTest(unittest.TestCase):
    def test_clone_args_are_fixed_and_safe(self):
        args = source_build.clone_args(
            "https://github.com/topsecret08/automatika_v2.git", "main",
            r"C:\work\src\automatika_v2")
        self.assertEqual(args[:4], ["git", "clone", "--single-branch", "--branch"])
        self.assertIn("--depth", args)
        self.assertIn("main", args)
        self.assertIn("https://github.com/topsecret08/automatika_v2.git", args)

    def test_bad_branch_and_url_are_rejected(self):
        with self.assertRaises(DeviceError):
            source_build.validate_branch("main; rm -rf /")
        with self.assertRaises(DeviceError):
            source_build.validate_repo_url("file:///etc/passwd")
        with self.assertRaises(DeviceError):
            source_build.validate_source_dir(Path.home())

    def test_cyrillic_source_path_is_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaises(DeviceError) as ctx:
                source_build.validate_source_dir(Path(tmp) / "Проект")
        self.assertIn("кириллицы", str(ctx.exception))

    def test_build_command_loads_idf_profile_first(self):
        with tempfile.TemporaryDirectory() as tmp:
            profile = _touch(Path(tmp) / source_build.PROFILE_NAME)
            cmd = source_build.build_command(profile)
        self.assertEqual(cmd[0], "powershell.exe")
        self.assertIn("-ExecutionPolicy", cmd)
        body = cmd[-1]
        self.assertLess(body.index(str(profile)), body.index("idf.py set-target"))
        self.assertIn("idf.py build", body)
        self.assertIn("$LASTEXITCODE", body)

    def test_hmi_build_command_targets_separate_project(self):
        with tempfile.TemporaryDirectory() as tmp:
            profile = _touch(Path(tmp) / source_build.PROFILE_NAME)
            cmd = source_build.hmi_build_command(profile)
        body = cmd[-1]
        self.assertIn(f"idf.py -C {source_build.HMI_PROJECT} set-target", body)
        self.assertIn(f"idf.py -C {source_build.HMI_PROJECT} build", body)
        self.assertLess(body.index(str(profile)), body.index("idf.py -C"))

    def test_preview_shows_exact_flash_arguments(self):
        args = source_build.flash_args_preview("COM6", r"C:\work\src\automatika_v2\build")
        self.assertEqual(args[args.index("--port") + 1], "COM6")
        written = [args[i] for i, a in enumerate(args) if a.startswith("0x")]
        self.assertEqual(written, [f"0x{o:X}" for _n, o, _l in usb.FLASH_PARTS])


class RunCommandTest(unittest.TestCase):
    def test_output_is_logged_and_failure_raises(self):
        class Proc:
            stdout = io.StringIO("Connecting...\nWriting...\n")

            def wait(self):
                return 2

        lines: list[str] = []
        with mock.patch.object(source_build.subprocess, "Popen", return_value=Proc()):
            with self.assertRaises(DeviceError) as ctx:
                source_build._run(["fake"], Path.cwd(), lines.append, "fake")
        self.assertEqual(lines, ["Connecting...", "Writing..."])
        self.assertIn("кодом 2", str(ctx.exception))

    def test_success_returns(self):
        class Proc:
            stdout = io.StringIO("ok\n")

            def wait(self):
                return 0

        with mock.patch.object(source_build.subprocess, "Popen", return_value=Proc()):
            source_build._run(["fake"], Path.cwd(), None, "fake")


class SourceWorkflowTest(unittest.TestCase):
    def test_clone_creates_repo(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "src" / "automatika_v2"

            def fake_run(args, cwd, log, label):
                (root / ".git").mkdir(parents=True, exist_ok=True)

            with mock.patch.object(source_build, "_run", side_effect=fake_run):
                result = source_build.clone_repo(
                    source_build.REPO_URL, "main", root)
            self.assertEqual(result, root)
            self.assertTrue((root / ".git").is_dir())

    def test_existing_repo_switches_branch_without_clone(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "automatika_v2"
            (root / ".git").mkdir(parents=True)
            calls = []
            with mock.patch.object(source_build, "_current_branch", return_value="old"):
                with mock.patch.object(source_build, "_git",
                                       side_effect=lambda *a: calls.append(a)):
                    with mock.patch.object(source_build, "_run",
                                           side_effect=AssertionError("clone called")):
                        result = source_build.clone_repo(
                            source_build.REPO_URL, "main", root)
        self.assertEqual(result, root)
        self.assertEqual(calls[0][0], ["checkout", "main"])

    def test_update_uses_fast_forward_only(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "automatika_v2"
            (root / ".git").mkdir(parents=True)
            calls = []
            with mock.patch.object(source_build, "_git",
                                   side_effect=lambda *a: calls.append(a[0])):
                source_build.update_repo(root, "main")
        self.assertEqual([c[0] for c in calls], ["fetch", "checkout", "pull"])
        self.assertIn("--ff-only", calls[2])

    def test_build_requires_idf_profile_and_finds_artifacts(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "automatika_v2"
            profile = _touch(Path(tmp) / source_build.PROFILE_NAME)
            _touch(root / "CMakeLists.txt")

            def fake_run(args, cwd, log, label):
                for name, _o, _l in usb.FLASH_PARTS:
                    _touch(Path(cwd) / "build" / name)

            with mock.patch.object(source_build, "_run", side_effect=fake_run):
                build_dir = source_build.build_source(root, profile)
            self.assertEqual(build_dir, root / "build")
            self.assertTrue((build_dir / "automatika_v2.bin").is_file())

    def test_build_refuses_when_idf_profile_missing(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "automatika_v2"
            _touch(root / "CMakeLists.txt")
            with self.assertRaises(DeviceError):
                source_build.build_source(root, Path(tmp) / "missing.ps1")

    def test_hmi_build_finds_panel_artifact(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "automatika_v2"
            profile = _touch(Path(tmp) / source_build.PROFILE_NAME)
            project = root / source_build.HMI_PROJECT
            _touch(project / "CMakeLists.txt")

            def fake_run(args, cwd, log, label):
                artifact = project / "build" / source_build.HMI_BIN
                _touch(artifact)

            with mock.patch.object(source_build, "_run", side_effect=fake_run):
                build_dir = source_build.build_hmi_source(root, profile)
            self.assertEqual(build_dir, project / "build")
            self.assertTrue((build_dir / source_build.HMI_BIN).is_file())

    def test_hmi_build_requires_project(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "automatika_v2"
            profile = _touch(Path(tmp) / source_build.PROFILE_NAME)
            _touch(root / "CMakeLists.txt")
            with self.assertRaises(DeviceError):
                source_build.build_hmi_source(root, profile)

    def test_pipeline_preview_contains_all_three_steps(self):
        with tempfile.TemporaryDirectory() as tmp:
            profile = _touch(Path(tmp) / source_build.PROFILE_NAME)
            text = source_build.pipeline_preview(
                source_build.REPO_URL, "main", Path(tmp) / "src", profile, "COM6")
        self.assertIn("git clone", text)
        self.assertIn("idf.py build", text)
        self.assertIn("--port COM6", text)
        self.assertIn("0x20000", text)


if __name__ == "__main__":
    unittest.main()
