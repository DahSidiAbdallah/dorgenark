"""The port's own map icons: redrawn copies of the game's two sheets of map icons,
8 times their size, which textures/map-icons/sheets.json puts in place of the game's
(src/texture_pack.cpp, "sheets"). All drawn here; no game file is read or shipped.

  python tools/map_icons/make_icons.py [out_dir]   (default: textures/map-icons)

Sheets, known by the hash of their palette (as the port's texture cache makes it) and
their size, with the places of the icons on them:
  - the map's icon sheet, 64x64: rings, the diamond, the chest, the objective's stars
    (yellow on this floor, blue on another), the red arrowhead, the insect cage, the S;
  - the HUD sheet, 128x64: only the leader's arrow (114, 0, 14x16) is taken from it.

Every colour keeps some red: the map shader (gs_draw.frag, mapRelief) tells icons drawn
into the map's picture from the map's own blue art by it, and leaves icons as they are.
"""

import json
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw

SCALE = 8  # the sheets' size against the game's
SS = 4  # drawn this much larger again, then brought down: smooth edges

OUTLINE = (58, 30, 14, 255)  # dark brown, red enough for the map shader
WHITE = (255, 255, 255, 255)


def canvas(width, height):
    image = Image.new("RGBA", (width * SCALE * SS, height * SCALE * SS), (0, 0, 0, 0))
    return image, ImageDraw.Draw(image)


def px(value):
    """Sheet texels to canvas pixels."""
    return value * SCALE * SS


def pts(points):
    return [(px(x), px(y)) for x, y in points]


def star(cx, cy, outer, inner, turn=-math.pi / 2):
    points = []
    for i in range(10):
        r = outer if i % 2 == 0 else inner
        a = turn + i * math.pi / 5
        points.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return points


def shaded_polygon(draw, points, base, light, outline_width=0.9):
    """A filled shape with a dark outline and a lighter upper part."""
    draw.polygon(pts(points), fill=OUTLINE)
    # Inset by shrinking toward the centre for the fill.
    cx = sum(p[0] for p in points) / len(points)
    cy = sum(p[1] for p in points) / len(points)

    def inset(amount):
        out = []
        for x, y in points:
            dx, dy = x - cx, y - cy
            d = math.hypot(dx, dy) or 1.0
            out.append((x - dx / d * amount, y - dy / d * amount))
        return out

    draw.polygon(pts(inset(outline_width)), fill=base)
    # The light: the upper half of the shape, inset further.
    upper = [(x, min(y, cy)) for x, y in inset(outline_width + 0.6)]
    draw.polygon(pts(upper), fill=light)


def ring(draw, cx, cy, radius, width, colour, light):
    def ellipse(r, fill):
        draw.ellipse([px(cx - r), px(cy - r), px(cx + r), px(cy + r)], fill=fill)

    ellipse(radius + 0.8, OUTLINE)
    ellipse(radius, colour)
    ellipse(radius - width * 0.45, light)
    ellipse(radius - width, OUTLINE)
    # Clear the middle.
    r = radius - width - 0.8
    draw.ellipse([px(cx - r), px(cy - r), px(cx + r), px(cy + r)], fill=(0, 0, 0, 0))


def icon_sheet():
    image, draw = canvas(64, 64)
    # Rings (0,0) and (18,0), 18x18: the light-blue and the red.
    ring(draw, 9, 9, 7.2, 2.4, (90, 200, 255, 255), (200, 240, 255, 255))
    ring(draw, 27, 9, 7.2, 2.4, (225, 70, 55, 255), (255, 160, 140, 255))
    # The diamond (36,0), 16x16: an orange gem.
    shaded_polygon(draw, [(44, 1.5), (50.5, 8), (44, 14.5), (37.5, 8)],
                   (240, 140, 40, 255), (255, 205, 120, 255))
    # The chest (52,0), 8x8: a little treasure chest.
    draw.rounded_rectangle([px(52.6), px(1.4), px(59.4), px(6.8)], radius=px(0.8), fill=OUTLINE)
    draw.rounded_rectangle([px(53.3), px(2.0), px(58.7), px(6.2)], radius=px(0.5), fill=(170, 95, 40, 255))
    draw.rectangle([px(53.3), px(2.0), px(58.7), px(3.4)], fill=(205, 125, 55, 255))  # lid
    draw.rectangle([px(53.3), px(3.4), px(58.7), px(3.9)], fill=OUTLINE)  # lid seam
    draw.rectangle([px(55.5), px(3.0), px(56.5), px(4.6)], fill=(255, 215, 80, 255))  # clasp
    # The objective's stars: yellow (0,18) on this floor, blue (0,34) on another.
    shaded_polygon(draw, star(8, 26.5, 7.0, 3.0), (250, 200, 30, 255), (255, 240, 150, 255))
    shaded_polygon(draw, star(8, 42.5, 7.0, 3.0), (70, 150, 250, 255), (180, 225, 255, 255))
    # The red arrowhead (17,19), 14x14: pointing up.
    shaded_polygon(draw, [(24, 19.8), (30.2, 31.5), (24, 28.2), (17.8, 31.5)],
                   (220, 50, 40, 255), (255, 130, 110, 255), 0.8)
    # The insect cage (32,18), 18x18: a round cage, its bars and a ring on top.
    cx, cy = 41, 28
    draw.ellipse([px(cx - 6.5), px(cy - 5.5), px(cx + 6.5), px(cy + 6.5)], fill=OUTLINE)
    draw.ellipse([px(cx - 5.7), px(cy - 4.7), px(cx + 5.7), px(cy + 5.7)], fill=(150, 215, 230, 255))
    for bx in (-3.2, 0.0, 3.2):
        draw.rectangle([px(cx + bx - 0.45), px(cy - 4.6), px(cx + bx + 0.45), px(cy + 5.6)], fill=(60, 110, 125, 255))
    draw.rectangle([px(cx - 5.6), px(cy + 3.0), px(cx + 5.6), px(cy + 3.8)], fill=(60, 110, 125, 255))
    draw.ellipse([px(cx - 1.6), px(cy - 8.2), px(cx + 1.6), px(cy - 5.0)], outline=OUTLINE, width=round(px(0.7)))
    # The S (0,50), 14x14: an orange badge.
    cx, cy = 7, 57
    draw.ellipse([px(cx - 6.4), px(cy - 6.4), px(cx + 6.4), px(cy + 6.4)], fill=OUTLINE)
    draw.ellipse([px(cx - 5.6), px(cy - 5.6), px(cx + 5.6), px(cy + 5.6)], fill=(235, 135, 35, 255))
    draw.ellipse([px(cx - 4.6), px(cy - 5.2), px(cx + 4.6), px(cy - 0.5)], fill=(250, 175, 80, 255))
    # The letter as two arcs.
    w = round(px(1.25))
    draw.arc([px(cx - 2.6), px(cy - 4.4), px(cx + 2.6), px(cy + 0.2)], 80, 360, fill=WHITE, width=w)
    draw.arc([px(cx - 2.6), px(cy - 0.4), px(cx + 2.6), px(cy + 4.4)], 260, 540, fill=WHITE, width=w)
    return image


def arrow_sheet():
    """The leader's arrow, after Ocarina of Time 3D's: an arrowhead with a notched back,
    in the blue of the transporter menu's 'you are here' pin, white-edged."""
    image, draw = canvas(128, 64)
    cx = 121.0
    tip, back, notch, half = 0.6, 15.2, 11.2, 6.4
    outer = [(cx, tip), (cx + half, back), (cx, notch), (cx - half, back)]
    draw.polygon(pts(outer), fill=(20, 30, 60, 255))  # a dark edge to lift it off the map

    def shrink(points, amount):
        mx = sum(p[0] for p in points) / 4
        my = sum(p[1] for p in points) / 4 + 2.0
        out = []
        for x, y in points:
            dx, dy = x - mx, y - my
            d = math.hypot(dx, dy) or 1.0
            out.append((x - dx / d * amount, y - dy / d * amount))
        return out

    draw.polygon(pts(shrink(outer, 0.7)), fill=WHITE)
    body = shrink(outer, 1.5)
    draw.polygon(pts(body), fill=(40, 95, 225, 255))
    # The lit left face and a highlight down the spine.
    left = [body[0], body[2], body[3]]
    draw.polygon(pts(left), fill=(90, 150, 255, 255))
    draw.line(pts([body[0], (cx, notch - 1.0)]), fill=(200, 225, 255, 255), width=round(px(0.5)))
    return image


def finish(image):
    return image.resize((image.width // SS, image.height // SS), Image.LANCZOS)


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("textures/map-icons")
    out.mkdir(parents=True, exist_ok=True)
    finish(icon_sheet()).save(out / "icons.png")
    finish(arrow_sheet()).save(out / "arrow.png")
    sheets = {
        "sheets": [
            {"clut": "272F0D1D2FD79C88", "width": 64, "height": 64, "scale": SCALE, "file": "icons.png",
             "rects": [[0, 0, 64, 64]]},
            {"clut": "E5DC9C02A8899AC7", "width": 128, "height": 64, "scale": SCALE, "file": "arrow.png",
             "rects": [[114, 0, 14, 16]]},
        ]
    }
    (out / "sheets.json").write_text(json.dumps(sheets, indent=2) + "\n", encoding="utf-8")
    print(f"map icons written to {out}")


if __name__ == "__main__":
    main()
