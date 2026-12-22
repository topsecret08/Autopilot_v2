"""Unit tests for the read-only on-device acceptance helper."""
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))

from hardware_acceptance import (
    build_ssl_context,
    finite_number,
    rssi_finding,
    sensor_sample_findings,
)


class HardwareAcceptanceTest(unittest.TestCase):
    def test_finite_number_rejects_nan_and_boolean(self):
        self.assertTrue(finite_number(12.5))
        self.assertFalse(finite_number(float("nan")))
        self.assertFalse(finite_number(float("inf")))
        self.assertFalse(finite_number(True))

    def test_tls_context_requires_tls_1_2_or_newer(self):
        verified = build_ssl_context(insecure=False)
        self.assertEqual(verified.minimum_version, __import__("ssl").TLSVersion.TLSv1_2)
        self.assertTrue(verified.check_hostname)
        self.assertEqual(verified.verify_mode, __import__("ssl").CERT_REQUIRED)

        local_test = build_ssl_context(insecure=True)
        self.assertEqual(local_test.minimum_version, __import__("ssl").TLSVersion.TLSv1_2)
        self.assertFalse(local_test.check_hostname)
        self.assertEqual(local_test.verify_mode, __import__("ssl").CERT_NONE)

    def test_rssi_thresholds(self):
        self.assertEqual(rssi_finding(-60)[0], "PASS")
        self.assertEqual(rssi_finding(-78)[0], "WARN")
        self.assertEqual(rssi_finding(-86)[0], "FAIL")
        self.assertEqual(rssi_finding(0)[0], "FAIL")

    def test_fresh_sensor_passes(self):
        result = sensor_sample_findings([
            {"idx": 0, "address": "28-0001", "temp": 22.4, "age_ms": 400}
        ])
        self.assertEqual(result[0][0], "PASS")

    def test_stale_and_disconnected_sensor_fail(self):
        stale = sensor_sample_findings([
            {"idx": 0, "temp": 22.4, "age_ms": 7000}
        ])
        self.assertTrue(any(level == "FAIL" and "stale" in message for level, message in stale))
        disconnected = sensor_sample_findings([
            {"idx": 0, "temp": -127.0, "age_ms": 300}
        ])
        self.assertTrue(any(level == "FAIL" and "sentinel" in message for level, message in disconnected))

    def test_empty_sensor_list_is_warning_not_false_pass(self):
        self.assertEqual(sensor_sample_findings([])[0][0], "WARN")

    def test_85_degree_startup_value_is_flagged(self):
        result = sensor_sample_findings([
            {"idx": 0, "temp": 85.0, "age_ms": 300}
        ])
        self.assertEqual(result[0][0], "WARN")


if __name__ == "__main__":
    unittest.main()
