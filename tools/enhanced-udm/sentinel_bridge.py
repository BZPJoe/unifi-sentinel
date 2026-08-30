#!/usr/bin/env python3
"""Minimal authenticated bridge for read-only UniFi OS device telemetry."""

from __future__ import annotations

import hmac
import json
import subprocess
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path


LISTEN_ADDRESS = "127.0.0.1"
LISTEN_PORT = 9137
TOKEN_PATH = Path("/data/sentinel-telemetry/token")
UDAPI_COMMAND = ["/usr/bin/ubios-udapi-client", "GET", "-r", "/statistics"]


def _device_statistics() -> dict[str, object]:
    completed = subprocess.run(
        UDAPI_COMMAND,
        check=True,
        capture_output=True,
        text=True,
        timeout=4,
    )
    document = json.loads(completed.stdout)
    device = document[0]["device"]

    storage_items = device.get("storage") or []
    storage = next(
        (item for item in storage_items if item.get("name") == "Backup"),
        storage_items[0] if storage_items else {},
    )
    storage_size = float(storage.get("size") or 0)
    storage_used = float(storage.get("used") or 0)
    storage_pct = (storage_used * 100.0 / storage_size) if storage_size else -1.0

    temperatures = device.get("temperatures") or []
    cpu_temperature = next(
        (
            item.get("value")
            for item in temperatures
            if item.get("type") == "cpu" or item.get("name") == "CPU"
        ),
        None,
    )

    return {
        "storagePct": round(storage_pct, 1) if storage_pct >= 0 else -1,
        "temperatureC": float(cpu_temperature) if cpu_temperature is not None else -1,
        "uptimeSec": int(device.get("uptime") or 0),
    }


class Handler(BaseHTTPRequestHandler):
    server_version = "UniFiSentinelTelemetry/1"

    def log_message(self, _format: str, *_args: object) -> None:
        return

    def _send_json(self, status: int, payload: dict[str, object]) -> None:
        body = json.dumps(payload, separators=(",", ":")).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self) -> None:
        if self.path != "/v1/health":
            self._send_json(404, {"error": "not found"})
            return

        expected = TOKEN_PATH.read_text(encoding="utf-8").strip()
        supplied = self.headers.get("X-Sentinel-Token", "")
        if not supplied or not hmac.compare_digest(supplied, expected):
            self._send_json(401, {"error": "unauthorized"})
            return

        try:
            self._send_json(200, _device_statistics())
        except (KeyError, ValueError, json.JSONDecodeError, subprocess.SubprocessError):
            self._send_json(503, {"error": "telemetry unavailable"})


if __name__ == "__main__":
    ThreadingHTTPServer((LISTEN_ADDRESS, LISTEN_PORT), Handler).serve_forever()
