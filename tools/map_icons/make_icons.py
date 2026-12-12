"""The port's own map icons: redrawn copies of the game's sheets of map markers,
8 times their size, which textures/map-icons/sheets.json puts in place of the game's
(src/texture_pack.cpp, "sheets"). All drawn here; no game file is read or shipped.

  python tools/map_icons/make_icons.py [out_dir]   (default: textures/map-icons)

Sheets, known by the hash of their palette (as the port's texture cache makes it) and
their size, with the places of the markers on them:
  - the map's icon sheet, 64x64: rings, the diamond, the chest, the objective's stars
    (yellow on this floor, blue on another), the red arrowhead, the insect cage, the S,
    and in its empty cells the port's stairs (16..52, 36, one per way up); the person
    cell (16, 50) is left out, prompt_regions.cpp draws the orb people there;
  - the HUD sheet, 128x64: the leader's arrow, the view cone, the orange pointer, the
    glow and the four cream triangles (its battle lock-on arrows are left as they are);
  - the transporter map's sheet, 128x64: its red triangles and round grate (not its pin,
    whose blue the leader's arrow takes, nor its frames);
  - the transporter map's dashed ring, 32x32.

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
CREAM = ((250, 226, 165, 255), (255, 246, 215, 255))
RED = ((215, 50, 40, 255), (255, 135, 115, 255))
ORANGE = ((240, 140, 40, 255), (255, 205, 120, 255))


def canvas(width, height):
    image = Image.new("RGBA", (width * SCALE * SS, height * SCALE * SS), (0, 0, 0, 0))
    return image, ImageDraw.Draw(image)


def px(value):
    """Sheet texels to canvas pixels."""
    return value * SCALE * SS


def pts(points):
    return [(px(x), px(y)) for x, y in points]


def finish(image):
    return image.resize((image.width // SS, image.height // SS), Image.LANCZOS)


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
    # The light: the shape inset a little further, cut to its upper half.
    mask = Image.new("L", draw.im.size, 0)
    ImageDraw.Draw(mask).polygon(pts(inset(outline_width + 0.6)), fill=255)
    ImageDraw.Draw(mask).rectangle([0, round(px(cy)), mask.width, mask.height], fill=0)
    draw._image.paste(Image.new("RGBA", mask.size, light), (0, 0), mask)


def ring(draw, cx, cy, radius, width, colour, light):
    def disc(r, fill):
        draw.ellipse([px(cx - r), px(cy - r), px(cx + r), px(cy + r)], fill=fill)

    disc(radius + 0.8, OUTLINE)
    disc(radius, colour)
    disc(radius - width * 0.45, light)
    disc(radius - width, OUTLINE)
    disc(radius - width - 0.8, (0, 0, 0, 0))


def soft(width, height, colour, alpha_at):
    """A soft shape at the sheet's final size: alpha_at(x, y) in sheet texels, 0 to 1."""
    image = Image.new("RGBA", (width * SCALE, height * SCALE), (0, 0, 0, 0))
    pix = image.load()
    for y in range(height * SCALE):
        for x in range(width * SCALE):
            a = alpha_at((x + 0.5) / SCALE, (y + 0.5) / SCALE)
            if a > 0.0:
                pix[x, y] = colour + (int(min(1.0, a) * 255),)
    return image


def icon_sheet():
    image, draw = canvas(64, 64)
    # Rings (0,0) and (18,0), 18x18, the light-blue and the red: glowing, added after
    # the brush work (glow_ring) with no dark edge, as the game pulses them.
    # The diamond (36,0), 16x16: an orange gem.
    shaded_polygon(draw, [(44, 1.5), (50.5, 8), (44, 14.5), (37.5, 8)], *ORANGE)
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
    shaded_polygon(draw, [(24, 19.8), (30.2, 31.5), (24, 28.2), (17.8, 31.5)], *RED, 0.8)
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
    w = round(px(1.25))
    draw.arc([px(cx - 2.6), px(cy - 4.4), px(cx + 2.6), px(cy + 0.2)], 80, 360, fill=WHITE, width=w)
    draw.arc([px(cx - 2.6), px(cy - 0.4), px(cx + 2.6), px(cy + 4.4)], 260, 540, fill=WHITE, width=w)
    image = finish(image)
    # Stairs (16..52, 36), 12x12 each, climbing up, right, down, left on the map: drawn by
    # the port where the map block's collision has a stair (square_minimap.cpp).
    stair = stairs_icon()
    for i, angle in enumerate((0, -90, 180, 90)):
        image.alpha_composite(stair.rotate(angle, resample=Image.BICUBIC), ((16 + 12 * i) * SCALE, 36 * SCALE))
    image.alpha_composite(glow_ring(18, 18, 9.0, 9.0, 6.4, (120, 215, 255)), (0, 0))
    image.alpha_composite(glow_ring(18, 18, 9.0, 9.0, 6.4, (255, 95, 75)), (18 * SCALE, 0))
    return image


def stairs_icon():
    """A flight of steps climbing toward the top: treads narrowing as they rise, cream
    with ink edges, the top one lightest."""
    image = Image.new("RGBA", (12 * SCALE * SS, 12 * SCALE * SS), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)
    steps = 4
    for k in range(steps):
        # k = 0 the bottom tread.
        half = 5.2 - 0.85 * k
        top = 10.8 - (k + 1) * 2.35
        bottom = top + 2.35
        draw.rectangle([px(6 - half), px(top), px(6 + half), px(bottom)], fill=OUTLINE)
        shade = 205 + 14 * k
        draw.rectangle([px(6 - half + 0.6), px(top + 0.6), px(6 + half - 0.6), px(bottom - 0.35)],
                       fill=(255, shade, int(shade * 0.72), 255))
    return image.resize((12 * SCALE, 12 * SCALE), Image.LANCZOS)


def glow_ring(width, height, cx, cy, radius, colour, core=0.9, glow=2.2):
    """A ring of light: a bright core fading softly both ways, no hard or dark edge. The
    game grows, squashes and fades these as they pulse; soft, they stay whole."""
    white = tuple(min(255, c + 110) for c in colour)

    def alpha(x, y):
        d = abs(math.hypot(x - cx, y - cy) - radius)
        return math.exp(-(d / glow) ** 2) * 0.55 + (1.0 if d < core else max(0.0, 1.0 - (d - core) / 0.6)) * 0.45

    image = soft(width, height, colour, alpha)
    core_image = soft(width, height, white, lambda x, y: max(0.0, 1.0 - abs(math.hypot(x - cx, y - cy) - radius) / core) * 0.8)
    image.alpha_composite(core_image)
    return image


def arrow(draw, cx, top, bottom, half, notch):
    """The leader's arrow, after Ocarina of Time 3D's: an arrowhead with a notched back,
    in the blue of the transporter menu's 'you are here' pin, white-edged."""
    outer = [(cx, top), (cx + half, bottom), (cx, notch), (cx - half, bottom)]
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
    draw.polygon(pts([body[0], body[2], body[3]]), fill=(90, 150, 255, 255))  # the lit left face
    draw.line(pts([body[0], (cx, notch - 1.0)]), fill=(200, 225, 255, 255), width=round(px(0.5)))


def hud_sheet():
    """The HUD sheet's map markers (128x64): the view cone (0,0), the orange pointer
    (92,0), the leader's arrow (113,0), the glow (92,26) and the four cream triangles
    (48..120, 44)."""
    image, draw = canvas(128, 64)
    arrow(draw, 120.5, 0.8, 15.0, 6.2, 11.0)
    # The orange pointer, pointing down.
    shaded_polygon(draw, [(93.8, 2.2), (111.2, 2.2), (102.5, 20.8)], *ORANGE)
    # The four triangles: up, down, left, right.
    shaded_polygon(draw, [(56.5, 45.8), (63.4, 60.2), (49.6, 60.2)], *CREAM)
    shaded_polygon(draw, [(67.6, 45.8), (81.4, 45.8), (74.5, 60.2)], *CREAM)
    shaded_polygon(draw, [(85.8, 53.5), (100.2, 46.6), (100.2, 60.4)], *CREAM)
    shaded_polygon(draw, [(118.2, 53.5), (103.8, 46.6), (103.8, 60.4)], *CREAM)
    image = finish(image)

    # The view cone: a soft blue wedge from the leader (its narrow end, below) outward.
    def cone(x, y):
        apex_x, apex_y, top = 22.5, 50.0, 8.0
        if y < top or y > apex_y:
            return 0.0
        t = (apex_y - y) / (apex_y - top)  # 0 at the apex, 1 at the top
        edge = 1.0 - abs(x - apex_x) / (1.0 + t * 17.0)
        if edge <= 0.0:
            return 0.0
        return min(1.0, edge * 3.0) * (1.0 - t) ** 1.3 * 0.75

    image.alpha_composite(soft(46, 54, (150, 200, 255), cone), (0, 0))

    # The glow: a soft white-blue light.
    def glow(x, y):
        return max(0.0, 1.0 - math.hypot(x - 8.0, y - 8.0) / 7.0) ** 1.6

    image.alpha_composite(soft(16, 16, (225, 235, 255), glow), (92 * SCALE, 26 * SCALE))
    return image


def transporter_sheet():
    """The transporter map's markers (128x64): the red triangles (38,0) and (38,20) and
    the round grate (58,0)."""
    image, draw = canvas(128, 64)
    shaded_polygon(draw, [(40.2, 2.0), (56.4, 10.0), (40.2, 18.0)], *RED)
    shaded_polygon(draw, [(40.0, 22.2), (56.0, 22.2), (48.0, 38.2)], *RED)
    cx, cy = 68.5, 10.5

    def disc(r, fill):
        draw.ellipse([px(cx - r), px(cy - r), px(cx + r), px(cy + r)], fill=fill)

    disc(9.3, OUTLINE)
    disc(8.4, (90, 200, 255, 255))
    disc(6.6, OUTLINE)
    disc(5.9, (150, 95, 55, 255))
    for g in (-3.0, 0.0, 3.0):
        draw.line(pts([(cx + g, cy - 5.6), (cx + g, cy + 5.6)]), fill=(90, 52, 28, 255), width=round(px(0.8)))
        draw.line(pts([(cx - 5.6, cy + g), (cx + 5.6, cy + g)]), fill=(90, 52, 28, 255), width=round(px(0.8)))
    return finish(image)


def ring_sheet():
    """The transporter map's dashed ring about the pin (its own 32x32 texture): soft
    glowing dashes, no dark edge, as the game spins, squashes and fades it."""
    cx = cy = 16.0

    def dashes(x, y):
        angle = math.degrees(math.atan2(y - cy, x - cx)) % 30.0
        along = max(0.0, 1.0 - max(0.0, abs(angle - 15.0) - 6.0) / 2.5)
        d = abs(math.hypot(x - cx, y - cy) - 13.2)
        return along * math.exp(-(d / 1.5) ** 2)

    image = soft(32, 32, (130, 220, 255), dashes)
    core = soft(32, 32, (235, 250, 255), lambda x, y: dashes(x, y) ** 3 * 0.9)
    image.alpha_composite(core)
    return image


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("textures/map-icons")
    out.mkdir(parents=True, exist_ok=True)
    icon_sheet().save(out / "icons.png")
    hud_sheet().save(out / "hud.png")
    transporter_sheet().save(out / "transporter.png")
    ring_sheet().save(out / "ring.png")
    stale = out / "arrow.png"
    if stale.is_file():
        stale.unlink()
    sheets = {
        "sheets": [
            {"clut": "272F0D1D2FD79C88", "width": 64, "height": 64, "scale": SCALE, "file": "icons.png",
             "rects": [[0, 0, 64, 50], [0, 50, 16, 14], [46, 50, 18, 14]]},
            {"clut": "E5DC9C02A8899AC7", "width": 128, "height": 64, "scale": SCALE, "file": "hud.png",
             "rects": [[0, 0, 46, 54], [92, 0, 21, 24], [113, 0, 15, 19], [92, 26, 16, 16],
                       [48, 44, 18, 18], [66, 44, 18, 18], [84, 44, 18, 18], [102, 44, 18, 18]]},
            {"clut": "AE97E648B390A346", "width": 128, "height": 64, "scale": SCALE, "file": "transporter.png",
             "rects": [[38, 0, 20, 20], [58, 0, 21, 21], [38, 20, 20, 20]]},
            {"clut": "240E3F68BDDC3449", "width": 32, "height": 32, "scale": SCALE, "file": "ring.png",
             "rects": [[0, 0, 32, 32]]},
        ]
    }
    (out / "sheets.json").write_text(json.dumps(sheets, indent=2) + "\n", encoding="utf-8")
    print(f"map icons written to {out}")


if __name__ == "__main__":
    main()
