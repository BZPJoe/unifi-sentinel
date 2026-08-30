# Optional Enhanced UDM telemetry

UniFi Sentinel's supported local Network API provides WAN throughput, CPU,
memory, device counts, and clients. It does not currently expose UDM storage or
temperature. This optional bridge adds only those missing device-health values.

The bridge runs locally on a compatible UniFi OS console. It reads the console's
internal `/statistics` resource, returns only storage percentage, CPU
temperature, and uptime, and protects its HTTPS endpoint with a unique random
token. It does not expose clients, configuration, addresses, or UniFi
credentials.

> This is an optional community integration, not an official Ubiquiti API.
> Internal UniFi OS resources can change without notice. It has been verified
> on a UDM Pro running UniFi OS 5.1.132.

## Install

SSH to the console as root, download the installer for review, and run it:

```sh
ssh root@YOUR_UDM_IP
curl -fsSLo /tmp/install-unifi-sentinel.sh \
  https://raw.githubusercontent.com/BZPJoe/unifi-sentinel/main/tools/enhanced-udm/install.sh
sed -n '1,260p' /tmp/install-unifi-sentinel.sh
sh /tmp/install-unifi-sentinel.sh
```

The installer:

1. Verifies the required UniFi OS components.
2. Downloads and validates the small bridge files.
3. Creates a 256-bit random token, or preserves the existing token on a rerun.
4. Installs a locked-down systemd service bound to `127.0.0.1:9137`.
5. Adds an authenticated HTTPS endpoint on port `9445` using the console's
   existing certificate.
6. Tests the nginx configuration and restores the previous file on failure.
7. Verifies the authenticated telemetry response.
8. Prints the token once so it can be pasted into **Enhanced UDM token** on the
   Sentinel settings page.

The token is stored at `/data/sentinel-telemetry/token` with root-only
permissions. Never commit, post, or reuse it.

## Verify or retrieve the token

```sh
systemctl status unifi-sentinel-telemetry.service
cat /data/sentinel-telemetry/token
```

The second command intentionally reveals the secret. Use it only in a private
SSH session, paste it into the local Sentinel page, and clear terminal scrollback
if appropriate.

## UniFi OS upgrades

Files under `/data` normally persist, including the token. A UniFi OS upgrade
may remove the systemd unit under `/etc`; rerun the installer after an upgrade
if storage or temperature stops updating. The same token is preserved.

## Uninstall

From a cloned repository or after downloading `uninstall.sh`, run:

```sh
sh uninstall.sh
```

This disables the service and listener but preserves `/data/sentinel-telemetry`
for recovery. Use `sh uninstall.sh --purge` only when you also want to delete
the saved token and bridge files.
