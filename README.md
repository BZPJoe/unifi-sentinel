# UniFi Sentinel

<p align="center">
  <img src="docs/assets/unifi-sentinel-hero.png" alt="UniFi Sentinel running on an ESP32-C3 round display" width="100%">
</p>

<p align="center">
  A live, single-screen UniFi network operations display for the ESP32-C3 Super Mini and a 1.28-inch round GC9A01.
</p>

<p align="center">
  <a href="https://github.com/BZPJoe/unifi-sentinel/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/BZPJoe/unifi-sentinel?color=28cfff"></a>
  <a href="https://github.com/BZPJoe/unifi-sentinel/actions/workflows/build.yml"><img alt="Build status" src="https://github.com/BZPJoe/unifi-sentinel/actions/workflows/build.yml/badge.svg"></a>
  <a href="LICENSE"><img alt="MIT License" src="https://img.shields.io/badge/license-MIT-45ed72"></a>
</p>

<p align="center">
  <img src="docs/assets/unifi-sentinel-demo.gif" alt="Animated UniFi Sentinel display demo" width="480">
</p>

UniFi Sentinel turns a tiny round display into an always-on network instrument. It reads the official local UniFi Network API, then presents gateway, switch, access point, client, and WAN health in a cyan/green HUD inspired by high-end test equipment. The interface is intentionally one screen: no touchscreen, no page switching, and no radar sweep covering the data.

## What it shows

- Overall `NOMINAL`, `DEGRADED`, `API ERROR`, Wi-Fi, and setup states
- Online/total counts for gateways, switches, and access points
- Current connected-client count
- Live WAN reachability and latency
- Animated heartbeat, packet rail, side traces, health beacons, and data nodes
- Flicker-free partial redraws—only values and moving elements are updated
- A responsive local control panel for setup and tuning
- Automatic firmware updates from verified GitHub Releases

<p align="center">
  <img src="docs/assets/control-panel.jpg" alt="Sanitized UniFi Sentinel control panel preview" width="900">
</p>

The screenshot contains demonstration values only. Saved Wi-Fi credentials and the UniFi API key are never rendered back into the settings page.

## Hardware

- ESP32-C3 Super Mini with 4 MB flash
- 1.28-inch 240×240 GC9A01 SPI round display
- Seven jumper wires
- USB-C cable and a 3.3 V-compatible display module

> **Find the hardware:** Visit
> [Below Zero Productions — Gear We Use & Recommend](https://www.belowz.com/gear/)
> for the parts used in this build. The gear page may include affiliate links.

## 3D-printed enclosure

For the finished build, I 3D-printed a case from
[3DArtisan's Sleek, Screwless Enclosure for ESP32 and GCA01](https://makerworld.com/en/models/1997138-sleek-screwless-enclosure-for-esp32-and-gca01?from=search#profileId-2149912)
on MakerWorld. The snap-fit design needs no screws and provides aligned openings
for the round display and ESP32-C3 USB-C port.

## Wiring

<p align="center">
  <img src="docs/assets/wiring.svg" alt="UniFi Sentinel wiring diagram" width="100%">
</p>

| GC9A01 display | ESP32-C3 Super Mini |
|---|---|
| VCC | 3V3 |
| GND | GND |
| SCL / CLK | GPIO4 |
| SDA / DIN / MOSI | GPIO6 |
| DC | GPIO5 |
| CS | GPIO7 |
| RST / RES | GPIO1 |

This pin map is locked to the supplied firmware and matches the tested
**seven-pin** display. Power the display from **3.3 V**, not 5 V. Follow the
labels printed on the boards even if a clone arranges the header in a different
physical order.

## Install

### Build and upload with PlatformIO

Install [PlatformIO](https://platformio.org/), connect the ESP32-C3 by USB, and run:

```sh
git clone https://github.com/BZPJoe/unifi-sentinel.git
cd unifi-sentinel
pio run
pio run -t upload
```

The project uses the C3's built-in USB-JTAG uploader, which avoids the usual BOOT/RST button dance on the tested Super Mini.

To create a complete first-flash image containing the bootloader, partition table, and application:

```sh
pio run -t merge
```

The output is `.pio/build/supermini/firmware-merged.bin`. Prebuilt application and full-flash images are also attached to every [GitHub Release](https://github.com/BZPJoe/unifi-sentinel/releases).

### First setup

1. Power the flashed device.
2. Join the Wi-Fi network **UniFi-Sentinel-Setup**.
3. If the setup page does not open, visit `http://192.168.4.1`.
4. Select **Configure Wi-Fi**, choose your network, and enter the Sentinel settings.
5. Enter the local UniFi console address and a read-only Network API key. Leave Site ID blank for automatic discovery.
6. After connection, open `http://unifi-sentinel.local` or the DHCP address shown by your router.

Create and manage keys using Ubiquiti's [official local Network API documentation](https://developer.ui.com/network/v9.4.17). The firmware calls the local `/proxy/network/integration/v1` API with the `X-API-Key` header.

Tap **BOOT** to request an immediate telemetry refresh. Hold **BOOT** for three seconds to erase Wi-Fi and Sentinel settings and return to setup mode.

## Control panel

The built-in page provides:

- Live network totals and health
- UniFi console, site, and API-key configuration
- Refresh interval, brightness, and WAN warning threshold
- Manual telemetry refresh
- Manual GitHub update check
- Factory reset

All normal actions use the same chrome-style controls as the rest of the interface; factory reset remains visually distinct.

## Updates from GitHub

Starting with v0.2.0, Sentinel checks `release/manifest.json` about one minute after boot and every six hours afterward. **Check updates** in the control panel starts an immediate check.

An update is installed only when all of these checks pass:

1. The manifest is retrieved from this repository over certificate-verified TLS.
2. The version is newer than the running semantic version.
3. The firmware URL belongs to this repository's GitHub Releases path.
4. The downloaded byte count matches the manifest.
5. The firmware SHA-256 matches before the ESP32 activates it.

The updater installs only the application partition. It does not replace or upload the ESP32's saved Wi-Fi or API settings.

## Privacy and credentials

- No Wi-Fi name, Wi-Fi password, controller address, site ID, or API key is committed to this repository.
- Release binaries are built from source and do not contain a saved NVS partition.
- Wi-Fi credentials and Sentinel settings are entered after flashing and stored only in the ESP32's nonvolatile storage.
- The settings page never returns the saved API-key value to the browser.
- The device control panel uses local HTTP, so configure it only from a trusted LAN.
- Use a dedicated read-only UniFi API key and rotate it if the device is lost.

See [SECURITY.md](SECURITY.md) for the threat model and private reporting instructions.

## Telemetry behavior

- Polls up to 200 UniFi devices and the current client count every five seconds by default
- Automatically discovers the first site when Site ID is blank
- Measures WAN latency with a TCP handshake to Cloudflare `1.1.1.1:443`, because the local Network API does not expose WAN latency
- Performs API work in a permanent background task so HTTPS activity cannot freeze the display
- Preserves the last useful counts during a failed refresh and marks them degraded
- Animates the HUD independently between API refreshes

## Development

```sh
pio run
pio run -t merge
pio device monitor -b 115200
```

Regenerate the README display assets with:

```sh
python3 -m pip install -r requirements-docs.txt
python3 scripts/render_demo.py
```

Every push and pull request is compiled by GitHub Actions. Tags matching `v*` build a Release, attach application and full-flash binaries, publish checksums, and update the OTA manifest on `main`.

Contributions are welcome—see [CONTRIBUTING.md](CONTRIBUTING.md).

## License and trademark note

Code is available under the [MIT License](LICENSE). Product artwork and the Horton Systems wordmark remain the property of their respective owner.

UniFi Sentinel is an independent community project. It is not affiliated with, endorsed by, or supported by Ubiquiti Inc. UniFi is a trademark of Ubiquiti Inc.
