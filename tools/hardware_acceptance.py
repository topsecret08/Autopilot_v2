#!/usr/bin/env python3
"""Read-only acceptance checks for a physical Autopilot controller.

This tool performs GET requests and a WebSocket handshake only. It never
sends commands that could change controller state or energize an output.
"""
from __future__ import annotations

import argparse
import base64
import json
import math
import os
import socket
import ssl
import struct
import sys
import time
from urllib.parse import urljoin, urlsplit
from urllib.request import Request, urlopen


def finite_number(value: object) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(float(value))


def sensor_sample_findings(samples: object) -> list[tuple[str, str]]:
    """Return (severity, message) findings for /api/diag/sensors data."""
    findings: list[tuple[str, str]] = []
    if not isinstance(samples, list) or not samples:
        return [("WARN", "DS18B20 list is empty; check installed hardware profile")]
    for index, sample in enumerate(samples):
        if not isinstance(sample, dict):
            findings.append(("FAIL", f"sensor[{index}] is not an object"))
            continue
        temp = sample.get("temp")
        age = sample.get("age_ms")
        label = str(sample.get("address") or sample.get("idx", index))
        if not finite_number(temp):
            findings.append(("FAIL", f"sensor {label}: temperature is not finite"))
        elif float(temp) <= -126.0:
            findings.append(("FAIL", f"sensor {label}: disconnected/invalid sentinel {temp}"))
        elif abs(float(temp) - 85.0) < 0.01:
            findings.append(("WARN", f"sensor {label}: 85 °C startup sentinel or real hot reading; verify against reference"))
        if not finite_number(age):
            findings.append(("FAIL", f"sensor {label}: age_ms is missing or invalid"))
        elif float(age) > 5000:
            findings.append(("FAIL", f"sensor {label}: stale sample age {int(age)} ms"))
    return findings or [("PASS", f"{len(samples)} DS18B20 sample(s) are finite and fresh")]


def build_ssl_context(insecure: bool = False) -> ssl.SSLContext:
    """Create a TLS 1.2+ client context; optionally skip certificate checks.

    --insecure is intended only for local devices using self-signed test
    certificates. It never downgrades the negotiated TLS protocol.
    """
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    context.minimum_version = ssl.TLSVersion.TLSv1_2
    if insecure:
        context.check_hostname = False
        context.verify_mode = ssl.CERT_NONE
    else:
        context.load_default_certs()
        context.check_hostname = True
        context.verify_mode = ssl.CERT_REQUIRED
    return context


def rssi_finding(value: object) -> tuple[str, str]:
    if not finite_number(value) or int(value) == 0:
        return "FAIL", "controller has no associated Wi-Fi RSSI (0 or missing)"
    rssi = int(value)
    if rssi >= -75:
        return "PASS", f"controller Wi-Fi RSSI {rssi} dBm"
    if rssi >= -80:
        return "WARN", f"weak Wi-Fi RSSI {rssi} dBm; improve AP/antenna placement"
    return "FAIL", f"very weak Wi-Fi RSSI {rssi} dBm; do not accept network coverage"


class Report:
    def __init__(self) -> None:
        self.items: list[tuple[str, str, str]] = []

    def add(self, status: str, name: str, detail: str) -> None:
        self.items.append((status, name, detail))
        print(f"[{status:6}] {name}: {detail}")

    def finish(self) -> int:
        counts = {key: sum(1 for item in self.items if item[0] == key)
                  for key in ("PASS", "WARN", "FAIL", "MANUAL")}
        print("\n--- Summary ---")
        print("  " + "  ".join(f"{key}={value}" for key, value in counts.items()))
        print("MANUAL means physical output tests were intentionally not attempted.")
        return 1 if counts["FAIL"] else 0


def read_exact(reader, size: int) -> bytes:
    data = reader.read(size)
    if data is None or len(data) != size:
        raise OSError("connection closed while reading WebSocket frame")
    return data


def websocket_telemetry(base_url: str, timeout: float, context: ssl.SSLContext) -> dict:
    parsed = urlsplit(base_url)
    secure = parsed.scheme == "https"
    host = parsed.hostname
    if not host:
        raise ValueError("invalid controller URL")
    port = parsed.port or (443 if secure else 80)
    sock = socket.create_connection((host, port), timeout=timeout)
    if secure:
        sock = context.wrap_socket(sock, server_hostname=host)
    sock.settimeout(timeout)
    reader = sock.makefile("rb")
    key = base64.b64encode(os.urandom(16)).decode("ascii")
    host_header = host if parsed.port is None else f"{host}:{parsed.port}"
    request = (
        "GET /ws/telemetry HTTP/1.1\r\n"
        f"Host: {host_header}\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        f"Sec-WebSocket-Key: {key}\r\n"
        "Sec-WebSocket-Version: 13\r\n\r\n"
    )
    try:
        sock.sendall(request.encode("ascii"))
        status = reader.readline().decode("latin-1").strip()
        headers = {}
        while True:
            line = reader.readline()
            if not line or line in (b"\r\n", b"\n"):
                break
            decoded = line.decode("latin-1").strip()
            if ":" in decoded:
                name, value = decoded.split(":", 1)
                headers[name.lower()] = value.strip()
        if " 101 " not in f" {status} ":
            raise OSError(f"WebSocket upgrade rejected: {status}")
        if headers.get("upgrade", "").lower() != "websocket":
            raise OSError("missing Upgrade: websocket response header")

        first, second = read_exact(reader, 2)
        opcode = first & 0x0F
        length = second & 0x7F
        if length == 126:
            length = struct.unpack("!H", read_exact(reader, 2))[0]
        elif length == 127:
            length = struct.unpack("!Q", read_exact(reader, 8))[0]
        if second & 0x80:
            mask = read_exact(reader, 4)
            payload = bytearray(read_exact(reader, length))
            for i in range(length):
                payload[i] ^= mask[i % 4]
            data = bytes(payload)
        else:
            data = read_exact(reader, length)
        if opcode != 0x1:
            raise OSError(f"expected telemetry text frame, got opcode {opcode}")
        result = json.loads(data.decode("utf-8"))
        if not isinstance(result, dict):
            raise ValueError("telemetry frame is not a JSON object")
        return result
    finally:
        try:
            reader.close()
        finally:
            sock.close()


def get_bytes(base_url: str, path: str, timeout: float,
              context: ssl.SSLContext) -> tuple[bytes, float, str]:
    url = urljoin(base_url.rstrip("/") + "/", path.lstrip("/"))
    request = Request(url, headers={"Accept": "*/*", "Cache-Control": "no-cache"})
    started = time.monotonic()
    with urlopen(request, timeout=timeout, context=context) as response:
        payload = response.read(1024 * 1024 + 1)
        if len(payload) > 1024 * 1024:
            raise ValueError("response exceeds 1 MiB safety limit")
        content_type = response.headers.get("Content-Type", "")
    return payload, (time.monotonic() - started) * 1000.0, content_type


def get_json(base_url: str, path: str, timeout: float,
             context: ssl.SSLContext) -> tuple[object, float]:
    payload, elapsed, _ = get_bytes(base_url, path, timeout, context)
    return json.loads(payload.decode("utf-8")), elapsed


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--url", default="http://autopilot.local",
                        help="controller base URL, e.g. http://autopilot.local")
    parser.add_argument("--insecure", action="store_true",
                        help="allow self-signed HTTPS certificate (diagnostic use only)")
    parser.add_argument("--require-hmi", action="store_true",
                        help="treat unavailable HMI CAN/data service as FAIL")
    parser.add_argument("--samples", type=int, default=10,
                        help="number of one-second Wi-Fi/API samples (default: 10)")
    parser.add_argument("--interval", type=float, default=1.0,
                        help="delay between network samples in seconds")
    parser.add_argument("--timeout", type=float, default=4.0,
                        help="per-request timeout in seconds")
    args = parser.parse_args()

    if args.samples < 1 or args.samples > 3600 or args.interval < 0 or args.timeout <= 0:
        parser.error("samples must be 1..3600; interval >= 0; timeout > 0")
    parsed = urlsplit(args.url)
    if parsed.scheme not in ("http", "https") or not parsed.hostname:
        parser.error("--url must be an http:// or https:// URL")

    context = build_ssl_context(insecure=args.insecure)
    report = Report()
    base = args.url.rstrip("/")

    try:
        _, latency, content_type = get_bytes(base, "/", args.timeout, context)
        report.add("PASS", "PWA root", f"HTTP reachable in {latency:.0f} ms ({content_type or 'unknown content type'})")
    except Exception as exc:
        report.add("FAIL", "PWA root", str(exc))

    try:
        manifest, latency = get_json(base, "/manifest.json", args.timeout, context)
        ok = isinstance(manifest, dict) and bool(manifest.get("name") or manifest.get("short_name"))
        report.add("PASS" if ok else "FAIL", "PWA manifest",
                   f"valid manifest in {latency:.0f} ms" if ok else "manifest JSON has no app name")
    except Exception as exc:
        report.add("FAIL", "PWA manifest", str(exc))

    health = state = safety = sensors = storage = preflight = None
    for path, target in (
        ("/api/health", "health"),
        ("/api/state", "state"),
        ("/api/safety", "safety"),
        ("/api/diag/sensors", "sensors"),
        ("/api/storage/status?refresh=1", "storage"),
        ("/api/preflight", "preflight"),
    ):
        try:
            value, latency = get_json(base, path, args.timeout, context)
            if not isinstance(value, (dict, list)):
                raise ValueError("unexpected JSON response type")
            if target == "health":
                health = value
            elif target == "state":
                state = value
            elif target == "safety":
                safety = value
            elif target == "sensors":
                sensors = value
            elif target == "storage":
                storage = value
            elif target == "preflight":
                preflight = value
            report.add("PASS", path, f"JSON response in {latency:.0f} ms")
        except Exception as exc:
            report.add("FAIL", path, str(exc))

    if isinstance(health, dict):
        level = health.get("level")
        if level == "ok":
            report.add("PASS", "controller health", "level=ok")
        elif level == "degraded":
            report.add("WARN", "controller health", f"level=degraded; reason={health.get('reason', '')}")
        else:
            report.add("FAIL", "controller health", f"level={level!r}; reason={health.get('reason', '')}")
        status, detail = rssi_finding(health.get("wifi_rssi"))
        report.add(status, "Wi-Fi RSSI", detail)
    else:
        report.add("FAIL", "controller health", "health endpoint unavailable")

    if isinstance(state, dict):
        running = state.get("running")
        power = state.get("power")
        if running == 0 and finite_number(power) and abs(float(power)) < 0.1:
            report.add("PASS", "safe idle state", "process stopped and requested power is zero")
        else:
            report.add("FAIL", "safe idle state",
                       f"expected running=0 and power=0; got running={running!r}, power={power!r}")
    else:
        report.add("FAIL", "safe idle state", "state endpoint unavailable")

    if isinstance(safety, dict):
        ok = safety.get("safety") == 1 and safety.get("estop") == 0
        report.add("PASS" if ok else "FAIL", "software safety state",
                   f"safety={safety.get('safety')!r}, estop={safety.get('estop')!r}")
    else:
        report.add("FAIL", "software safety state", "safety endpoint unavailable")

    if isinstance(sensors, list):
        for status, detail in sensor_sample_findings(sensors):
            report.add(status, "DS18B20", detail)
    else:
        report.add("FAIL", "DS18B20", "sensor diagnostics unavailable")

    if isinstance(preflight, dict):
        checks = preflight.get("checks", {})
        cube_ok = isinstance(checks, dict) and checks.get("cube_sensor") is True
        estop_ok = isinstance(checks, dict) and checks.get("estop_clear") is True
        report.add("PASS" if cube_ok else "FAIL", "cube sensor role",
                   "preflight confirms cube_sensor" if cube_ok else "preflight does not confirm cube_sensor")
        report.add("PASS" if estop_ok else "FAIL", "preflight E-STOP",
                   "E-STOP clear" if estop_ok else "E-STOP is active or status unavailable")
        if preflight.get("ready") is True:
            report.add("PASS", "preflight", "ready=true")
        else:
            report.add("WARN", "preflight", f"ready=false; warnings={preflight.get('warnings', 'n/a')}")
    else:
        report.add("FAIL", "preflight", "preflight endpoint unavailable")

    if isinstance(storage, dict):
        data = storage.get("data_service", {})
        can_ready = isinstance(data, dict) and data.get("can_control_ready") is True
        service_status = data.get("status") if isinstance(data, dict) else None
        can_status = "PASS" if can_ready else ("FAIL" if args.require_hmi else "WARN")
        report.add(can_status, "HMI CAN",
                   f"can_control_ready={can_ready}, last_cmd_age_ms={data.get('can_last_cmd_age_ms') if isinstance(data, dict) else None}")
        if service_status == "available":
            report.add("PASS", "HMI data service", "service responded to controller probe")
        elif args.require_hmi:
            report.add("FAIL", "HMI data service", f"status={service_status!r}; reason={data.get('reason') if isinstance(data, dict) else 'n/a'}")
        else:
            report.add("WARN", "HMI data service", f"status={service_status!r}; configured URL alone is not proof of connectivity")
    else:
        report.add("FAIL" if args.require_hmi else "WARN", "HMI", "storage status unavailable")

    try:
        frame = websocket_telemetry(base, args.timeout, context)
        required = ("tc", "ts", "p", "sa", "es")
        missing = [key for key in required if key not in frame]
        numeric_ok = all(finite_number(frame.get(key)) for key in ("tc", "ts", "p"))
        if missing or not numeric_ok:
            report.add("FAIL", "WebSocket telemetry", f"missing={missing}; finite numeric fields={numeric_ok}")
        elif frame.get("sa") != 1 or frame.get("es") != 0:
            report.add("FAIL", "WebSocket safety fields",
                       f"sa={frame.get('sa')!r}, es={frame.get('es')!r}")
        else:
            report.add("PASS", "WebSocket telemetry",
                       f"live frame received; mode={frame.get('mode', 'n/a')}, power={frame.get('p')}%")
    except Exception as exc:
        report.add("FAIL", "WebSocket telemetry", str(exc))

    successful = 0
    latencies = []
    rssi_values = []
    for sample in range(args.samples):
        try:
            sample_health, elapsed = get_json(base, "/api/health", args.timeout, context)
            if not isinstance(sample_health, dict):
                raise ValueError("health response is not an object")
            successful += 1
            latencies.append(elapsed)
            if finite_number(sample_health.get("wifi_rssi")) and int(sample_health["wifi_rssi"]) != 0:
                rssi_values.append(int(sample_health["wifi_rssi"]))
        except Exception:
            pass
        if sample + 1 < args.samples and args.interval:
            time.sleep(args.interval)
    loss_pct = 100.0 * (args.samples - successful) / args.samples
    max_latency = max(latencies, default=float("inf"))
    if successful == args.samples and max_latency <= 1000:
        net_status = "PASS"
    elif successful and loss_pct < 5.0 and max_latency <= 2000:
        net_status = "WARN"
    else:
        net_status = "FAIL"
    rssi_text = f", RSSI min/max {min(rssi_values)}/{max(rssi_values)} dBm" if rssi_values else ""
    report.add(net_status, f"Wi-Fi/API stability ({args.samples} samples)",
               f"loss={loss_pct:.1f}%, mean={sum(latencies)/len(latencies):.0f} ms, max={max_latency:.0f} ms{rssi_text}"
               if latencies else f"no successful samples; loss={loss_pct:.1f}%")

    report.add("MANUAL", "physical outputs",
               "not actuated by this script; follow docs/service/ON_DEVICE_ACCEPTANCE.md §6")
    report.add("MANUAL", "hardware E-STOP",
               "software flags cannot prove physical contactor isolation; qualified on-device test required")

    return report.finish()


if __name__ == "__main__":
    sys.exit(main())
