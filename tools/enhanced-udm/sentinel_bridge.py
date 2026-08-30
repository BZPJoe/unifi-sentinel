#!/usr/bin/env python3
"""Minimal authenticated bridge for read-only UniFi OS device telemetry."""

from __future__ import annotations

import hmac
import json
import subprocess
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path


LISTEN_ADDRESS = "127.0.0.1"
LISTEN_PORT = 9137
TOKEN_PATH = Path("/data/sentinel-telemetry/token")
UDAPI_COMMAND = ["/usr/bin/ubios-udapi-client", "GET", "-r", "/statistics"]
MONGO_SCRIPT = r"""
var gateway = db.device.findOne({type:"udm"}) || {};
var geo = gateway.last_geo_info || {};
var interfaces = gateway.last_wan_interfaces || {};
var stats = db.getSiblingDB("ace_stat");
var samples = stats.stat_5minutes.find({latency_avg:{$exists:true}})
    .sort({time:-1}).limit(1).toArray();
var sample = samples.length ? samples[0] : {};
var since = Date.now() - 86400000;
var downtime = 0;
stats.downtime.find({timestamp:{$gte:since},wan_networkgroup:"WAN"})
    .forEach(function(item){downtime += Number(item.downtime || 0);});
var uptime = Math.max(0, 100 - (downtime * 100 / 86400));
print(JSON.stringify({
  ispName: ((geo.WAN || {}).isp_name || ""),
  secondaryIspName: ((geo.WAN2 || {}).isp_name || ""),
  wanAlive: Boolean((interfaces.WAN || {}).alive),
  secondaryWanAlive: Boolean((interfaces.WAN2 || {}).alive),
  secondaryWanPresent: Boolean(geo.WAN2 || interfaces.WAN2),
  latencyAvgMs: sample.latency_avg == null ? -1 : Number(sample.latency_avg),
  latencyMinMs: sample.latency_min == null ? -1 : Number(sample.latency_min),
  latencyMaxMs: sample.latency_max == null ? -1 : Number(sample.latency_max),
  wanUptime24hPct: uptime,
  metricTimeMs: sample.time == null ? 0 : Number(sample.time)
}));
"""
MONGO_COMMAND = [
    "/usr/bin/mongo",
    "--quiet",
    "--host",
    "127.0.0.1",
    "--port",
    "27117",
    "ace",
    "--eval",
    MONGO_SCRIPT,
]
WAN_CACHE_SECONDS = 60
_wan_cache: dict[str, object] = {}
_wan_cache_time = 0.0


def _wan_statistics() -> dict[str, object]:
    global _wan_cache, _wan_cache_time
    now = time.monotonic()
    if _wan_cache and now - _wan_cache_time < WAN_CACHE_SECONDS:
        return _wan_cache

    completed = subprocess.run(
        MONGO_COMMAND,
        check=True,
        capture_output=True,
        text=True,
        timeout=8,
    )
    lines = [line for line in completed.stdout.splitlines() if line.strip()]
    if not lines:
        raise ValueError("empty WAN telemetry response")
    _wan_cache = json.loads(lines[-1])
    _wan_cache_time = now
    return _wan_cache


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

    result: dict[str, object] = {
        "storagePct": round(storage_pct, 1) if storage_pct >= 0 else -1,
        "temperatureC": float(cpu_temperature) if cpu_temperature is not None else -1,
        "uptimeSec": int(device.get("uptime") or 0),
    }
    try:
        wan = _wan_statistics()
    except (ValueError, json.JSONDecodeError, subprocess.SubprocessError):
        wan = {
            "ispName": "",
            "secondaryIspName": "",
            "wanAlive": False,
            "secondaryWanAlive": False,
            "secondaryWanPresent": False,
            "latencyAvgMs": -1,
            "latencyMinMs": -1,
            "latencyMaxMs": -1,
            "wanUptime24hPct": -1,
            "metricTimeMs": 0,
        }
    result.update(wan)
    return result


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
