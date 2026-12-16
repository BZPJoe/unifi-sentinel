# Contributing

Thanks for helping improve UniFi Sentinel.

## Before opening a change

- Keep the fixed 240×240 single-screen layout and the documented pin map unless
  a change is explicitly for another supported hardware profile.
- Never commit Wi-Fi credentials, controller addresses, site identifiers, API
  keys, device backups, serial logs containing private data, or `.env` files.
- Preserve the cyan/blue/green palette and use amber only for small warnings or
  accents.
- Avoid full-screen redraws in the animation loop; update only the regions that
  changed.

## Local verification

```sh
pio run
bash tests/ota/run.sh
pio run -t merge
```

The host OTA tests use the ArduinoJson headers installed by `pio run`, a
C++17 compiler, and OpenSSL development files (`libssl-dev` on Ubuntu or
`brew install openssl@3` on macOS). They simulate HTTP, flash, and restart
operations without contacting a device.

If display artwork changed, regenerate and inspect the preview assets:

```sh
python3 -m pip install -r requirements-docs.txt
python3 scripts/render_demo.py
```

Open a pull request with a concise explanation, test results, and a photo or
short clip for visible display changes. Redact all network and credential data.
