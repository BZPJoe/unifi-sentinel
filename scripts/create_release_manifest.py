#!/usr/bin/env python3
"""Create the checksum-locked OTA manifest consumed by UniFi Sentinel."""

from __future__ import annotations

import argparse
import hashlib
import json
import re
from pathlib import Path


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", required=True, type=Path)
    parser.add_argument("--version", required=True)
    parser.add_argument("--repository", default="BZPJoe/unifi-sentinel")
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()

    version = args.version.removeprefix("v")
    if not re.fullmatch(r"\d+\.\d+\.\d+", version):
        raise SystemExit("version must use MAJOR.MINOR.PATCH")
    if not re.fullmatch(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", args.repository):
        raise SystemExit("repository must use OWNER/REPOSITORY")
    binary = args.binary.resolve()
    if not binary.is_file():
        raise SystemExit(f"firmware binary does not exist: {binary}")

    release_name = f"unifi-sentinel-v{version}-app.bin"
    digest_builder = hashlib.sha256()
    with binary.open("rb") as firmware:
        for block in iter(lambda: firmware.read(1024 * 1024), b""):
            digest_builder.update(block)
    digest = digest_builder.hexdigest()
    manifest = {
        "version": version,
        "url": (
            f"https://github.com/{args.repository}/releases/download/"
            f"v{version}/{release_name}"
        ),
        "sha256": digest,
        "size": binary.stat().st_size,
    }

    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
