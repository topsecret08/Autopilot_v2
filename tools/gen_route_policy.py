#!/usr/bin/env python3
"""Генерация единой таблицы политик HTTP-маршрутов.

Источник — регистрационные массивы main/web/web_api.c и список маршрутов
вне web_api.c. Результат — main/web/route_policy_table.inc, который
включается route_policy.c. `--check` используется в CI.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WEB_API = ROOT / "main" / "web" / "web_api.c"
OUTPUT = ROOT / "main" / "web" / "route_policy_table.inc"

ROUTE_ENTRY = re.compile(
    r"\{[^{}]*?\.uri\s*=\s*\"([^\"]+)\"[^{}]*?"
    r"\.method\s*=\s*(HTTP_[A-Z]+)[^{}]*?"
    r"\.handler\s*=\s*([A-Za-z_][A-Za-z0-9_]*)[^{}]*?\}",
    re.S,
)
# Маршруты, регистрируемые вне web_api.c, но проходящие через общий wrapper.
EXTRA = [
    ("/ws/telemetry", "HTTP_GET", "ws_telemetry_handler", "ROUTE_POLICY_OPEN",
     "RL_BUCKET_WS"),
    ("/alice", "HTTP_POST", "h_alice", "ROUTE_POLICY_SKILL", "RL_BUCKET_API"),
    ("/api/diag/actuators", "HTTP_POST", "h_diag_actuators",
     "ROUTE_POLICY_SERVICE", "RL_BUCKET_CONFIG"),
    ("/api/diag/service", "HTTP_POST", "h_diag_service", "ROUTE_POLICY_OPEN",
     "RL_BUCKET_CONFIG"),
    ("/api/diag/status", "HTTP_GET", "h_diag_actuator_status",
     "ROUTE_POLICY_OPEN", "RL_BUCKET_API"),
    ("/api/diag/safety", "HTTP_GET", "h_diag_safety", "ROUTE_POLICY_OPEN",
     "RL_BUCKET_API"),
    ("/api/push/vapid", "HTTP_GET", "h_vapid", "ROUTE_POLICY_OPEN",
     "RL_BUCKET_API"),
    ("/api/push/subscribe", "HTTP_POST", "h_subscribe", "ROUTE_POLICY_OPEN",
     "RL_BUCKET_API"),
    ("/api/push/unsubscribe", "HTTP_POST", "h_unsubscribe", "ROUTE_POLICY_OPEN",
     "RL_BUCKET_API"),
    ("/api/push/test", "HTTP_POST", "h_test", "ROUTE_POLICY_OPEN",
     "RL_BUCKET_API"),
]


def infer_policy(uri: str) -> str:
    if uri == "/alice":
        return "ROUTE_POLICY_SKILL"
    if uri == "/api/diag/actuators":
        return "ROUTE_POLICY_SERVICE"
    return "ROUTE_POLICY_OPEN"


def bucket_for(uri: str) -> str:
    if uri in ("/ws", "/ws/telemetry"):
        return "RL_BUCKET_WS"
    if uri.startswith("/api/ota") or uri == "/api/backup/telegram":
        return "RL_BUCKET_OTA"
    if uri.startswith("/api/config") or uri == "/api/settings":
        return "RL_BUCKET_CONFIG"
    return "RL_BUCKET_API"


def build_table() -> list[tuple[str, str, str, str, str]]:
    src = WEB_API.read_text(encoding="utf-8")
    rows: list[tuple[str, str, str, str, str]] = []
    for uri, method, handler in ROUTE_ENTRY.findall(src):
        policy = infer_policy(uri)
        rows.append((uri, method, handler, policy, bucket_for(uri)))
    rows.extend(EXTRA)
    return sorted(set(rows))


def render(rows: list[tuple[str, str, str, str, str]]) -> str:
    lines = [
        "// Сгенерировано tools/gen_route_policy.py --write. Не редактировать.",
        "// Источник: main/web/web_api.c и список маршрутов вне web_api.c.",
        "",
    ]
    for uri, method, handler, policy, bucket in rows:
        lines.append(
            f'    {{ "{uri}", {method}, "{handler}", {policy}, {bucket} }},'
        )
    return "\n".join(lines) + "\n"


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args(argv)

    rows = build_table()
    content = render(rows)
    if args.check:
        current = OUTPUT.read_text(encoding="utf-8") if OUTPUT.exists() else ""
        if current != content:
            print("route policy table is out of date; run gen_route_policy.py --write")
            return 1
        print(f"route policy table is up to date ({len(rows)} routes)")
        return 0

    OUTPUT.write_text(content, encoding="utf-8")
    print(f"wrote {OUTPUT.relative_to(ROOT)} ({len(rows)} routes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
