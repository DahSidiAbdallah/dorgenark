"""Help sheets for this port's own features, made from the player's disc.

The game's Help menu shows sheets listed in helpsheet_data_EN.txt, each page an
IM3 pack (menu/help_board/en/hbNNNN_en.img) holding one 512x448 TIM2 picture, 8-bit
indexed, its 256 colours in CSM1 order, the pixels in the GS's 8-bit swizzle, alpha
0x80 opaque. The picture is a whole page: a framed title bar with the page count, a
scene, a caption in a gold oval and green lines below.

This builds the port's sheets from the game's own "The Lock-On Function (1)" page
(hb0080): its frame and scene kept, its words painted over and ours written in, in a
rounded bold face from Windows. The result goes to disc/HELP/hb90NN_en.img, the same
size as hb0080, which src/help_sheets.cpp puts in place of that file's data when the
menu loads one of ours. Nothing of the disc is kept in the repository.

usage: python tools/help_sheets/make_sheets.py [disc folder, default disc]
"""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'disc'))
from european import disc_from_folder, im3_pictures  # noqa: E402
from PIL import Image, ImageDraw, ImageFont, ImageOps  # noqa: E402

SEP = chr(92)
WIDTH, HEIGHT = 512, 448
TEMPLATE = 'hb0080'

# Each sheet: its title and pages; each page its caption in the oval, the green lines
# and whether the scene is mirrored. Lines are parted by |. Buttons are written {X} (Cross), {O} (Circle),
# {R2} and {UP}, and drawn as the game's sheets draw them. Page n of sheet k is the
# picture hb90kn. Keep in step with the list lines in src/help_sheets.cpp.
SHEETS = [
    ('More Combos', [
        ('Mid-combo, push toward your|target and press {X}!',
         'You dash in with a step-in strike, and|the combo carries on from its middle.', True),
        ('Mid-combo, pull away from your|target and press {X}!',
         'Your fighter finishes the combo with a|heavy blow, whatever the weapon.', False),
        ('Press {O} just as the last hit|of a combo lands!',
         'You launch straight up into your|jumping slashes.', True),
    ]),
    ('Dodging and Hit Impact', [
        ('Tap {R2} in battle to dodge!',
         'You hop away along the stick, or back with|the stick at rest. Hold {R2} to sprint.', False),
        ('Blows now land with weight!',
         'Each hit freezes the fight for a split|second, and the controller rumbles.', True),
    ]),
    ('Lock-On Upgrades', [
        ('Red arrows now mark the enemy|you are locked on to!',
         'Lock on with {UP}, as before.', True),
        ('When your target falls,|the lock moves on by itself!',
         'It goes to the nearest enemy, and a far|nearer one takes over without a press.', False),
    ]),
]


def clut_index(i):
    block, j = i & ~31, i & 31
    if 8 <= j < 16:
        j += 8
    elif 16 <= j < 24:
        j -= 8
    return block + j


def swizzle_map(w, h):
    m = [0] * (w * h)
    for y in range(h):
        for x in range(w):
            block = (y & ~0xF) * w + (x & ~0xF) * 2
            swap = (((y + 2) >> 2) & 1) * 4
            pos_y = (((y & ~3) >> 1) + (y & 1)) & 0x7
            column = pos_y * w * 2 + ((x + swap) & 0x7) * 4
            byte = ((y >> 1) & 1) + ((x >> 2) & 2)
            m[y * w + x] = block + column + byte
    return m


SWIZZLE = swizzle_map(WIDTH, HEIGHT)


def tim_layout(tim):
    total, clut_size, image_size, header_size, colors = struct.unpack_from('<IIIHH', tim, 16)
    pixels_at = 16 + header_size
    return pixels_at, image_size, pixels_at + image_size, clut_size


def decode(tim):
    pixels_at, image_size, clut_at, clut_size = tim_layout(tim)
    swizzled = tim[pixels_at:pixels_at + image_size]
    clut = tim[clut_at:clut_at + clut_size]
    pal = []
    for i in range(256):
        k = clut_index(i) * 4
        r, g, b, a = clut[k:k + 4]
        pal.append((r, g, b, min(255, a * 2)))
    img = Image.new('RGBA', (WIDTH, HEIGHT))
    img.putdata([pal[swizzled[SWIZZLE[i]]] for i in range(WIDTH * HEIGHT)])
    return img


def encode(img, tim):
    pixels_at, image_size, clut_at, clut_size = tim_layout(tim)
    q = img.quantize(colors=256, method=Image.Quantize.FASTOCTREE, dither=Image.Dither.NONE)
    palette = q.getpalette(rawmode='RGBA') or []
    palette += [0] * (1024 - len(palette))
    clut = bytearray(1024)
    for i in range(256):
        r, g, b, a = palette[i * 4:i * 4 + 4]
        k = clut_index(i) * 4
        clut[k:k + 4] = bytes((r, g, b, (a * 128 + 127) // 255))
    linear = q.tobytes()
    swizzled = bytearray(WIDTH * HEIGHT)
    for i in range(WIDTH * HEIGHT):
        swizzled[SWIZZLE[i]] = linear[i]
    out = bytearray(tim)
    out[pixels_at:pixels_at + image_size] = swizzled
    out[clut_at:clut_at + clut_size] = clut
    return bytes(out)


def font(size):
    for name in ('ARLRDBD.TTF', 'arialbd.ttf', 'segoeuib.ttf'):
        try:
            return ImageFont.truetype(str(Path('C:/Windows/Fonts') / name), size)
        except OSError:
            continue
    return ImageFont.load_default()


def fill_rows(img, x0, x1, y0, y1, sample_x):
    """Each row painted with its colour at sample_x (a part with no words)."""
    px = img.load()
    for y in range(y0, y1):
        colour = px[sample_x, y]
        for x in range(x0, x1):
            px[x, y] = colour


ICON = 20


def draw_icon(draw, x, y, token):
    """A button as the game's sheets draw one, its left edge at x, centred on y."""
    box = (x, y - ICON // 2, x + ICON, y + ICON // 2)
    if token in ('X', 'O', 'UP'):
        draw.ellipse(box, fill=(40, 40, 48, 255), outline=(200, 200, 210, 255), width=2)
        cx, cy, r = x + ICON / 2, y, ICON * 0.26
        if token == 'O':
            draw.ellipse((cx - r, cy - r, cx + r, cy + r), outline=(235, 70, 70, 255), width=2)
        elif token == 'X':
            draw.line((cx - r, cy - r, cx + r, cy + r), fill=(110, 160, 255, 255), width=2)
            draw.line((cx - r, cy + r, cx + r, cy - r), fill=(110, 160, 255, 255), width=2)
        else:
            draw.polygon([(cx, y - 6), (cx - 6, y + 4), (cx + 6, y + 4)], fill=(240, 240, 240, 255))
        return ICON
    width = ICON + 10
    draw.rounded_rectangle((x, y - ICON // 2, x + width, y + ICON // 2), radius=5, fill=(40, 40, 48, 255),
                           outline=(200, 200, 210, 255), width=2)
    draw.text((x + width / 2, y + 1), token, font=font(12), fill=(240, 240, 240, 255), anchor='mm')
    return width


def pieces(line):
    out, rest = [], line
    while '{' in rest:
        before, _, after = rest.partition('{')
        token, _, rest = after.partition('}')
        if before:
            out.append(('text', before))
        out.append(('icon', token))
    if rest:
        out.append(('text', rest))
    return out


def outlined(draw, centre, text, size, fill, outline, line_gap=24):
    """Centred lines, outlined, with {BUTTON} pictures among the words."""
    face = font(size)
    lines = text.split('|')
    y = centre[1] - (len(lines) - 1) * line_gap / 2
    for line in lines:
        parts = pieces(line)
        widths = [draw.textlength(v, font=face) if k == 'text' else (ICON if v in ('X', 'O', 'UP') else ICON + 10)
                  for k, v in parts]
        x = centre[0] - sum(widths) / 2
        for (kind, value), w in zip(parts, widths):
            if kind == 'text':
                draw.text((x, y), value, font=face, fill=fill, anchor='lm', stroke_width=2, stroke_fill=outline)
            else:
                draw_icon(draw, int(x), int(y), value)
            x += w
        y += line_gap


def make(base, title, page, pages, caption, lines, mirror):
    img = base.copy()
    if mirror:
        # The scene alone, mirrored inside the frame.
        scene = img.crop((72, 96, 440, 300))
        img.paste(ImageOps.mirror(scene), (72, 96))
    # The title bar and its page count, then the lower panel, cleared.
    fill_rows(img, 72, 440, 64, 92, 71)
    fill_rows(img, 72, 440, 300, 376, 73)
    draw = ImageDraw.Draw(img)
    heading = title + (' (%d)' % (page + 1) if pages > 1 else '')
    draw.text((80, 78), heading, font=font(17), fill=(240, 240, 240, 255), anchor='lm')
    draw.text((432, 78), '%02d/%02d' % (page + 1, pages), font=font(17), fill=(240, 240, 240, 255), anchor='rm')
    # The gold oval, as the game's, over the old one.
    draw.ellipse((76, 250, 436, 316), fill=(196, 146, 40, 255), outline=(120, 80, 20, 255), width=2)
    outlined(draw, (256, 283), caption, 16, (255, 255, 255, 255), (20, 20, 20, 255))
    outlined(draw, (256, 344), lines, 15, (130, 255, 150, 255), (10, 30, 20, 255))
    return img


def main():
    folder = Path(sys.argv[1] if len(sys.argv) > 1 else 'disc')
    disc = disc_from_folder(folder)
    name = 'menu' + SEP + 'help_board' + SEP + 'en' + SEP + TEMPLATE + '_en.img'
    pack = disc.read(name)
    tim = im3_pictures(pack)[TEMPLATE.encode()]
    tim_at = pack.index(tim)
    base = decode(tim)
    out_dir = folder / 'HELP'
    out_dir.mkdir(exist_ok=True)
    for k, (title, pages) in enumerate(SHEETS):
        for n, (caption, lines, mirror) in enumerate(pages):
            tex = 'hb90%d%d' % (k, n)
            page = encode(make(base, title, n, len(pages), caption, lines, mirror), tim)
            out = bytearray(pack)
            out[tim_at:tim_at + len(page)] = page
            # The IM3 entry's name: the texture the menu asks for.
            out[0x10:0x30] = tex.encode().ljust(0x20, bytes(1))
            (out_dir / (tex + '_en.img')).write_bytes(bytes(out))
            if '--png' in sys.argv:
                decode(page).save(out_dir / (tex + '.png'))
            print('wrote', out_dir / (tex + '_en.img'))


if __name__ == '__main__':
    main()
