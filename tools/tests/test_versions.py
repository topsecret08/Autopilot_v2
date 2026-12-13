from __future__ import annotations

import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))

from tools import check_versions, gen_release_metadata, gen_version_header  # noqa: E402


class TestVersions(unittest.TestCase):
    def test_numeric_version(self):
        self.assertEqual(gen_version_header.numeric_version("V1.0.1"), (1, 0, 1))
        self.assertEqual(gen_version_header.numeric_version("v12.3.4-hmi1"),
                         (12, 3, 4))
        with self.assertRaises(ValueError):
            gen_version_header.numeric_version("not-a-version")

    def test_generated_header_is_current(self):
        self.assertEqual(gen_version_header.main(["--check"]), 0)

    def test_consistency_check(self):
        self.assertEqual(check_versions.check(), [])
        self.assertEqual(check_versions.main(["--check"]), 0)

    def test_release_metadata_uses_json(self):
        data = json.loads(check_versions.VERSION_JSON.read_text(encoding="utf-8"))
        self.assertEqual(gen_release_metadata.project_version(),
                         data["controller"]["version"])

    def test_checker_detects_version_drift(self):
        rel = {
            "VERSION_JSON": "VERSION.json",
            "VERSION_H": "main/version.h",
            "CONFIG_H": "main/config.h",
            "META_PY": "tools/gen_release_metadata.py",
            "BUILD_YML": ".github/workflows/build.yml",
            "GRADLE_KTS": "android/app/build.gradle.kts",
            "PWA_MANIFEST": "littlefs/manifest.json",
            "PWA_APP_JS": "littlefs/js/app.js",
        }
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for attr, name in rel.items():
                src = ROOT / name
                dst = root / name
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy(src, dst)

            data = json.loads((root / "VERSION.json").read_text(encoding="utf-8"))
            data["controller"]["version"] = "V2.0.0"
            data["compatibility"]["controller_min"] = "V2.0.0"
            (root / "VERSION.json").write_text(json.dumps(data), encoding="utf-8")

            patches = [mock.patch.object(check_versions, attr, root / name)
                       for attr, name in rel.items()]
            for patch in patches:
                patch.start()
            try:
                errors = check_versions.check()
            finally:
                for patch in reversed(patches):
                    patch.stop()

            self.assertTrue(any("FW_VERSION" in error for error in errors), errors)


if __name__ == "__main__":
    unittest.main()
