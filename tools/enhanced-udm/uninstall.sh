#!/bin/sh
set -eu

INSTALL_DIR="/data/sentinel-telemetry"
SERVICE_FILE="/etc/systemd/system/unifi-sentinel-telemetry.service"
NGINX_FILE="/data/unifi-core/config/http/site-sentinel-telemetry.conf"
LISTENER_SERVICE_FILE="/etc/systemd/system/unifi-sentinel-listener.service"
LISTENER_TIMER_FILE="/etc/systemd/system/unifi-sentinel-listener.timer"
PURGE=0

if [ "${1:-}" = "--purge" ]; then
  PURGE=1
elif [ "$#" -gt 0 ]; then
  echo "Usage: $0 [--purge]" >&2
  exit 1
fi

if [ "$(id -u)" -ne 0 ]; then
  echo "Run this uninstaller as root on the UniFi console." >&2
  exit 1
fi

systemctl disable --now unifi-sentinel-listener.timer 2>/dev/null || true
systemctl stop unifi-sentinel-listener.service 2>/dev/null || true
systemctl disable --now unifi-sentinel-telemetry.service 2>/dev/null || true
rm -f "${SERVICE_FILE}"
rm -f "${LISTENER_SERVICE_FILE}"
rm -f "${LISTENER_TIMER_FILE}"
rm -f "${NGINX_FILE}"
systemctl daemon-reload

if nginx -t; then
  systemctl reload nginx
else
  echo "Warning: nginx configuration test failed after removal; nginx was not reloaded." >&2
fi

if [ "${PURGE}" -eq 1 ]; then
  rm -rf "${INSTALL_DIR}"
  echo "Enhanced telemetry and its saved token were removed."
else
  echo "Enhanced telemetry was disabled. ${INSTALL_DIR} was preserved."
  echo "Run $0 --purge to remove the bridge files and token as well."
fi
