"""Draws the logo: the programs' icon, dorgenark.ico, and docs/logo.png; and writes the
launcher's, wordmark.png beside this (Dah's own picture), into src/logo_data.h as bytes.
With --launcher, only that.

The Dorgenark in ink over a blue brushed swirl, on rough paper: brush strokes laid down
bristle by bristle, so the edges are dry and uneven as a hand's. Drawn from nothing (no game
art). Needs Pillow:

    python src/launcher/make_icon.py
"""

import io
import math
import random
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

SIZE = 1024
C = SIZE / 2
HERE = Path(__file__).resolve()
ICON = HERE.with_name("dorgenark.ico")
WORDMARK = HERE.with_name("wordmark.png")
WORDMARK_WIDTH = 868  # twice what it takes on a 1080-line screen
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


def at(x, y):
    """A place on the ship's own sheet, 940 wide, on the picture."""
    return C + (x - 478) * 0.93, C + (y - 372) * 0.93


def brushed(picture, points, colours, way, seed, outline=0, gaps=0.12):
    """A shape filled with strokes `way` (degrees), the odd one missing, inked round its edge."""
    rng = random.Random(seed)
    points = [at(x, y) for x, y in points]
    mask = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
    blob(mask, points, (255, 255, 255), seed, 2.5)
    layer = Image.new("RGBA", (SIZE, SIZE), colours[0] + (255,))
    draw = ImageDraw.Draw(layer)
    cx, cy = sum(x for x, _ in points) / len(points), sum(y for _, y in points) / len(points)
    dx, dy = math.cos(math.radians(way)), math.sin(math.radians(way))
    for out in range(-460, 460, 5):
        along = -460
        while along < 460:
            length = rng.uniform(40, 190)
            o = out + rng.uniform(-2, 2)
            if rng.random() > gaps:
                draw.line((cx + dx * along - dy * o, cy + dy * along + dx * o, cx + dx * (along + length) - dy * o,
                           cy + dy * (along + length) + dx * o), fill=rng.choice(colours) + (255,), width=rng.randint(2, 6))
            along += length
    picture.paste(layer, mask=mask.getchannel("A"))
    if outline:
        for a, b in zip(points, points[1:] + points[:1]):
            ink(picture, a, b, outline, rng)


def ink(picture, a, b, width, rng):
    """A pen's line, pressed harder in places."""
    draw = ImageDraw.Draw(picture)
    steps = max(2, int(math.hypot(b[0] - a[0], b[1] - a[1]) / 5))
    press = rng.uniform(0, 6.3)
    for i in range(steps + 1):
        t = i / steps
        r = width / 2 * (0.75 + 0.35 * math.sin(press + t * 5) + rng.uniform(-0.08, 0.08))
        x, y = a[0] + (b[0] - a[0]) * t + rng.uniform(-0.7, 0.7), a[1] + (b[1] - a[1]) * t + rng.uniform(-0.7, 0.7)
        draw.ellipse((x - r, y - r, x + r, y + r), fill=INK + (255,))


def ship(picture, small):
    rng = random.Random(31)
    line = 13 if small else 7
    dark = [INK, (34, 31, 38), (46, 42, 48)]
    steel = [(58, 62, 66), (40, 42, 48), (92, 98, 98)]
    wood = [(122, 66, 34), (146, 84, 44), (98, 50, 28)]
    cloth = [(246, 236, 206), (232, 216, 176), (252, 246, 226)]
    roof = [(38, 62, 128), (52, 84, 156), (28, 44, 96)]
    gold = [(206, 170, 70), (228, 196, 98), (176, 138, 50)]
    red = [(176, 38, 32), (200, 52, 40)]
    hull = [(228, 450), (360, 425), (500, 442), (690, 388), (822, 296), (826, 370), (792, 455), (722, 532),
            (622, 592), (520, 618), (440, 606), (362, 576), (308, 540), (262, 480)]
    castle = [(578, 300), (590, 140), (640, 140), (648, 190), (690, 165), (735, 135), (808, 150), (812, 300), (700, 385), (600, 395)]
    sails = ([(490, 130), (588, 164), (578, 206), (592, 248), (480, 196)],
             [(414, 178), (520, 210), (592, 246), (624, 338), (515, 290), (402, 256)],
             [(408, 254), (522, 298), (544, 384), (470, 352), (394, 318)])
    fins = [(806, 300), (850, 240), (914, 176), (896, 232), (942, 188), (920, 238), (942, 256), (906, 272), (896, 302), (850, 304)]
    # Bare paper round it, where the blue stops short.
    for shape in (hull, castle, fins, *sails):
        middle = [sum(v) / len(shape) for v in zip(*shape)]
        wide = [at(x + (x - middle[0]) * 0.07 + (12 if x > middle[0] else -12), y + (y - middle[1]) * 0.07 + (12 if y > middle[1] else -12)) for x, y in shape]
        blob(picture, wide, (240, 233, 214), 41, 4)
    brushed(picture, fins, gold, -45, 42, line)
    for tip, foot in (((880, 334), 366), ((868, 371), 404)):
        brushed(picture, [(800, foot - 14), tip, (800, foot + 10)], steel, -15, 43, line * 0.6)
    # The pylons, the torches and their fires, the flag.
    brushed(picture, [(703, 4), (712, 150), (686, 152)], dark, 90, 44)
    brushed(picture, [(796, 14), (790, 170), (768, 222)], dark, 90, 45)
    brushed(picture, [(704, 76), (754, 66), (740, 98), (696, 112)], red, -10, 46, line * 0.5)
    brushed(picture, [(812, 152), (832, 152), (828, 226), (808, 226)], wood, 90, 47, line * 0.6)
    for x, y in ((748, 124), (822, 152)):
        brushed(picture, [(x - 13, y), (x - 11, y - 34), (x + 2, y - 46), (x + 6, y - 74), (x + 15, y - 34), (x + 12, y)],
                [(236, 110, 30), (248, 170, 52), (216, 62, 26)], 80, 48, 0, 0.0)
    brushed(picture, castle, dark + steel[:1], 78, 49, line * 0.6)
    brushed(picture, [(612, 34), (626, 100), (654, 138), (572, 138), (598, 100)], roof, 80, 50, line * 0.8)
    brushed(picture, [(700, 160), (738, 130), (806, 144), (798, 182), (704, 190)], roof, 5, 51, line * 0.6)
    brushed(picture, [(640, 172), (672, 150), (706, 172), (700, 190), (644, 190)], roof, 10, 52, line * 0.6)
    if not small:
        for x, y in ((598, 150), (612, 150), (626, 150), (600, 214), (620, 214), (640, 222), (728, 208), (748, 206), (768, 208), (662, 222), (740, 246), (764, 246)):
            brushed(picture, [(x - 4, y), (x + 4, y), (x + 4, y + 15), (x - 4, y + 15)], [(246, 196, 84)], 90, 53, 0, 0)
    # The bow's spike and the claws under it.
    brushed(picture, [(4, 564), (112, 512), (262, 468), (276, 512), (92, 548)], steel, -18, 54, line * 0.8)
    for tip, left, right in (((204, 674), (290, 566), (326, 566)), ((290, 698), (340, 594), (364, 600)),
                             ((348, 698), (382, 612), (402, 618)), ((403, 698), (414, 626), (430, 628))):
        brushed(picture, [tip, left, right], steel, -55, 55, line * 0.7)
    # The hull: the wood below, the dark band and its ports above.
    brushed(picture, hull, wood, -14, 56, line)
    band = [(228, 450), (360, 425), (500, 442), (690, 388), (822, 296), (826, 362), (700, 462), (520, 524), (400, 512), (262, 482)]
    brushed(picture, band, dark, -16, 57)
    if not small:
        stroke(picture, lambda t: at(372 + 440 * t, 456 + 8 * math.sin(t * 3) - 128 * t ** 1.7), lambda t: 9, [(150, 128, 78)], 0.5, 58)
        for x, y in ((536, 492), (580, 480), (622, 464), (664, 446), (704, 424), (742, 398)):
            brushed(picture, [(x, y), (x + 15, y - 6), (x + 15, y + 9), (x, y + 15)], [(240, 233, 214)], 0, 59, 0, 0)
    # The bow gun.
    brushed(picture, [(326, 512), (352, 500), (432, 466), (462, 492), (440, 516), (382, 544), (350, 560), (330, 546)], steel, -25, 60, line * 0.8)
    x, y = at(342, 532)
    ImageDraw.Draw(picture).ellipse((x - 14, y - 22, x + 14, y + 22), fill=INK + (255,))
    # Masts, sails, rigging.
    for a, b in (((465, 134), (492, 410)), ((536, 90), (562, 400))):
        ink(picture, at(*a), at(*b), line * 1.7, rng)
    for number, sail in enumerate(sails):
        brushed(picture, sail, cloth, 78, 61 + number, line, 0.05)
        if not small:
            (x1, y1), (x2, y2) = sail[0], sail[-1]
            for t in (0.3, 0.55, 0.8):
                top = (sail[0][0] + (sail[1][0] - sail[0][0]) * t, sail[0][1] + (sail[1][1] - sail[0][1]) * t)
                ink(picture, at(top[0], top[1] + 8), at(top[0] + 3, top[1] + 42), 2.5, rng)
    # The skull and its hat on the middle sail.
    brushed(picture, [(430, 208), (444, 200), (462, 206), (478, 216), (476, 232), (452, 226), (432, 222)], red, 10, 70, 0, 0)
    brushed(picture, [(440, 222), (468, 230), (466, 246), (456, 254), (444, 248)], [INK], 10, 71, 0, 0)
    for a, b in (((428, 240), (480, 264)), ((432, 262), (476, 238))):
        ink(picture, at(*a), at(*b), line * 0.8, rng)
    if not small:
        for a, b in (((92, 528), (465, 136)), ((92, 528), (536, 92)), ((110, 522), (402, 256)), ((150, 505), (394, 318)), ((536, 92), (690, 150))):
            ink(picture, at(*a), at(*b), 3, rng)
        spatter(picture, ((300, 250, 50, 12, 9), (780, 620, 50, 12, 10)), INK, 72)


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
    ship(picture, small)
    # Nothing past the paper's own edge, and the ink soaked in a little.
    paper = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))
    blob(paper, ring, (255, 255, 255), 3, 4)
    picture.putalpha(paper.getchannel("A"))
    return picture.filter(ImageFilter.GaussianBlur(0.8))


def launcher_logo() -> None:
    picture = Image.open(WORDMARK).convert("RGBA")
    height = round(picture.height * WORDMARK_WIDTH / picture.width)
    png = io.BytesIO()
    picture.resize((WORDMARK_WIDTH, height), Image.LANCZOS).save(png, "PNG", optimize=True)
    data = png.getvalue()
    rows = ["    " + ",".join(str(b) for b in data[at : at + 32]) + "," for at in range(0, len(data), 32)]
    HEADER.write_text(
        "#pragma once\n\n// The launcher's logo as a PNG: written by src/launcher/make_icon.py.\nnamespace rg\n{\n"
        "inline constexpr unsigned char kLogoPng[] = {\n" + "\n".join(rows) + "\n};\n} // namespace rg\n",
        encoding="ascii", newline="\n")
    print(f"wrote {HEADER}, {len(data)} bytes of picture")


def main() -> None:
    launcher_logo()
    if "--launcher" in sys.argv:
        return
    big, small = drawing(False), drawing(True)
    sizes = (256, 128, 64, 48, 32, 24, 16)
    frames = [(small if size <= 32 else big).resize((size, size), Image.LANCZOS) for size in sizes]
    frames[0].save(ICON, sizes=[(size, size) for size in sizes], append_images=frames[1:])
    big.resize((512, 512), Image.LANCZOS).save(LOGO)
    print(f"wrote {ICON} and {LOGO}")


if __name__ == "__main__":
    main()
