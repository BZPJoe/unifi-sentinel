# Security policy

## Supported version

Security fixes are made against the latest published release.

## Reporting a vulnerability

Please do not open a public issue containing credentials, private network
details, or an exploitable vulnerability. Use GitHub's **Report a
vulnerability** option on the repository Security page to submit a private
security advisory.

Include the firmware version, hardware revision, reproduction steps, and the
security impact. Remove Wi-Fi passwords, API keys, public IP addresses, and
other personal information from logs and screenshots.

## Credential model

UniFi Sentinel ships without credentials. During setup, Wi-Fi credentials and
Sentinel settings are stored in the ESP32's nonvolatile storage. This firmware
does not enable flash encryption, so physical access to the device should be
treated as access to its saved configuration.

Saved local Network keys and Enhanced UDM tokens are never populated into the
control-panel HTML. A replacement value can be entered, and factory reset
erases the Wi-Fi and Sentinel namespaces. Firmware migration also removes the
retired Site Manager credential from older installations. Use dedicated keys
with the minimum permissions needed and rotate them if a device is lost or
transferred.

## Network model

- The setup and control pages use HTTP on the local network.
- Configure the device only from a trusted LAN or isolated management VLAN.
- Do not expose the device web server directly to the internet.
- UniFi API traffic is encrypted with HTTPS, but local UniFi certificates are
  not authenticated by this firmware. Keep that traffic on a trusted LAN.
- Monitoring is LAN-only; the firmware does not send telemetry to UniFi Site
  Manager or another cloud monitoring service.
- The optional Enhanced UDM bridge binds its backend to loopback and exposes
  only an authenticated HTTPS health endpoint on TCP port `9445`. Its random
  token is stored root-only under `/data/sentinel-telemetry` on the console.
- Enhanced UDM telemetry uses an internal, unsupported UniFi OS resource. Review
  installer changes before rerunning it after an OS upgrade.
- GitHub update traffic uses a bundled trusted root certificate, an allowlisted
  Releases URL, byte-count validation, and SHA-256 verification.

Repository control remains part of the update trust boundary. Protect
maintainer accounts with strong multi-factor authentication and review Release
workflow changes carefully.
