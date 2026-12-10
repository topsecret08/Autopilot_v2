#!/usr/bin/env python3
"""Генерация единой таблицы политик HTTP-маршрутов.

Источник — регистрационные массивы main/web/web_api.c и объявления
аутентификации в телах handler'ов. Результат — main/web/route_policy_table.inc,
который включается route_policy.c. `--check` используется в CI.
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
HANDLER_START = re.compile(
    r"static esp_err_t\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(\s*httpd_req_t\s*\*[^)]*\)\s*\{"
)

# Явные исключения: их политика не выводится из текста handler'а.
OVERRIDES = {
    ("/api/health", "HTTP_GET"): "ROUTE_POLICY_PUBLIC_HEALTH",
    ("/api/ws-token", "HTTP_GET"): "ROUTE_POLICY_WS_ISSUE",
    ("/api/config/generate-key", "HTTP_POST"): "ROUTE_POLICY_BOOTSTRAP_ONCE",
    ("/ws", "HTTP_GET"): "ROUTE_POLICY_WS",
    ("/api/wifi", "HTTP_POST"): "ROUTE_POLICY_SETUP_LOCAL",
    ("/api/wifi/status", "HTTP_GET"): "ROUTE_POLICY_SETUP_LOCAL",
    ("/api/wifi/scan", "HTTP_GET"): "ROUTE_POLICY_SETUP_LOCAL",
    ("/api/wifi/scan", "HTTP_POST"): "ROUTE_POLICY_SETUP_LOCAL",
}

# Маршруты, регистрируемые вне web_api.c, но проходящие через общий wrapper.
EXTRA = [
    ("/ws/telemetry", "HTTP_GET", "ws_telemetry_handler", "ROUTE_POLICY_WS",
     "RL_BUCKET_WS"),
    ("/alice", "HTTP_POST", "h_alice", "ROUTE_POLICY_SKILL", "RL_BUCKET_API"),
    ("/api/diag/actuators", "HTTP_POST", "h_diag_actuators",
     "ROUTE_POLICY_SERVICE", "RL_BUCKET_CONFIG"),
    ("/api/diag/service", "HTTP_POST", "h_diag_service", "ROUTE_POLICY_KEY",
     "RL_BUCKET_CONFIG"),
    ("/api/diag/status", "HTTP_GET", "h_diag_actuator_status",
     "ROUTE_POLICY_KEY", "RL_BUCKET_API"),
    ("/api/diag/safety", "HTTP_GET", "h_diag_safety", "ROUTE_POLICY_KEY",
     "RL_BUCKET_API"),
    ("/api/push/vapid", "HTTP_GET", "h_vapid", "ROUTE_POLICY_READ",
     "RL_BUCKET_API"),
    ("/api/push/subscribe", "HTTP_POST", "h_subscribe", "ROUTE_POLICY_KEY",
     "RL_BUCKET_API"),
    ("/api/push/unsubscribe", "HTTP_POST", "h_unsubscribe", "ROUTE_POLICY_KEY",
     "RL_BUCKET_API"),
    ("/api/push/test", "HTTP_POST", "h_test", "ROUTE_POLICY_KEY",
     "RL_BUCKET_API"),
]


def handler_bodies(src: str) -> dict[str, str]:
    starts = list(HANDLER_START.finditer(src))
    bodies: dict[str, str] = {}
    for i, m in enumerate(starts):
        end = starts[i + 1].start() if i + 1 < len(starts) else len(src)
        bodies[m.group(1)] = src[m.end():end]
    return bodies


def infer_policy(uri: str, method: str, handler: str,
                 bodies: dict[str, str]) -> str:
    key = (uri, method)
    if key in OVERRIDES:
        return OVERRIDES[key]

    body = bodies.get(handler, "")
    if "api_check_setup_auth(" in body:
        policy = "ROUTE_POLICY_SETUP_LOCAL"
    elif ("api_check_read_auth(" in body
          and "api_check_auth(" not in body
          and "api_check_setup_auth(" not in body):
        policy = "ROUTE_POLICY_READ"
    else:
        policy = "ROUTE_POLICY_KEY"

    # POST/PUT/DELETE не должны использовать read-only политику.
    if method != "HTTP_GET" and policy == "ROUTE_POLICY_READ":
        policy = "ROUTE_POLICY_KEY"
    return policy


def bucket_for(uri: str, method: str, policy: str) -> str:
    if policy == "ROUTE_POLICY_WS":
        return "RL_BUCKET_WS"
    if policy == "ROUTE_POLICY_WS_ISSUE" or policy == "ROUTE_POLICY_BOOTSTRAP_ONCE":
        return "RL_BUCKET_AUTH"
    if uri.startswith("/api/ota") or uri == "/api/backup/telegram":
        return "RL_BUCKET_OTA"
    if uri.startswith("/api/config") or uri == "/api/settings":
        return "RL_BUCKET_CONFIG"
    return "RL_BUCKET_API"


def build_table() -> list[tuple[str, str, str, str, str]]:
    src = WEB_API.read_text(encoding="utf-8")
    bodies = handler_bodies(src)
    rows: list[tuple[str, str, str, str, str]] = []
    for uri, method, handler in ROUTE_ENTRY.findall(src):
        policy = infer_policy(uri, method, handler, bodies)
        rows.append((uri, method, handler, policy,
                     bucket_for(uri, method, policy)))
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

    content = render(build_table())
    if args.check:
        current = OUTPUT.read_text(encoding="utf-8") if OUTPUT.exists() else ""
        if current != content:
            print("route policy table is out of date; run gen_route_policy.py --write")
            return 1
        print(f"route policy table is up to date ({len(build_table())} routes)")
        return 0

    OUTPUT.write_text(content, encoding="utf-8")
    print(f"wrote {OUTPUT.relative_to(ROOT)} ({len(build_table())} routes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
