#!/bin/sh
set -eu

REPOSITORY_RAW_URL="${UNIFI_SENTINEL_RAW_URL:-https://raw.githubusercontent.com/BZPJoe/unifi-sentinel/main/tools/enhanced-udm}"
INSTALL_DIR="/data/sentinel-telemetry"
TOKEN_FILE="${INSTALL_DIR}/token"
BRIDGE_FILE="${INSTALL_DIR}/sentinel_bridge.py"
SERVICE_FILE="/etc/systemd/system/unifi-sentinel-telemetry.service"
NGINX_FILE="/data/unifi-core/config/http/site-sentinel-telemetry.conf"
PERSISTENT_NGINX_FILE="${INSTALL_DIR}/site-sentinel-telemetry.conf"
LISTENER_GUARD_FILE="${INSTALL_DIR}/ensure_listener.sh"
LISTENER_SERVICE_FILE="/etc/systemd/system/unifi-sentinel-listener.service"
LISTENER_TIMER_FILE="/etc/systemd/system/unifi-sentinel-listener.timer"
PRINT_TOKEN=1

if [ "${1:-}" = "--no-print-token" ]; then
  PRINT_TOKEN=0
elif [ "$#" -gt 0 ]; then
  echo "Usage: $0 [--no-print-token]" >&2
  exit 1
fi

if [ "$(id -u)" -ne 0 ]; then
  echo "Run this installer as root on the UniFi console." >&2
  exit 1
fi

for command_name in cmp curl grep install nginx python3 ss systemctl; do
  if ! command -v "${command_name}" >/dev/null 2>&1; then
    echo "Required command is missing: ${command_name}" >&2
    exit 1
  fi
done

if [ ! -x /usr/bin/ubios-udapi-client ]; then
  echo "This console does not provide /usr/bin/ubios-udapi-client." >&2
  echo "Enhanced telemetry is supported only on compatible UniFi OS consoles." >&2
  exit 1
fi

if [ ! -x /usr/bin/mongo ] || [ ! -S /data/unifi/run/mongodb-27117.sock ]; then
  echo "This console does not provide the local UniFi Network statistics database." >&2
  echo "Local ISP telemetry is supported only on compatible UniFi OS consoles." >&2
  exit 1
fi

if [ ! -f /data/unifi-core/config/http/local-certs.conf ]; then
  echo "The UniFi OS local certificate configuration was not found." >&2
  exit 1
fi

TEMP_DIR="$(mktemp -d /tmp/unifi-sentinel.XXXXXX)"
cleanup() {
  rm -rf "${TEMP_DIR}"
}
trap cleanup EXIT HUP INT TERM

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
stage_file() {
  file_name="$1"
  if [ -f "${SCRIPT_DIR}/${file_name}" ]; then
    cp "${SCRIPT_DIR}/${file_name}" "${TEMP_DIR}/${file_name}"
  else
    curl -fsSL --retry 3 \
      "${REPOSITORY_RAW_URL}/${file_name}" \
      -o "${TEMP_DIR}/${file_name}"
  fi
}

stage_file sentinel_bridge.py
stage_file unifi-sentinel-telemetry.service
stage_file site-sentinel-telemetry.conf
stage_file ensure_listener.sh
stage_file unifi-sentinel-listener.service
stage_file unifi-sentinel-listener.timer
python3 -m py_compile "${TEMP_DIR}/sentinel_bridge.py"
sh -n "${TEMP_DIR}/ensure_listener.sh"

mkdir -p "${INSTALL_DIR}"
chmod 700 "${INSTALL_DIR}"
install -m 0755 "${TEMP_DIR}/sentinel_bridge.py" "${BRIDGE_FILE}"
install -m 0755 "${TEMP_DIR}/ensure_listener.sh" "${LISTENER_GUARD_FILE}"
install -m 0644 "${TEMP_DIR}/site-sentinel-telemetry.conf" \
  "${PERSISTENT_NGINX_FILE}"

if [ ! -s "${TOKEN_FILE}" ]; then
  umask 077
  if command -v openssl >/dev/null 2>&1; then
    openssl rand -hex 32 >"${TOKEN_FILE}"
  else
    dd if=/dev/urandom bs=32 count=1 2>/dev/null \
      | od -An -tx1 \
      | tr -d ' \n' >"${TOKEN_FILE}"
    printf '\n' >>"${TOKEN_FILE}"
  fi
fi
chmod 600 "${TOKEN_FILE}"

install -m 0644 "${TEMP_DIR}/unifi-sentinel-telemetry.service" \
  "${SERVICE_FILE}"
install -m 0644 "${TEMP_DIR}/unifi-sentinel-listener.service" \
  "${LISTENER_SERVICE_FILE}"
install -m 0644 "${TEMP_DIR}/unifi-sentinel-listener.timer" \
  "${LISTENER_TIMER_FILE}"

HAD_NGINX_FILE=0
if [ -f "${NGINX_FILE}" ]; then
  HAD_NGINX_FILE=1
  cp "${NGINX_FILE}" "${TEMP_DIR}/nginx.previous"
fi
install -m 0644 "${TEMP_DIR}/site-sentinel-telemetry.conf" "${NGINX_FILE}"

if ! nginx -t; then
  if [ "${HAD_NGINX_FILE}" -eq 1 ]; then
    cp "${TEMP_DIR}/nginx.previous" "${NGINX_FILE}"
  else
    rm -f "${NGINX_FILE}"
  fi
  echo "The UniFi nginx configuration test failed; the previous configuration was restored." >&2
  exit 1
fi

systemctl daemon-reload
systemctl enable unifi-sentinel-telemetry.service
systemctl restart unifi-sentinel-telemetry.service
systemctl reload nginx
systemctl enable --now unifi-sentinel-listener.timer
systemctl start unifi-sentinel-listener.service

TOKEN="$(cat "${TOKEN_FILE}")"
ATTEMPT=0
READY=0
while [ "${ATTEMPT}" -lt 10 ]; do
  if curl -kfsS --max-time 8 \
    -H "X-Sentinel-Token: ${TOKEN}" \
    https://127.0.0.1:9445/v1/health >/dev/null 2>&1; then
    READY=1
    break
  fi
  ATTEMPT=$((ATTEMPT + 1))
  sleep 1
done
if [ "${READY}" -ne 1 ]; then
  echo "The bridge service did not become ready within 10 seconds." >&2
  exit 1
fi

echo
echo "UniFi Sentinel enhanced telemetry is installed and responding."
echo "The token is stored root-only at ${TOKEN_FILE}."
echo "Rerunning this installer preserves the existing token."
if [ "${PRINT_TOKEN}" -eq 1 ]; then
  echo
  echo "Enhanced UDM token (copy this into the Sentinel settings page):"
  echo "${TOKEN}"
fi
