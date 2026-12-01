from __future__ import annotations

import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))

from tools import gen_route_policy  # noqa: E402

ROUTE_ENTRY = re.compile(
    r"\{[^{}]*?\.uri\s*=\s*\"([^\"]+)\"[^{}]*?"
    r"\.method\s*=\s*(HTTP_[A-Z]+)[^{}]*?"
    r"\.handler\s*=\s*([A-Za-z_][A-Za-z0-9_]*)[^{}]*?\}",
    re.S,
)
TABLE_ENTRY = re.compile(
    r'\{\s*"([^"]+)"\s*,\s*(HTTP_[A-Z]+)\s*,\s*"([^"]+)"\s*,\s*'
    r'(ROUTE_POLICY_[A-Z_]+)\s*,\s*(RL_BUCKET_[A-Z_]+)\s*\}'
)

WRAPPED_FILES = [
    ROOT / "main" / "web" / "web_api.c",
    ROOT / "main" / "web" / "actuator_test.c",
    ROOT / "main" / "web" / "web_alice.c",
]


def table_rows() -> set[tuple[str, str, str, str, str]]:
    text = gen_route_policy.OUTPUT.read_text(encoding="utf-8")
    return set(TABLE_ENTRY.findall(text))


class TestRoutePolicy(unittest.TestCase):
    def test_generated_table_is_current(self):
        self.assertEqual(gen_route_policy.main(["--check"]), 0)

    def test_every_wrapped_route_has_policy(self):
        rows = table_rows()
        registered = set()
        for path in WRAPPED_FILES:
            registered.update(ROUTE_ENTRY.findall(path.read_text(encoding="utf-8")))

        self.assertTrue(registered)
        table_routes = {(uri, method, handler) for uri, method, handler, *_ in rows}
        self.assertEqual(registered - table_routes, set())

        # У каждой записи заполнены политика и класс квоты.
        for uri, method, handler, policy, bucket in rows:
            self.assertTrue(uri, (uri, method))
            self.assertTrue(method.startswith("HTTP_"), method)
            self.assertTrue(handler, (uri, method))
            self.assertTrue(policy.startswith("ROUTE_POLICY_"), (uri, policy))
            self.assertTrue(bucket.startswith("RL_BUCKET_"), (uri, bucket))
            self.assertNotEqual(bucket, "RL_BUCKET_COUNT", uri)

    def test_policy_matrix(self):
        for uri, method, _handler, policy, _bucket in table_rows():
            if method != "HTTP_GET":
                self.assertNotEqual(policy, "ROUTE_POLICY_READ",
                                    (uri, method, policy))
            if uri.startswith("/api/") and uri != "/api/health":
                self.assertNotEqual(policy, "ROUTE_POLICY_PUBLIC_HEALTH", uri)
                self.assertNotIn(policy, ("ROUTE_POLICY_SKILL",), uri)
            if uri in ("/ws", "/ws/telemetry"):
                self.assertEqual(policy, "ROUTE_POLICY_WS", uri)
            if uri == "/api/ws-token":
                self.assertEqual(policy, "ROUTE_POLICY_WS_ISSUE", uri)
            if uri == "/api/config/generate-key":
                self.assertEqual(policy, "ROUTE_POLICY_BOOTSTRAP_ONCE", uri)

    def test_bootstrap_is_single_route(self):
        bootstrap = {uri for uri, _method, _handler, policy, _bucket
                     in table_rows()
                     if policy == "ROUTE_POLICY_BOOTSTRAP_ONCE"}
        self.assertEqual(bootstrap, {"/api/config/generate-key"})

    def test_setup_local_routes_are_limited(self):
        setup = {(uri, method) for uri, method, _handler, policy, _bucket
                 in table_rows()
                 if policy == "ROUTE_POLICY_SETUP_LOCAL"}
        self.assertEqual(setup, {
            ("/api/wifi", "HTTP_POST"),
            ("/api/wifi/scan", "HTTP_GET"),
            ("/api/wifi/scan", "HTTP_POST"),
            ("/api/wifi/status", "HTTP_GET"),
        })


if __name__ == "__main__":
    unittest.main()
