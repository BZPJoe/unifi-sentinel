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
CORE_CENTER = (120, 124)
CORE_RADIUS = 47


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


FONT_STATUS = font(13)
FONT_METRIC = font(11)
FONT_CLIENTS = font(9)
FONT_COUNT = font(16)
FONT_SIDE_LABEL = font(8)
FONT_SIDE_VALUE = font(12)
FONT_ARC = font(12)


def centered(draw: ImageDraw.ImageDraw, xy: tuple[int, int], text: str,
             face: ImageFont.ImageFont, fill: tuple[int, int, int]) -> None:
    draw.text(xy, text, font=face, fill=fill, anchor="mm")


def clear_core_field(draw: ImageDraw.ImageDraw,
                     box: tuple[int, int, int, int]) -> None:
    """Clear a live field without painting over the circular HUD rings."""
    left, top, right, bottom = box
    center_x, center_y = CORE_CENTER
    radius_squared = CORE_RADIUS * CORE_RADIUS
    for y in range(top, bottom + 1):
        delta_y = y - center_y
        remaining = radius_squared - delta_y * delta_y
        if remaining <= 0:
            continue
        half_width = int(math.sqrt(remaining))
        row_left = max(left, center_x - half_width)
        row_right = min(right, center_x + half_width)
        if row_left <= row_right:
            draw.line((row_left, y, row_right, y), fill=CORE)


def heartbeat(draw: ImageDraw.ImageDraw, elapsed: float) -> None:
    points: list[tuple[int, int]] = []
    for x in range(80, 161, 2):
        phase = (x - 80) * 0.57 + elapsed * 4.0
        distance = abs(x - 120) / 46.4
        envelope = max(0.18, 1.0 - distance)
        y = 115 + int(math.sin(phase) * 3.3 * envelope +
                      math.sin(phase * 2.47) * 1.12)
        points.append((x, y))
    draw.line(points, fill=GREEN, width=1)


def packet_rail(draw: ImageDraw.ImageDraw, frame: int) -> None:
    head = frame % 10
    for segment in range(10):
        trail = (head - segment) % 10
        color = GREEN if trail == 0 else CYAN_SOFT if trail in (1, 2) else CYAN_DIM
        x = 98 + segment * 4
        draw.rectangle((x, 47, x + 2, 52), fill=color)


def side_trace(draw: ImageDraw.ImageDraw, elapsed: float, left: bool) -> None:
    start = 1 if left else 210
    direction = 1.0 if left else -1.0
    points: list[tuple[int, int]] = []
    for offset in range(0, 29, 2):
        phase = offset * 0.72 + direction * elapsed * 6.0
        y = 129 + int(math.sin(phase) * 2.1 + math.sin(phase * 2.3) * 0.8)
        points.append((start + offset, y))
    draw.line(points, fill=GREEN, width=1)


def beacons(draw: ImageDraw.ImageDraw, frame: int) -> None:
    locations = ((9, 83, 0), (217, 83, 5), (113, 186, 10))
    for x, y, offset in locations:
        phase = (frame + offset) % 16
        color = GREEN if phase <= 3 or phase >= 13 else GREEN_DIM
        draw.rounded_rectangle((x, y, x + 13, y + 2), radius=1, fill=color)


def data_nodes(draw: ImageDraw.ImageDraw, elapsed: float) -> None:
    travel = math.sin(elapsed * 1.5)
    top_angle = -1.57 + travel * 0.68
    bottom_angle = 1.57 - travel * 0.68
    for angle, color in ((top_angle, CYAN_SOFT), (bottom_angle, GREEN)):
        x = 120 + int(math.cos(angle) * 50)
        y = 124 + int(math.sin(angle) * 50)
        draw.ellipse((x - 2, y - 2, x + 2, y + 2), fill=color)


def arc_text(image: Image.Image, text: str, cpu: bool,
             color: tuple[int, int, int]) -> None:
    for index, character in enumerate(text):
        angle = (149.0 if cpu else 67.6) - index * 6.1
        radians = math.radians(angle)
        x = 120 + math.cos(radians) * 104
        y = 126 + math.sin(radians) * 104

        glyph = Image.new("RGBA", (22, 26), (0, 0, 0, 0))
        glyph_draw = ImageDraw.Draw(glyph)
        glyph_draw.text((11, 13), character, font=FONT_ARC,
                        fill=(*color, 255), anchor="mm")
        rotated = glyph.rotate(-(angle - 90.0),
                               resample=Image.Resampling.BICUBIC,
                               expand=True)
        image.alpha_composite(rotated,
                              (round(x - rotated.width / 2),
                               round(y - rotated.height / 2)))


def make_frame(base: Image.Image, frame: int, fps: int) -> Image.Image:
    image = base.copy().convert("RGBA")
    draw = ImageDraw.Draw(image)
    elapsed = frame / fps
    clients = 218 if frame < fps * 2 else 219
    detail_frame = (frame // max(1, round(fps * 1.34))) % 3
    download_cycle = ("5.2M", "8.7M", "3.9M", "12M")
    upload_cycle = ("457K", "612K", "384K", "1.1M")
    rate_index = (frame // max(1, fps // 2)) % len(download_cycle)

    clear_core_field(draw, (66, 93, 174, 108))
    centered(draw, (120, 101), "NOMINAL", FONT_STATUS, GREEN)
    clear_core_field(draw, (74, 109, 166, 121))
    heartbeat(draw, elapsed)
    clear_core_field(draw, (66, 122, 174, 144))
    centered(draw, (120, 127), "COX", FONT_METRIC, CYAN_SOFT)
    centered(draw, (120, 138), "COMMUNICATIONS", FONT_METRIC, CYAN_SOFT)
    clear_core_field(draw, (66, 145, 174, 157))
    detail = (
        f"{clients} CLIENTS",
        "DSK 13% TMP 59C",
        "LAT 7ms UP 100",
    )[detail_frame]
    centered(draw, (120, 151), detail, FONT_CLIENTS, CYAN_SOFT)

    draw.rectangle((0, 90, 43, 127), fill=CORE)
    centered(draw, (22, 99), "DL", FONT_SIDE_LABEL, CYAN_SOFT)
    centered(draw, (22, 117), download_cycle[rate_index], FONT_SIDE_VALUE,
             CYAN_SOFT)
    draw.rectangle((196, 90, 239, 127), fill=CORE)
    centered(draw, (218, 99), "UL", FONT_SIDE_LABEL, GREEN)
    centered(draw, (218, 117), upload_cycle[rate_index], FONT_SIDE_VALUE,
             GREEN)
    draw.rectangle((98, 203, 141, 226), fill=CORE)
    centered(draw, (120, 215), "01", FONT_COUNT, CYAN_SOFT)

    draw.rectangle((98, 45, 141, 55), fill=CORE)
    packet_rail(draw, frame)
    draw.rectangle((0, 124, 30, 134), fill=CORE)
    draw.rectangle((209, 124, 239, 134), fill=CORE)
    side_trace(draw, elapsed, True)
    side_trace(draw, elapsed, False)
    beacons(draw, frame)
    data_nodes(draw, elapsed)
    arc_text(image, "CPU 56%", True, CYAN_SOFT)
    arc_text(image, "RAM 58%", False, GREEN)
    return image.convert("RGB")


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
