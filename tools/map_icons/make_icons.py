"""The port's own map icons: redrawn copies of the game's sheets of map markers,
8 times their size, which textures/map-icons/sheets.json puts in place of the game's
(src/texture_pack.cpp, "sheets"). All drawn here; no game file is read or shipped.

  python tools/map_icons/make_icons.py [out_dir]   (default: textures/map-icons)

Sheets, known by the hash of their palette (as the port's texture cache makes it) and
their size, with the places of the markers on them:
  - the map's icon sheet, 64x64: rings, the diamond, the chest, the objective's stars
    (yellow on this floor, blue on another), the red arrowhead, the insect cage, the S,
    and in its empty cells the port's own: stairs (16..52, 36, one per way up), the orb
    people (16, 50) and the bounties' target (32, 50), both light, for the colour the
    game side draws them in;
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

from PIL import Image, ImageDraw, ImageFont

SCALE = 8  # the sheets' size against the game's
SS = 4  # drawn this much larger again, then brought down: smooth edges

# Of the icons drawn in a colour of the game side's, which doubles it.
# Green enough that a red or orange tint, and its blends into the light, stay clear of
# the map art's own pure red (gs_draw.frag, mapMarker), which is drawn as a door.
TINTED_INK = (50, 84, 60, 255)
OUTLINE = (104, 50, 20, 255)  # brown ink, red enough for the map shader even half covered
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


def hard(image):
    """Icons with whole edges: each texel solid or clear. They are drawn into the map's
    picture, where a half-clear edge over the map's blue is neither icon nor map; the map
    shader (mapRelief) smooths the edge as it puts the picture on the screen."""
    r, g, b, a = image.split()
    solid = a.point(lambda v: 255 if v >= 128 else 0)
    # The colours of the edge texels as if whole: the resampling mixed clear black in.
    return Image.merge("RGBA", (r, g, b, solid))


def flat(width, height, paint, ink=OUTLINE):
    """An icon painted over its own ink, so no edge texel mixes with the clear."""
    image = Image.new("RGBA", (width * SCALE * SS, height * SCALE * SS), ink[:3] + (0,))
    paint(ImageDraw.Draw(image), image)
    return hard(image.resize((width * SCALE, height * SCALE), Image.LANCZOS))


def disc(draw, cx, cy, r, fill):
    draw.ellipse([px(cx - r), px(cy - r), px(cx + r), px(cy + r)], fill=fill)


def glossy(draw, image, cx, cy, r, base, light):
    """A round badge lit from above: its colour deepening from light to base."""
    mask = Image.new("L", image.size, 0)
    ImageDraw.Draw(mask).ellipse([px(cx - r), px(cy - r), px(cx + r), px(cy + r)], fill=255)
    shade = Image.new("RGBA", (1, image.height))
    for y in range(image.height):
        t = min(1.0, max(0.0, (y / (SCALE * SS) - (cy - r)) / (2 * r)))
        t = t * t * (3 - 2 * t)
        shade.putpixel((0, y), tuple(round(light[i] + (base[i] - light[i]) * t) for i in range(3)) + (255,))
    image.paste(shade.resize(image.size), (0, 0), mask)


def transporter(base, light, seam):
    """18x18: the game's ring of eight parts."""

    def paint(draw, image):
        disc(draw, 9, 9, 8.9, OUTLINE)
        disc(draw, 9, 9, 7.9, seam)
        for k in range(8):
            a = 45 * k
            draw.pieslice([px(9 - 7.9), px(9 - 7.9), px(9 + 7.9), px(9 + 7.9)], a + 7, a + 38, fill=base)
            draw.pieslice([px(9 - 6.9), px(9 - 6.9), px(9 + 6.9), px(9 + 6.9)], a + 9, a + 36, fill=light)
        disc(draw, 9, 9, 4.5, OUTLINE)
        # The middle open, as the game's.
        draw.ellipse([px(9 - 3.5), px(9 - 3.5), px(9 + 3.5), px(9 + 3.5)], fill=OUTLINE[:3] + (0,))

    return flat(18, 18, paint)


def chest_icon():
    """8x8: a treasure chest, its rounded lid, gold bands and lock."""
    gold, wood, lid = (255, 205, 70, 255), (190, 100, 42, 255), (226, 140, 62, 255)

    def paint(draw, image):
        draw.rounded_rectangle([px(0.1), px(0.5), px(7.9), px(7.6)], radius=px(1.7), fill=OUTLINE)
        draw.rectangle([px(0.1), px(4.5), px(7.9), px(7.6)], fill=OUTLINE)
        draw.rounded_rectangle([px(0.8), px(1.2), px(7.2), px(5.0)], radius=px(1.3), fill=lid)
        draw.rectangle([px(0.8), px(3.5), px(7.2), px(6.9)], fill=wood)
        for x in (1.5, 5.6):
            draw.rectangle([px(x), px(1.2), px(x + 0.9), px(6.9)], fill=gold)
        draw.rectangle([px(0.8), px(3.3), px(7.2), px(3.9)], fill=OUTLINE)
        draw.rounded_rectangle([px(2.95), px(2.6), px(5.05), px(5.3)], radius=px(0.5), fill=OUTLINE)
        draw.rounded_rectangle([px(3.4), px(3.0), px(4.6), px(4.9)], radius=px(0.3), fill=gold)

    return flat(8, 8, paint)


def shop_icon():
    """14x14: the game's orange S in its dark outline."""

    def paint(draw, image):
        def letter(width, fill):
            # Two arcs of one stroke, round-ended.
            path = []
            for k in range(41):
                a = math.radians(-32 - 238 * k / 40)
                path.append((7 + 3.15 * math.cos(a), 4.45 + 2.45 * math.sin(a)))
            for k in range(1, 41):
                a = math.radians(-90 + 238 * k / 40)
                path.append((7 + 3.15 * math.cos(a), 9.35 + 2.45 * math.sin(a)))
            for x, y in path:
                disc(draw, x, y, width / 2, fill)
            for (x0, y0), (x1, y1) in zip(path, path[1:]):
                draw.line([px(x0), px(y0), px(x1), px(y1)], fill=fill, width=round(px(width)))

        letter(4.3, (74, 32, 10, 255))
        letter(2.3, (255, 160, 30, 255))
        letter(1.0, (255, 214, 110, 255))

    return flat(14, 14, paint)


def person_icon():
    """14x14: someone with an orb over them, as that orb: a shining ball. Light, for the
    orb's own colour, which the game side gives."""

    def paint(draw, image):
        disc(draw, 7, 7, 6.8, TINTED_INK)
        glossy(draw, image, 7, 7, 5.8, (128, 128, 128), (205, 205, 205))
        draw.ellipse([px(3.6), px(2.2), px(8.6), px(6.0)], fill=(255, 255, 255, 255))
        draw.arc([px(2.6), px(2.6), px(11.4), px(11.4)], 25, 95, fill=(225, 225, 225, 255), width=round(px(0.9)))

    return flat(14, 14, paint, TINTED_INK)


def target_icon():
    """14x14: a bounty, a ring with four ticks and a dot. Light, as the person."""
    light = (250, 250, 250, 255)

    def shape(draw, grow, fill, hole):
        disc(draw, 7, 7, 5.0 + grow, fill)
        disc(draw, 7, 7, 3.3 - grow, hole)
        for dx, dy in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            a, b = (7 + dx * 2.9, 7 + dy * 2.9), (7 + dx * 5.6, 7 + dy * 5.6)
            w = 0.65 + grow
            draw.rectangle([px(min(a[0], b[0]) - w), px(min(a[1], b[1]) - w), px(max(a[0], b[0]) + w),
                            px(max(a[1], b[1]) + w)], fill=fill)
        disc(draw, 7, 7, 1.35 + grow, fill)

    def paint(draw, image):
        disc(draw, 7, 7, 5.0, TINTED_INK)  # the gaps inked: the mark reads on any room
        shape(draw, 0.75, TINTED_INK, TINTED_INK)
        shape(draw, 0.0, light, TINTED_INK)

    return flat(14, 14, paint, TINTED_INK)


def icon_sheet():
    image, draw = canvas(64, 64)
    # The ink's colour under the clear, as in flat().
    image.paste(OUTLINE[:3] + (0,), [0, 0, image.width, image.height])
    # The diamond (36,0), 16x16: an orange gem.
    shaded_polygon(draw, [(44, 0.8), (51.2, 8), (44, 15.2), (36.8, 8)], *ORANGE)
    # The objective's stars: yellow (0,18) on this floor, blue (0,34) on another.
    shaded_polygon(draw, star(8, 26.5, 7.6, 3.5), (250, 190, 20, 255), (255, 236, 130, 255), 1.1)
    shaded_polygon(draw, star(8, 42.5, 7.6, 3.5), (85, 205, 235, 255), (130, 245, 255, 255), 1.1)
    # The red arrowhead (17,19), 14x14: pointing up.
    shaded_polygon(draw, [(24, 19.2), (30.8, 32.2), (24, 28.8), (17.2, 32.2)], *RED, 1.0)
    # The insect cage (32,18), 18x18: a round cage, its bars and a ring on top.
    cx, cy = 41, 28
    draw.ellipse([px(cx - 2.3), px(cy - 9.4), px(cx + 2.3), px(cy - 4.8)], fill=OUTLINE)
    draw.ellipse([px(cx - 1.2), px(cy - 8.3), px(cx + 1.2), px(cy - 5.9)], fill=(150, 225, 130, 255))
    draw.ellipse([px(cx - 7.4), px(cy - 6.4), px(cx + 7.4), px(cy + 7.4)], fill=OUTLINE)
    draw.ellipse([px(cx - 6.4), px(cy - 5.4), px(cx + 6.4), px(cy + 6.4)], fill=(150, 225, 130, 255))
    for bx in (-3.3, 0.0, 3.3):
        draw.rectangle([px(cx + bx - 0.6), px(cy - 4.9), px(cx + bx + 0.6), px(cy + 6.0)], fill=(70, 110, 50, 255))
    draw.rectangle([px(cx - 5.9), px(cy + 2.4), px(cx + 5.9), px(cy + 3.6)], fill=(70, 110, 50, 255))
    image = hard(finish(image))
    # Stairs (16..52, 36), 12x12 each, climbing up, right, down, left on the map: drawn by
    # the port where the map block's collision has a stair (square_minimap.cpp).
    stair = stairs_icon()
    for i, angle in enumerate((0, -90, 180, 90)):
        image.paste(hard(stair.rotate(angle)), ((16 + 12 * i) * SCALE, 36 * SCALE))
    # The transporters (0,0) used and (18,0) not yet; the chest (52,0), the S (0,50), the
    # person (16,50) and the target (32,50).
    image.paste(transporter((85, 205, 235, 255), (110, 242, 255, 255), (62, 130, 140, 255)), (0, 0))
    image.paste(transporter((225, 70, 62, 255), (255, 100, 90, 255), (135, 42, 42, 255)), (18 * SCALE, 0))
    image.paste(chest_icon(), (52 * SCALE, 0))
    image.paste(shop_icon(), (0, 50 * SCALE))
    image.paste(person_icon(), (16 * SCALE, 50 * SCALE))
    image.paste(target_icon(), (32 * SCALE, 50 * SCALE))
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
             "rects": [[0, 0, 64, 64]]},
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
