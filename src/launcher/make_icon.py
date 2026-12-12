"""Draws the logo: the programs' icon, desert-seeker.ico, docs/logo.png, and src/logo_data.h
(the launcher's, a PNG as bytes).

A sword in black ink over a blue brushed swirl, on rough paper: brush strokes laid down
bristle by bristle, so the edges are dry and uneven as a hand's. Drawn from nothing (no game
art). Needs Pillow:

    python src/launcher/make_icon.py
"""

import io
import math
import random
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

SIZE = 1024
C = SIZE / 2
HERE = Path(__file__).resolve()
ICON = HERE.with_name("desert-seeker.ico")
HEADER = HERE.parents[1] / "logo_data.h"
LOGO = HERE.parents[2] / "docs" / "logo.png"
INK = (18, 16, 20)


def stroke(picture, path, width, colours, dry, seed):
    """A brush along `path` (t from 0 to 1 -> x, y), `width`(t) wide. Each bristle has its own
    colour, wobble and load of paint: past its load it skips, more so the higher `dry`."""
    rng = random.Random(seed)
    layer = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
    draw = ImageDraw.Draw(layer)
    steps = 220
    spine = []
    for i in range(steps + 1):
        t = i / steps
        x, y = path(t)
        x2, y2 = path(min(1.0, t + 0.004))
        x1, y1 = path(max(0.0, t - 0.004))
        length = math.hypot(x2 - x1, y2 - y1) or 1.0
        spine.append((t, x, y, -(y2 - y1) / length, (x2 - x1) / length))
    bristles = max(24, int(max(width(i / 20) for i in range(21)) / 2.2))
    order = list(range(bristles))
    rng.shuffle(order)
    for b in order:
        across = (b + 0.5) / bristles * 2 - 1 + rng.uniform(-0.03, 0.03)
        colour = rng.choice(colours)
        start = max(0.0, rng.gauss(0.0, 0.012)) + 0.02 * abs(across)
        load = 1.0 - dry * rng.random() * (0.35 + 0.65 * abs(across))
        phase, pace = rng.uniform(0, 6.3), rng.uniform(5, 12)
        thick = rng.uniform(3.5, 6.5)
        last = None
        skip = 0
        for t, x, y, nx, ny in spine:
            if t < start:
                continue
            if skip > 0:
                skip -= 1
                last = None
                continue
            if t > load and rng.random() < 0.10 + 0.5 * (t - load):
                skip = rng.randint(2, 14)
            reach = across * width(t) / 2 + math.sin(phase + t * pace) * 2.2
            point = (x + nx * reach, y + ny * reach)
            if last:
                draw.line((last, point), fill=colour + (255,), width=round(thick if width(t) > 14 else 3))
            last = point
    picture.alpha_composite(layer)


def blob(picture, points, colour, seed, rough=5):
    """A filled shape with a wavering edge."""
    rng = random.Random(seed)
    edge = []
    for (x1, y1), (x2, y2) in zip(points, points[1:] + points[:1]):
        count = max(2, int(math.hypot(x2 - x1, y2 - y1) / 14))
        for i in range(count):
            t = i / count
            edge.append((x1 + (x2 - x1) * t + rng.uniform(-rough, rough), y1 + (y2 - y1) * t + rng.uniform(-rough, rough)))
    ImageDraw.Draw(picture).polygon(edge, fill=colour + (255,))


def spatter(picture, spots, colour, seed):
    rng = random.Random(seed)
    draw = ImageDraw.Draw(picture)
    for x, y, spread, count, most in spots:
        for _ in range(count):
            px, py, r = rng.gauss(x, spread), rng.gauss(y, spread), most * rng.random() ** 2.5 + 1.5
            draw.ellipse((px - r, py - r * rng.uniform(0.7, 1), px + r, py + r), fill=colour + (255,))


def swirl(turn, begin, end, sweep, squash=0.74):
    """A spiral arm: from radius `begin` to `end` over `sweep` degrees, flattened and tilted."""
    def path(t):
        angle = math.radians(turn + sweep * t)
        radius = begin + (end - begin) * t
        x, y = math.cos(angle) * radius, math.sin(angle) * radius * squash
        tilt = math.radians(-24)
        return C + x * math.cos(tilt) - y * math.sin(tilt), C + x * math.sin(tilt) + y * math.cos(tilt)
    return path


def drawing(small: bool) -> Image.Image:
    picture = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
    # The paper: a torn round of it, so the ink reads on dark and light alike.
    ring = [(C + math.cos(a / 40 * math.tau) * 492, C + math.sin(a / 40 * math.tau) * 492) for a in range(40)]
    blob(picture, ring, (240, 233, 214), 3, 4)
    if not small:
        rng = random.Random(11)
        draw = ImageDraw.Draw(picture)
        for _ in range(420):
            a, r = rng.uniform(0, math.tau), 470 * math.sqrt(rng.random())
            x, y, l = C + math.cos(a) * r, C + math.sin(a) * r, rng.uniform(4, 22)
            draw.line((x, y, x + l, y + rng.uniform(-3, 3)), fill=(224, 214, 190, 255), width=2)
    deep, mid, light = [(18, 66, 150), (24, 84, 176)], [(28, 122, 206), (40, 146, 220)], [(86, 200, 236), (130, 220, 240)]
    def belly(most):
        return lambda t: most * (0.25 + 0.75 * math.sin(math.pi * min(1.0, t * 0.9 + 0.1)) ** 0.7)
    grow = 1.25 if small else 1.0
    stroke(picture, swirl(20, 400, 120, 330), belly(120 * grow), deep + mid, 0.75, 5)
    stroke(picture, swirl(200, 410, 130, 320), belly(112 * grow), mid + light, 0.85, 6)
    if not small:
        stroke(picture, swirl(110, 330, 190, 190), belly(46), light, 0.9, 8)
        spatter(picture, ((800, 250, 60, 26, 11), (220, 790, 60, 26, 11)), (28, 122, 206), 9)
    # The sword, from the lower left to the upper right: its own axes, `along` and `out`.
    angle = math.radians(-52)
    ax, ay = math.cos(angle), math.sin(angle)
    def at(along, out):
        return C + ax * along - ay * out, C + ay * along + ax * out
    w = 1.5 if small else 1.0
    # A pale edge round it first, left where the brush missed the paper.
    halo = [at(-205, -62 * w), at(300, -66 * w), at(475, 30), at(330, 72 * w), at(-205, 58 * w)]
    blob(picture, halo, (240, 233, 214), 21, 7)
    def blade(t):
        along = -190 + 640 * t
        return at(along, 10 * math.sin(t * 2.6) + 26 * t ** 3)
    stroke(picture, blade, lambda t: 92 * w * (0.86 + 0.3 * t) * (1 - max(0.0, (t - 0.72) / 0.28) ** 1.6) + 2, [INK, (34, 31, 38)],
           0.30 if small else 0.5, 13)
    if not small:
        # Where the light runs along the edge: bare paper.
        stroke(picture, lambda t: at(-150 + 470 * t, 24 + 14 * t), lambda t: 11 * math.sin(math.pi * t) + 2, [(240, 233, 214)], 0.7, 14)
    stroke(picture, lambda t: at(-200 + 26 * math.sin(math.pi * t), -150 * w ** 0.5 + 300 * w ** 0.5 * t), lambda t: 44 * w * (1 - 0.45 * abs(2 * t - 1)), [INK], 0.5, 15)
    stroke(picture, lambda t: at(-215 - 205 * t, 8 * math.sin(t * 5)), lambda t: 40 * w, [(150, 34, 26), (172, 46, 32)], 0.35, 16)
    blob(picture, [at(-412, -30 * w), at(-412, 30 * w), at(-458, 22 * w), at(-458, -22 * w)], INK, 17)
    if not small:
        spatter(picture, ((760, 190, 46, 14, 12), (300, 830, 40, 10, 9)), INK, 18)
    # Nothing past the paper's own edge, and the ink soaked in a little.
    paper = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
    blob(paper, ring, (255, 255, 255), 3, 4)
    picture.putalpha(paper.getchannel("A"))
    return picture.filter(ImageFilter.GaussianBlur(0.8))


def main() -> None:
    big, small = drawing(False), drawing(True)
    sizes = (256, 128, 64, 48, 32, 24, 16)
    frames = [(small if size <= 48 else big).resize((size, size), Image.LANCZOS) for size in sizes]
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
