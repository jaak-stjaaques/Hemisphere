#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Draw HEMISPHERE's boot logo and pack it into a small RGB565 run-length bitmap: assets/hemisphere-boot.png
(240 x 240), assets/logo.png (480 x 480) and firmware/gen/hemisphere_boot_logo.h (what the firmware draws).

The logo: a dome, half a sphere, standing on its horizon. Its left half is drawn as a grid (meridians and latitudes,
straight and counted: the left brain, cyan), its right half as folds (soft curves: the right brain, rose). Down its
middle the corpus callosum, gold, its fibres crossing. Below the horizon the other half, as a reflection."""

import math
from itertools import groupby
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFont

root = Path(__file__).resolve().parent.parent
S = 4                                   # drawn 4x larger, then shrunk: smooth edges
BG = (10, 12, 24)                       # the firmware's C_BG
LEFT = (92, 200, 244)                   # C_LEFT: logic
RIGHT = (244, 122, 178)                 # C_RIGHT: dream
GOLD = (240, 196, 104)                  # C_GOLD: the bridge
KEY = (236, 234, 228)


def mix(c, a, base=BG):
    return tuple(round(base[i] + (c[i] - base[i]) * a) for i in range(3))


img = Image.new("RGB", (240 * S, 240 * S), BG)
d = ImageDraw.Draw(img)
CX, CY, R = 120, 128, 72                # the dome's centre (on the horizon) and radius


def P(x, y):
    return x * S, y * S


# --- a glow behind it, gold in the middle
for rr, a in [(96, 0.04), (84, 0.06), (72, 0.08)]:
    d.ellipse([P(CX - rr, CY - rr), P(CX + rr, CY + rr)], fill=mix(GOLD, a))
d.rectangle([P(0, CY), P(240, 240)], fill=BG)

# --- the reflection, below the horizon: both halves, faint, squashed
for side, col in ((-1, LEFT), (1, RIGHT)):
    pts = [P(CX, CY)] + [P(CX + side * R * math.sin(t), CY + 0.32 * R * math.cos(t)) for t in
                         [i * math.pi / 2 / 40 for i in range(41)]]
    d.polygon(pts, fill=mix(col, 0.07))

# --- the dome: its two quarters filled, faintly
for side, col in ((-1, LEFT), (1, RIGHT)):
    pts = [P(CX, CY)] + [P(CX + side * R * math.sin(t), CY - R * math.cos(t)) for t in
                         [i * math.pi / 2 / 60 for i in range(61)]]
    d.polygon(pts, fill=mix(col, 0.13))

# --- the left: a grid. Latitudes (straight), meridians (ellipses seen from the front), and lit cells
for k in range(1, 6):                   # latitudes
    y = CY - R * k / 6
    half = math.sqrt(R * R - (CY - y) ** 2)
    d.line([P(CX - half, y), P(CX - 3, y)], fill=mix(LEFT, 0.55), width=S)
for k in range(1, 4):                   # meridians: x = CX - R sin(phi) cos(t)
    phi = k * math.pi / 8
    pts = [P(CX - R * math.sin(phi) * math.cos(t), CY - R * math.sin(t)) for t in [i * math.pi / 2 / 40 for i in range(41)]]
    d.line(pts, fill=mix(LEFT, 0.55), width=S, joint="curve")
lit = [(1, 2), (2, 1), (2, 3), (3, 2), (4, 1), (1, 4)]   # (meridian band, latitude band): a few counted cells lit
for mb, lb in lit:
    y0, y1 = CY - R * (lb + 1) / 6, CY - R * lb / 6
    ym = (y0 + y1) / 2
    w = math.sqrt(max(0, R * R - (CY - ym) ** 2))
    x1 = CX - 3 - w * (mb - 1) / 4.6
    x0 = CX - 3 - w * mb / 4.6
    d.rectangle([P(x0 + 2, y0 + 2), P(x1 - 2, y1 - 2)], fill=mix(LEFT, 0.85 if (mb + lb) % 2 else 0.5))

# --- the right: folds (gyri), soft waves clipped to the quarter
mask = Image.new("L", img.size, 0)
md = ImageDraw.Draw(mask)
md.polygon([P(CX + 3, CY)] + [P(CX + R * math.sin(t), CY - R * math.cos(t)) for t in [i * math.pi / 2 / 60 for i in range(61)]], fill=255)
folds = img.copy()
fd = ImageDraw.Draw(folds)
for k in range(9):
    base = CY - 6 - k * 8
    pts = [P(CX + x, base + 3.2 * math.sin(x / 6.5 + k * 1.7) + 2.0 * math.sin(x / 2.9 + k)) for x in range(0, R + 2)]
    fd.line(pts, fill=mix(RIGHT, 0.75 - 0.03 * k), width=round(1.3 * S), joint="curve")
for (fx, fy, fr) in [(30, -40, 3.2), (48, -22, 2.4), (18, -58, 2.0), (56, -44, 1.6)]:   # the dream's sparks
    fd.ellipse([P(CX + fx - fr - 1.5, CY + fy - fr - 1.5), P(CX + fx + fr + 1.5, CY + fy + fr + 1.5)], fill=mix(RIGHT, 0.45))
    fd.ellipse([P(CX + fx - fr, CY + fy - fr), P(CX + fx + fr, CY + fy + fr)], fill=mix(KEY, 0.9))
img.paste(folds, (0, 0), mask)

# --- the outline of the dome, half cyan half rose; the horizon
left_arc = [P(CX - R * math.sin(t), CY - R * math.cos(t)) for t in [i * math.pi / 2 / 80 for i in range(81)]]
right_arc = [P(CX + R * math.sin(t), CY - R * math.cos(t)) for t in [i * math.pi / 2 / 80 for i in range(81)]]
d.line(left_arc, fill=LEFT, width=round(2.2 * S), joint="curve")
d.line(right_arc, fill=RIGHT, width=round(2.2 * S), joint="curve")
d.line([P(CX - R - 14, CY), P(CX - 2, CY)], fill=mix(LEFT, 0.7), width=round(1.4 * S))
d.line([P(CX + 2, CY), P(CX + R + 14, CY)], fill=mix(RIGHT, 0.7), width=round(1.4 * S))

# --- the corpus callosum: a gold seam, fibres crossing it
d.line([P(CX, CY - R + 1), P(CX, CY)], fill=GOLD, width=round(1.6 * S))
for k in range(4):
    y = CY - 16 - k * 9
    d.line([P(CX - 7, y + 2), P(CX + 7, y - 2)], fill=mix(GOLD, 0.8), width=round(1.1 * S))
d.ellipse([P(CX - 3.2, CY - R - 3.2), P(CX + 3.2, CY - R + 3.2)], fill=GOLD)

# --- the name, spaced; the two minds under it
font = ImageFont.truetype(str(root / "assets/fonts/IBMPlexMono-Medium.ttf"), 21 * S)
text = "HEMISPHERE"
gap = 3 * S
widths = [d.textlength(ch, font=font) for ch in text]
total = sum(widths) + gap * (len(text) - 1)
x = (240 * S - total) / 2
for ch, w in zip(text, widths):
    d.text((x, 164 * S), ch, font=font, fill=KEY)
    x += w + gap
small = ImageFont.truetype(str(root / "assets/fonts/IBMPlexMono-Medium.ttf"), 9 * S)
a, dot, b = "LEFT COUNTS", " \u00b7 ", "RIGHT DREAMS"
wa, wd, wb = (d.textlength(t, font=small) for t in (a, dot, b))
x = (240 * S - (wa + wd + wb)) / 2
d.text((x, 194 * S), a, font=small, fill=mix(LEFT, 0.95))
d.text((x + wa, 194 * S), dot, font=small, fill=GOLD)
d.text((x + wa + wd, 194 * S), b, font=small, fill=mix(RIGHT, 0.95))

image = img.resize((240, 240), Image.LANCZOS)
image = image.quantize(colors=64, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE).convert("RGB")
image.save(root / "assets/hemisphere-boot.png")
image.resize((480, 480), Image.NEAREST).save(root / "assets/logo.png")

background = Image.new("RGB", image.size, image.getpixel((0, 0)))
left, top_, right, bottom = ImageChops.difference(image, background).getbbox()


def rgb565(pixel):
    red, green, blue = pixel
    return ((red >> 3) << 11) | ((green >> 2) << 5) | (blue >> 3)


pixels = map(rgb565, image.crop((left, top_, right, bottom)).get_flattened_data())
runs = []
for colour, group in groupby(pixels):
    n = sum(1 for _ in group)
    while n > 65535:
        runs.append((65535, colour))
        n -= 65535
    runs.append((n, colour))
lines = []
for start in range(0, len(runs), 6):
    lines.append("    " + ", ".join(f"{count}, 0x{colour:04x}" for count, colour in runs[start:start + 6]) + ",")
header = (
    "/* Generated by tools/gen_boot_logo.py (assets/hemisphere-boot.png). */\n"
    f"#define BOOT_LOGO_X {left}u\n"
    f"#define BOOT_LOGO_Y {top_}u\n"
    f"#define BOOT_LOGO_WIDTH {right - left}u\n"
    f"#define BOOT_LOGO_HEIGHT {bottom - top_}u\n"
    "static const uint16_t boot_logo_runs[] = {\n"
    + "\n".join(lines) + "\n};\n"
)
(root / "firmware/gen/hemisphere_boot_logo.h").write_text(header)
print(f"{len(runs)} runs, box {left},{top_} {right - left}x{bottom - top_}")
