#!/bin/sh
set -eu

INSTALL_DIR="/data/sentinel-telemetry"
SOURCE_FILE="${INSTALL_DIR}/site-sentinel-telemetry.conf"
NGINX_DIR="/data/unifi-core/config/http"
TARGET_FILE="${NGINX_DIR}/site-sentinel-telemetry.conf"
CERT_FILE="${NGINX_DIR}/local-certs.conf"

if [ ! -s "${SOURCE_FILE}" ]; then
  echo "The persistent UniFi Sentinel nginx configuration is missing." >&2
  exit 1
fi

# UniFi OS recreates this directory during upgrades. The timer will retry once
# unifi-core has finished rebuilding its stock nginx configuration.
if [ ! -d "${NGINX_DIR}" ] || [ ! -f "${CERT_FILE}" ]; then
  exit 0
fi

CHANGED=0
BACKUP_FILE=""
if ! cmp -s "${SOURCE_FILE}" "${TARGET_FILE}"; then
  if [ -f "${TARGET_FILE}" ]; then
    BACKUP_FILE="$(mktemp /tmp/unifi-sentinel-nginx.XXXXXX)"
    cp "${TARGET_FILE}" "${BACKUP_FILE}"
  fi
  install -m 0644 "${SOURCE_FILE}" "${TARGET_FILE}"
  if ! nginx -t; then
    if [ -n "${BACKUP_FILE}" ]; then
      cp "${BACKUP_FILE}" "${TARGET_FILE}"
    else
      rm -f "${TARGET_FILE}"
    fi
    echo "The UniFi Sentinel listener failed nginx validation; the previous configuration was restored." >&2
    exit 1
  fi
  CHANGED=1
fi

listener_is_ready() {
  ss -lnt | grep -qE '(^|:)9445[[:space:]]'
}

if [ "${CHANGED}" -eq 1 ] || ! listener_is_ready; then
  systemctl reload nginx
fi

ATTEMPT=0
while [ "${ATTEMPT}" -lt 5 ]; do
  if listener_is_ready; then
    [ -z "${BACKUP_FILE}" ] || rm -f "${BACKUP_FILE}"
    exit 0
  fi
  ATTEMPT=$((ATTEMPT + 1))
  sleep 1
done

echo "The UniFi Sentinel HTTPS listener did not become ready on port 9445." >&2
exit 1
