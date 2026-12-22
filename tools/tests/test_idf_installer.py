from __future__ import annotations

import io
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools.configurator import idf_installer
from tools.configurator.core import DeviceError


class FakeResponse:
    def __init__(self, data: bytes):
        self._stream = io.BytesIO(data)
        self.headers = {"Content-Length": str(len(data))}

    def __enter__(self):
        return self

    def __exit__(self, *_args):
        self._stream.close()

    def read(self, size=-1):
        return self._stream.read(size)


class IdfInstallerTests(unittest.TestCase):
    def test_installer_args_pin_the_project_version(self):
        with tempfile.TemporaryDirectory() as tmp:
            executable = Path(tmp) / "setup.exe"
            executable.write_bytes(b"MZinstaller")
            args = idf_installer.installer_args(executable)

        self.assertEqual(args[-1], "/IDFVERSION=v5.3.2")
        self.assertEqual(args[0], str(executable.resolve()))

    def test_installer_args_reject_missing_exe(self):
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaises(DeviceError):
                idf_installer.installer_args(Path(tmp) / "missing.exe")

    def test_download_writes_to_cache_and_checks_publisher(self):
        payload = b"MZ" + b"esp-idf-installer"
        logs = []
        response = FakeResponse(payload)
        with tempfile.TemporaryDirectory() as tmp:
            with mock.patch.object(idf_installer.urllib.request, "urlopen",
                                   return_value=response) as urlopen:
                with mock.patch.object(idf_installer, "verify_authenticode",
                                       return_value="CN=Espressif Systems") as verify:
                    path = idf_installer.download_installer(logs.append, tmp)

            self.assertEqual(path.read_bytes(), payload)
            self.assertFalse(path.with_suffix(path.suffix + ".part").exists())

        request = urlopen.call_args.args[0]
        self.assertEqual(request.full_url, idf_installer.INSTALLER_URL)
        verify.assert_called_once_with(path)
        self.assertTrue(any("Подпись" in line for line in logs))

    def test_download_rejects_non_exe_content(self):
        response = FakeResponse(b"not an executable")
        with tempfile.TemporaryDirectory() as tmp:
            with mock.patch.object(idf_installer.urllib.request, "urlopen",
                                   return_value=response):
                with mock.patch.object(idf_installer, "verify_authenticode") as verify:
                    with self.assertRaises(DeviceError):
                        idf_installer.download_installer(cache_dir=tmp)
        verify.assert_not_called()

    def test_download_rejects_oversized_content_before_writing(self):
        class LargeResponse(FakeResponse):
            def __init__(self, data: bytes):
                super().__init__(data)
                self.headers = {
                    "Content-Length": str(idf_installer.MAX_INSTALLER_BYTES + 1)
                }

        with tempfile.TemporaryDirectory() as tmp:
            with mock.patch.object(idf_installer.urllib.request, "urlopen",
                                   return_value=LargeResponse(b"MZ")):
                with self.assertRaises(DeviceError):
                    idf_installer.download_installer(cache_dir=tmp)

    def test_authenticode_requires_espressif_publisher(self):
        completed = subprocess.CompletedProcess(args=[], returncode=0,
                                                stdout="CN=Espressif Systems", stderr="")
        with tempfile.TemporaryDirectory() as tmp:
            executable = Path(tmp) / "installer.exe"
            executable.write_bytes(b"MZinstaller")
            with mock.patch.object(idf_installer, "Path",
                                   side_effect=lambda _path: executable):
                with mock.patch.object(idf_installer.os, "name", "nt"):
                    with mock.patch.object(idf_installer.subprocess, "run",
                                           return_value=completed) as run:
                        subject = idf_installer.verify_authenticode(executable)
        self.assertEqual(subject, "CN=Espressif Systems")
        self.assertIn("Get-AuthenticodeSignature", run.call_args.args[0][-1])

    def test_authenticode_rejects_non_espressif_publisher(self):
        completed = subprocess.CompletedProcess(args=[], returncode=0,
                                                stdout="CN=Unknown Publisher", stderr="")
        with tempfile.TemporaryDirectory() as tmp:
            executable = Path(tmp) / "installer.exe"
            executable.write_bytes(b"MZinstaller")
            with mock.patch.object(idf_installer, "Path",
                                   side_effect=lambda _path: executable):
                with mock.patch.object(idf_installer.os, "name", "nt"):
                    with mock.patch.object(idf_installer.subprocess, "run",
                                           return_value=completed):
                        with self.assertRaises(DeviceError):
                            idf_installer.verify_authenticode(executable)

    def test_run_installer_verifies_signature_and_waits(self):
        with tempfile.TemporaryDirectory() as tmp:
            executable = Path(tmp) / "setup.exe"
            executable.write_bytes(b"MZinstaller")
            process = mock.Mock()
            process.wait.return_value = 0
            with mock.patch.object(idf_installer, "verify_authenticode",
                                   return_value="CN=Espressif Systems") as verify:
                with mock.patch.object(idf_installer.subprocess, "Popen",
                                       return_value=process) as popen:
                    result = idf_installer.run_installer(executable)

        self.assertEqual(result, 0)
        verify.assert_called_once_with(executable.resolve())
        self.assertEqual(popen.call_args.args[0][-1], "/IDFVERSION=v5.3.2")
        process.wait.assert_called_once_with()


if __name__ == "__main__":
    unittest.main()
