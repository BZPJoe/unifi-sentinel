#!/usr/bin/env python3
"""Render the README display still and animated demo from the real HUD asset."""

from __future__ import annotations

import math
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont


ROOT = Path(__file__).resolve().parents[1]
FACE = ROOT / "data" / "sentinel_face.png"
OUTPUT = ROOT / "docs" / "assets"

CYAN = (39, 205, 255)
CYAN_SOFT = (115, 231, 255)
CYAN_DIM = (7, 70, 92)
GREEN = (70, 238, 115)
GREEN_DIM = (16, 88, 42)
AMBER = (255, 190, 34)
CORE = (0, 0, 16)


def font(size: int) -> ImageFont.FreeTypeFont | ImageFont.ImageFont:
    candidates = (
        "/System/Library/Fonts/Menlo.ttc",
        "/Library/Fonts/Arial Unicode.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
    )
    for candidate in candidates:
        path = Path(candidate)
        if path.exists():
            return ImageFont.truetype(str(path), size=size)
    return ImageFont.load_default()


FONT_STATUS = font(17)
FONT_METRIC = font(11)
FONT_CLIENTS = font(9)
FONT_COUNT = font(16)


def centered(draw: ImageDraw.ImageDraw, xy: tuple[int, int], text: str,
             face: ImageFont.ImageFont, fill: tuple[int, int, int]) -> None:
    draw.text(xy, text, font=face, fill=fill, anchor="mm")


def heartbeat(draw: ImageDraw.ImageDraw, elapsed: float) -> None:
    points: list[tuple[int, int]] = []
    for x in range(80, 161, 2):
        phase = (x - 80) * 0.57 + elapsed * 4.0
        distance = abs(x - 120) / 46.4
        envelope = max(0.18, 1.0 - distance)
        y = 118 + int(math.sin(phase) * 3.3 * envelope +
                      math.sin(phase * 2.47) * 1.12)
        points.append((x, y))
    draw.line(points, fill=GREEN, width=1)


def packet_rail(draw: ImageDraw.ImageDraw, frame: int) -> None:
    head = frame % 10
    for segment in range(10):
        trail = (head - segment) % 10
        color = GREEN if trail == 0 else CYAN_SOFT if trail in (1, 2) else CYAN_DIM
        x = 100 + segment * 4
        draw.rectangle((x, 53, x + 2, 58), fill=color)


def side_trace(draw: ImageDraw.ImageDraw, elapsed: float, left: bool) -> None:
    start = 8 if left else 205
    direction = 1.0 if left else -1.0
    points: list[tuple[int, int]] = []
    for offset in range(0, 29, 2):
        phase = offset * 0.72 + direction * elapsed * 6.0
        y = 129 + int(math.sin(phase) * 2.1 + math.sin(phase * 2.3) * 0.8)
        points.append((start + offset, y))
    draw.line(points, fill=GREEN, width=1)


def beacons(draw: ImageDraw.ImageDraw, frame: int) -> None:
    locations = ((17, 83, 0), (208, 83, 5), (113, 181, 10))
    for x, y, offset in locations:
        phase = (frame + offset) % 16
        color = GREEN if phase <= 3 or phase >= 13 else GREEN_DIM
        draw.rounded_rectangle((x, y, x + 13, y + 2), radius=1, fill=color)


def data_nodes(draw: ImageDraw.ImageDraw, elapsed: float) -> None:
    travel = math.sin(elapsed * 1.5)
    top_angle = -1.57 + travel * 0.68
    bottom_angle = 1.57 - travel * 0.68
    for angle, color in ((top_angle, CYAN_SOFT), (bottom_angle, GREEN)):
        x = 120 + int(math.cos(angle) * 46)
        y = 124 + int(math.sin(angle) * 46)
        draw.ellipse((x - 2, y - 2, x + 2, y + 2), fill=color)


def make_frame(base: Image.Image, frame: int, fps: int) -> Image.Image:
    image = base.copy()
    draw = ImageDraw.Draw(image)
    elapsed = frame / fps
    clients = 68 if frame < fps * 2 else 69
    latency_cycle = (14, 15, 13, 12)
    latency = latency_cycle[(frame // max(1, fps // 2)) % len(latency_cycle)]

    draw.rectangle((70, 92, 169, 113), fill=CORE)
    centered(draw, (120, 103), "NOMINAL", FONT_STATUS, GREEN)
    draw.rectangle((78, 111, 161, 124), fill=CORE)
    heartbeat(draw, elapsed)
    draw.rectangle((70, 125, 169, 139), fill=CORE)
    centered(draw, (120, 132), f"WAN {latency} ms", FONT_METRIC, GREEN)
    draw.rectangle((70, 140, 169, 152), fill=CORE)
    centered(draw, (120, 146), f"{clients} CLIENTS", FONT_CLIENTS, CYAN_SOFT)

    draw.rectangle((2, 101, 41, 122), fill=CORE)
    centered(draw, (22, 112), "04", FONT_COUNT, CYAN_SOFT)
    draw.rectangle((198, 101, 237, 122), fill=CORE)
    centered(draw, (218, 112), "03", FONT_COUNT, CYAN_SOFT)
    draw.rectangle((100, 197, 139, 218), fill=CORE)
    centered(draw, (120, 208), "01", FONT_COUNT, CYAN_SOFT)

    draw.rectangle((100, 51, 139, 60), fill=CORE)
    packet_rail(draw, frame)
    draw.rectangle((6, 124, 36, 134), fill=CORE)
    draw.rectangle((203, 124, 233, 134), fill=CORE)
    side_trace(draw, elapsed, True)
    side_trace(draw, elapsed, False)
    beacons(draw, frame)
    data_nodes(draw, elapsed)
    return image


def main() -> None:
    OUTPUT.mkdir(parents=True, exist_ok=True)
    original = Image.open(FACE).convert("RGB")
    base = Image.new("RGB", (240, 240), CORE)
    base.paste(original, (0, 4))

    fps = 12
    frames = [make_frame(base, index, fps) for index in range(fps * 4)]
    preview = frames[0].resize((720, 720), Image.Resampling.NEAREST)
    preview.save(OUTPUT / "display-preview.png", optimize=True)

    gif_frames = [frame.resize((480, 480), Image.Resampling.NEAREST)
                  for frame in frames]
    gif_frames[0].save(
        OUTPUT / "unifi-sentinel-demo.gif",
        save_all=True,
        append_images=gif_frames[1:],
        duration=round(1000 / fps),
        loop=0,
        optimize=True,
        disposal=2,
    )


if __name__ == "__main__":
    main()
