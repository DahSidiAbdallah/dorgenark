"""Draws the logo: the programs' icon, desert-claw.ico, docs/logo.png, and src/logo_data.h
(the launcher's, a PNG as bytes).

A desert under its moon in a brass rim, torn open by a claw: three cuts with the
galaxy's light behind them. Drawn from nothing (no game art), at 1024 pixels and
scaled down to each size Windows asks for; at 32 and below a plainer one, its cuts
wider and its rim thinner. Needs Pillow:

    python src/launcher/make_icon.py
"""

import io
import math
import random
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter

SIZE = 1024
C = SIZE / 2
HERE = Path(__file__).resolve()
ICON = HERE.with_name("desert-claw.ico")
HEADER = HERE.parents[1] / "logo_data.h"
LOGO = HERE.parents[2] / "docs" / "logo.png"


def mix(a, b, t):
    return tuple(round(x + (y - x) * t) for x, y in zip(a, b))


def gradient(stops) -> Image.Image:
    """Down the picture, `stops` as (where from 0 to 1, colour)."""
    column = Image.new("RGB", (1, SIZE))
    for y in range(SIZE):
        t = y / (SIZE - 1)
        for (a, low), (b, high) in zip(stops, stops[1:]):
            if a <= t <= b:
                column.putpixel((0, y), mix(low, high, (t - a) / (b - a)))
    return column.resize((SIZE, SIZE)).convert("RGBA")


def disc(radius, centre=(C, C)) -> Image.Image:
    mask = Image.new("L", (SIZE, SIZE), 0)
    x, y = centre
    ImageDraw.Draw(mask).ellipse((x - radius, y - radius, x + radius, y + radius), fill=255)
    return mask


def dune(height, waves) -> Image.Image:
    mask = Image.new("L", (SIZE, SIZE), 0)
    edge = [(x, height + sum(a * math.sin(x / w + p) for a, w, p in waves)) for x in range(0, SIZE + 1, 4)]
    ImageDraw.Draw(mask).polygon(edge + [(SIZE, SIZE), (0, SIZE)], fill=255)
    return mask


def claws(width) -> Image.Image:
    """Three curved cuts from the upper right to the lower left, sharp at both ends."""
    mask = Image.new("L", (SIZE, SIZE), 0)
    draw = ImageDraw.Draw(mask)
    for across, length, wide in ((-205, 0.84, 0.88), (0, 1.0, 1.0), (205, 0.84, 0.88)):
        left, right = [], []
        for step in range(61):
            t = step / 60 * 2 - 1  # along the cut
            along = t * 395 * length
            bend = 62 * (1 - t * t)
            half = width * wide * max(0.0, 1 - abs(t) ** 2.2) * (1 - 0.18 * t)
            # The cut's own axes, turned by 58 degrees.
            angle = math.radians(122)
            ax, ay = math.cos(angle), math.sin(angle)
            bx, by = -ay, ax
            x, y = C + ax * along + bx * (across + bend - 40), C + ay * along + by * (across + bend - 40)
            left.append((x + bx * half, y + by * half))
            right.append((x - bx * half, y - by * half))
        draw.polygon(left + right[::-1], fill=255)
    return mask.filter(ImageFilter.GaussianBlur(1.5))


def badge(small: bool) -> Image.Image:
    rim, inner = (470, 412) if small else (470, 392)
    picture = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
    # The rim: a dark line, brass, wood, and brass again, as the game's round frames.
    picture.paste((20, 14, 12, 255), mask=disc(500))
    picture.paste(gradient(((0, (250, 226, 168)), (0.5, (206, 166, 104)), (1, (126, 86, 46)))), mask=disc(488))
    if not small:
        picture.paste(gradient(((0, (128, 58, 28)), (1, (74, 30, 14)))), mask=disc(456))
        picture.paste(gradient(((0, (150, 106, 60)), (1, (246, 218, 160)))), mask=disc(410))
    else:
        inner = 430
    # Dusk, the moon, and the dunes.
    scene = gradient(((0, (22, 22, 62)), (0.35, (62, 44, 104)), (0.62, (214, 106, 76)), (1, (250, 176, 92))))
    random.seed(7)
    draw = ImageDraw.Draw(scene)
    for _ in range(0 if small else 90):
        x, y, r = random.uniform(100, 924), random.uniform(90, 470), random.uniform(1.2, 3.6)
        draw.ellipse((x - r, y - r, x + r, y + r), fill=(236, 232, 255, 255))
    moon = disc(96, (322, 330))
    scene.paste((255, 226, 170, 255), mask=moon)
    far = dune(690, ((34, 150, 0.4), (14, 61, 1.0)))
    scene.paste(gradient(((0, (206, 120, 70)), (0.62, (206, 120, 70)), (1, (120, 54, 40)))), mask=far)
    near = dune(800, ((46, 190, 2.4), (10, 70, 0.0)))
    scene.paste(gradient(((0, (134, 62, 44)), (0.74, (134, 62, 44)), (1, (52, 22, 34)))), mask=near)
    shade = Image.new("L", (SIZE, SIZE), 0)
    ImageDraw.Draw(shade).ellipse((C - inner, C - inner, C + inner, C + inner), outline=150, width=40)
    scene.paste((10, 8, 24, 255), mask=shade.filter(ImageFilter.GaussianBlur(26)))
    picture.paste(scene, mask=disc(inner))
    # The cuts: dark torn edges, then the light behind.
    cut = claws(62 if small else 46)
    edge = claws(86 if small else 66)
    picture.paste((14, 10, 30, 255), mask=edge)
    glow = cut.filter(ImageFilter.GaussianBlur(20)).point(lambda v: int(v * 0.65))
    light = gradient(((0.0, (236, 252, 255)), (0.45, (120, 226, 255)), (1.0, (36, 120, 232))))
    inside = ImageChops.multiply(glow, disc(500))
    picture.paste(light, mask=inside)
    picture.paste(light, mask=cut)
    return picture


def main() -> None:
    big, small = badge(False), badge(True)
    sizes = (256, 128, 64, 48, 32, 24, 16)
    frames = [(small if size <= 32 else big).resize((size, size), Image.LANCZOS) for size in sizes]
    frames[0].save(ICON, sizes=[(size, size) for size in sizes], append_images=frames[1:])
    big.resize((512, 512), Image.LANCZOS).save(LOGO)
    png = io.BytesIO()
    big.resize((192, 192), Image.LANCZOS).save(png, "PNG", optimize=True)
    data = png.getvalue()
    rows = ["    " + ",".join(str(b) for b in data[at : at + 32]) + "," for at in range(0, len(data), 32)]
    HEADER.write_text(
        "#pragma once\n\n// The logo as a PNG: written by src/launcher/make_icon.py.\nnamespace rg\n{\n"
        "inline constexpr unsigned char kLogoPng[] = {\n" + "\n".join(rows) + "\n};\n} // namespace rg\n",
        encoding="ascii", newline="\n")
    print(f"wrote {ICON} and {LOGO}")


if __name__ == "__main__":
    main()
