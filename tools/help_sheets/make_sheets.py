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
# and its scene: a part of one of the game's own sheets that shows the topic, cropped
# clear of that sheet's words. Lines are parted by |. Buttons are written {X} (Cross),
# {O} (Circle), {S} (Square), {T} (Triangle), {UP}, {DOWN}, {LR} (the d-pad's left and right) and by name ({R2}, {START}), drawn as the game's sheets draw them.
# A page whose scene is a list is the map marks' legend: a mark, then what it means.
# Page n of sheet k is the picture hb90kn (k 10 and up: a, b, ...). Keep in step with src/help_sheets.cpp.
SHEETS = [
    ('More Combos', [
        ('After the 2nd hit, push toward|your target and press {X}!',
         'You dash in with a step-in strike, and|the combo carries on to its end.',
         ('hb0011', (72, 97, 440, 280))),  # Basic Battle Controls (2): toe to toe
        ('For the last hit, pull away from|your target and press {X}!',
         'Your fighter finishes the combo with a|heavy blow, whatever the weapon.',
         ('hb0010', (287, 99, 438, 191))),  # Basic Battle Controls (1): a slash
        ('Press {O} just as the last hit|of a combo lands!',
         'You launch straight up into your|jumping slashes.',
         ('hb0050', (290, 225, 440, 340))),  # Jumping Slashes: a hit from the air
        ('After a shot or a kick, push|toward your target and press {X}!',
         'You dash in with a step-in strike:|start from afar, finish up close.',
         ('hb0010', (78, 192, 224, 280))),  # Basic Battle Controls (1): the gun
        ('Dashed in? Pull away from|your target and press {X}!',
         'The heavy finisher comes at once,|without the rest of the combo.',
         ('hb0010', (287, 99, 438, 191))),  # Basic Battle Controls (1): a slash
    ]),
    ('Hit Impact', [
        ('Attack while you sprint, and|the run carries your blow!',
         'Hold {R2}, then press {X}: the first swing|comes quicker and closes the distance.',
         ('hb0010', (287, 99, 438, 191))),  # Basic Battle Controls (1): a slash
        ('Blows now land with weight!',
         'Each hit freezes the fight for a split|second, and the controller rumbles.',
         ('hb0080', (72, 96, 440, 250))),  # The Lock-On Function (1): the blow's flash
    ]),
    ('Lock-On Upgrades', [
        ('Red arrows now mark the enemy|you are locked on to!',
         'Lock on with {UP}, as before.',
         ('hb0081', (160, 105, 245, 262))),  # The Lock-On Function (2): locked on
        ('When your target falls,|the lock moves on by itself!',
         'It goes to the nearest enemy, and a far|nearer one takes over without a press.',
         ('hb0081', (265, 105, 437, 262))),  # The Lock-On Function (2): switching targets
    ]),
    ('Saving Anywhere', [
        ('Hold {R1} and press {START} to open|the transporter menu anywhere!',
         'Turn on Save Anywhere in Settings first.|Save or use the Item Storage on the spot.',
         ('hb0002', (110, 150, 240, 276))),  # Transporter Functions (3): on a transporter
        ('Choose Teleport there to travel|to any transporter you have found!',
         'A save made away from a transporter|loads at the transporter of its area.',
         ('hb0001', (111, 268, 266, 365))),  # Transporter Functions (2): the warp
    ]),
    ('Sprinting and Walking', [
        ('Hold {R2} to sprint while exploring!',
         'Hold {L2} to walk. In Settings, {L2} can|switch between walking and running instead.',
         ('hb0290', (72, 97, 440, 384))),  # Controls -Movement-: the pad
        ('Your fighter now turns and|moves more smoothly!',
         'Smooth Turning and Snappy Moves can be|switched off in Settings.',
         ('hb0330', (72, 97, 205, 210))),  # Interplanetary Travel: on the move
    ]),
    ('Map Upgrades', [
        ('What the marks on|your maps mean (1)',
         'The small map in the corner|uses the same marks.',
         ['ring', 'Transporter', 'chest', 'Chest', 'shop', 'Shop', 'star', 'Your goal, on this floor',
          'blue star', 'Your goal, on another floor', 'stairs', 'Stairs']),
        ('What the marks on|your maps mean (2)',
         'Talk to the people with orbs,|and hunt the quarry at the red ?.',
         ['orange orb', 'Has Factory blueprints', 'blue orb', 'Updates your Info Edge',
          'red ?', 'A quarry to hunt']),
        ('People with an orb show on your|maps until you talk to them!',
         'Blue orbs tell you something new;|orange orbs hold Factory blueprints.',
         ('hb0560', (72, 165, 440, 290))),  # Those with Important Info
        ('Chests you have not opened|show on your maps too!',
         'In the parts you have explored,|before every save point is found.',
         ('hb0170', (72, 97, 440, 272))),  # The Map Display
        ('Find every transporter on a|planet for a big reward!',
         '50,000 Zehn, and every orb|and person on its maps.',
         ('hb0001', (111, 268, 266, 365))),  # Transporter Functions (2): the warp
        ('A red ? on your maps|is a quarry to hunt!',
         'Buy its sheet at the Galaxy Corporation,|then use the sheet inside the ? circle.',
         ('hb0110', (72, 97, 237, 225))),  # Thinking Circles: the ? over its circle
    ]),
    ('Factory Autobuild', [
        ('Pick a plan, and its factory|is built for you!',
         'Machines, conveyors, power and materials,|all in place. Then choose Run.',
         ('hb0522', (72, 160, 440, 284))),  # Let's Use the Factory (3): a machine
        ('An empty table means a|material is missing!',
         'The rest still goes up. Find what is|missing, then pick the plan again.',
         ('hb0521', (72, 160, 440, 308))),  # Let's Use the Factory (2)
        ('Rather build it yourself?|Press {S} in the Factory menu!',
         'That turns Autobuild off, and on again.|You can change what it built, too.',
         ('hb0520', (76, 100, 180, 215))),  # Let's Use the Factory (1)
    ]),
    ('Battle Helpers', [
        ('Your gun now reloads|by itself, and fast!',
         'It has a gauge of its own: shooting no|longer uses up your Action Gauge.',
         ('hb0150', (72, 166, 440, 278))),  # Gun Attacks
        ('Your hits do no damage?|Try another kind of attack!',
         'A charged attack, a jump attack, or a shot.|Your allies now look for what works, too.',
         ('hb0200', (72, 97, 440, 242))),  # Challenge Battles (1): big enemies
        ('In the air, an arrow shows|where you will land!',
         'It helps with jumps from ledge to ledge,|and when you attack from above.',
         ('hb0050', (290, 225, 440, 340))),  # Jumping Slashes
    ]),
    ('Finding Your Way', [
        ('An arrow and a distance|lead you to your goal!',
         'Off the screen, the arrow sits at|the edge and points the way.',
         ('hb0100', (72, 97, 202, 198))),  # Next-Episode Markers (1)
        ('Cannot travel yet?|A companion tells you why!',
         'Press {X} to close what they say.',
         ('hb0330', (72, 97, 205, 210))),  # Interplanetary Travel
        ('Hunting for a bounty? Choose|it in the Hunting Record!',
         'Open it from Battle Recorder in the main|menu: a box says where the monster lives.',
         ('hb0510', (90, 230, 425, 370))),  # Player Bonus (1): two beasts
    ]),
    ('Items and Equipment', [
        ('In the main menu, {S} on the|equipment slots wears the best!',
         'Choosing a slot goes straight to|its list, the strongest first.',
         ('hb0131', (72, 97, 440, 250))),  # Changing Equipment (2)
        ('In Items, mark several|at once with {S}!',
         '{X} puts them where the cursor is;|{R2} sends them to the Item Storage.',
         ('hb0131', (72, 97, 440, 250))),
        ('Mark several in a transporter\'s|Item Storage too, with {S}!',
         '{T} moves them between your bag and the|storage; {X} puts them where you point.',
         ('hb0131', (72, 97, 440, 250))),
        ("Press {T} on Toady's screen|to open the Almanac!",
         'It shows every weapon you can make.|{X} on one picks its two weapons for you.',
         ('hb0120', (78, 99, 186, 222))),  # Weapon Synthesis (1): Toady
        ('The Revelation Flow now|uses your Item Storage too!',
         'You can place an item there|without fetching it first.',
         ('hb0190', (72, 97, 440, 236))),  # Burning Strike (1): the chart
    ]),
    ('Insectron', [
        ('Insectron in the main menu|has all about your Insectors!',
         'It reads ? ? ? until you have a trap.|{L1} and {R1} turn its pages.',
         ('hb0210', (72, 97, 196, 190))),  # Insector Traps
        ('This Place shows what lives|where you stand!',
         'And which of your food brings it. Press {X}|to set a trap with the best food.',
         ('hb0210', (72, 97, 196, 190))),
        ('Caught one? Collect it|from wherever you are!',
         'A message tells you of a catch, and|Insectron is marked New in the menu.',
         ('hb0210', (72, 97, 196, 190))),
        ('Feed and compare them|under Insectors!',
         '{L2} sorts them, and {R2} chooses which|are shown. Press {S} to match two.',
         ('hb0250', (72, 97, 222, 190))),  # Watch Your Insector's Status
        ('Collection has a place for|every Insector there is!',
         'It keeps each one you have caught, where|you found it, and what it likes to eat.',
         ('hb0210', (72, 97, 196, 190))),
        ('Feed your Insectors|whenever you like!',
         'No wait between meals, and feeding or|combining no longer shortens their life.',
         ('hb0250', (72, 97, 222, 190))),
        ('Pairs shows what every two|of them would make!',
         'The ones you never had come first.|Press {X} to pair them: both leave for good.',
         ('hb0250', (72, 97, 222, 190))),
        ('Off to the tournament?|Choose your five before you go!',
         'Under Insectors, press {X} on each one.|They stand ready when you enter.',
         ('hb0250', (72, 97, 222, 190))),
    ]),
    ('Ally Orders', [
        ('In battle, hold {R1} to see your|orders, and press one to give it!',
         '{UP} Go All-Out, {DOWN} Step Back,|{LR} Fight Separately or Pick Same Target.',
         ('hb0060', (72, 97, 440, 240))),  # Instructing Allies (1): the party
        ('Someone hurt? Hold {R1} and|press {R2} for Heal Up!',
         'For a few seconds, your allies heal|anyone who is hurt, if they can.',
         ('hb0061', (246, 128, 440, 246))),  # Instructing Allies (2): the four commands
    ]),
    ('Fusing with Toady', [
        ('Toady has a place of his|own in the main menu!',
         'Ready shows what he can make now and|what you gain. Press {X} to feed him.',
         ('hb0120', (78, 99, 186, 222))),  # Weapon Synthesis (1): Toady
        ('Almost Ready shows what|a fusion still needs!',
         'A weapon to season, to find, or to take|out of storage: {X} brings it to you.',
         ('hb0120', (78, 99, 186, 222))),
        ('Want a weapon? Press {S}|to track it!',
         'Tracked keeps each step to get it. Once it|is ready, Toady is marked New in the menu.',
         ('hb0120', (78, 99, 186, 222))),
        ('Find the right weapon|with {L2} and {R2}!',
         '{L2} asks how to sort, and {R2} what to show.|The same order again turns it round.',
         ('hb0120', (78, 99, 186, 222))),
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
    # Linux: the fonts as wide as Arial first, so the words fit as they do there.
    for name in ('LiberationSans-Bold.ttf', 'Arimo-Bold.ttf', 'NimbusSans-Bold.otf', 'FreeSansBold.ttf',
                 'NotoSans-Bold.ttf', 'DejaVuSans-Bold.ttf'):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            continue
    try:
        return ImageFont.load_default(size)
    except TypeError:  # a Pillow from before 10.1: its own size alone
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
    if token in ('X', 'O', 'S', 'T'):
        draw.ellipse(box, fill=(40, 40, 48, 255), outline=(200, 200, 210, 255), width=2)
        cx, cy, r = x + ICON / 2, y, ICON * 0.26
        if token == 'O':
            draw.ellipse((cx - r, cy - r, cx + r, cy + r), outline=(235, 70, 70, 255), width=2)
        elif token == 'S':
            draw.rectangle((cx - r, cy - r, cx + r, cy + r), outline=(240, 130, 200, 255), width=2)
        elif token == 'T':
            draw.polygon((cx, cy - r - 1, cx + r + 1, cy + r - 1, cx - r - 1, cy + r - 1),
                         outline=(90, 220, 160, 255), width=2)
        else:
            draw.line((cx - r, cy - r, cx + r, cy + r), fill=(110, 160, 255, 255), width=2)
            draw.line((cx - r, cy + r, cx + r, cy - r), fill=(110, 160, 255, 255), width=2)
        return ICON
    if token == 'LR':
        # The directional buttons, the left and right arms lit.
        cx, arm, half = x + ICON / 2, ICON / 2, 3.5
        grey, lit = (90, 90, 100, 255), (240, 240, 240, 255)
        draw.rectangle((cx - half, y - arm, cx + half, y + arm), fill=grey, outline=(30, 30, 36, 255))
        draw.rectangle((cx - arm, y - half, cx + arm, y + half), fill=grey, outline=(30, 30, 36, 255))
        draw.rectangle((cx - arm, y - half, cx - half, y + half), fill=lit)
        draw.rectangle((cx + half, y - half, cx + arm, y + half), fill=lit)
        return ICON
    if token in ('UP', 'DOWN'):
        # The directional buttons, the up or down arm lit.
        cx, arm, half = x + ICON / 2, ICON / 2, 3.5
        grey, lit = (90, 90, 100, 255), (240, 240, 240, 255)
        draw.rectangle((cx - half, y - arm, cx + half, y + arm), fill=grey, outline=(30, 30, 36, 255))
        draw.rectangle((cx - arm, y - half, cx + arm, y + half), fill=grey, outline=(30, 30, 36, 255))
        draw.rectangle((cx - half, y - arm, cx + half, y - half) if token == 'UP' else
                       (cx - half, y + half, cx + half, y + arm), fill=lit)
        return ICON
    width = button_width(token)
    draw.rounded_rectangle((x, y - ICON // 2, x + width, y + ICON // 2), radius=5, fill=(40, 40, 48, 255),
                           outline=(200, 200, 210, 255), width=2)
    draw.text((x + width / 2, y + 1), token, font=font(12), fill=(240, 240, 240, 255), anchor='mm')
    return width


def button_width(token):
    return ICON if token in ('X', 'O', 'S', 'T', 'UP', 'DOWN', 'LR') else max(ICON + 10, 8 + 7 * len(token))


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
        widths = [draw.textlength(v, font=face) if k == 'text' else button_width(v) for k, v in parts]
        x = centre[0] - sum(widths) / 2
        for (kind, value), w in zip(parts, widths):
            if kind == 'text':
                draw.text((x, y), value, font=face, fill=fill, anchor='lm', stroke_width=2, stroke_fill=outline)
            else:
                draw_icon(draw, int(x), int(y), value)
            x += w
        y += line_gap


SCENE = (72, 96, 440, 250)


def sheet_picture(disc, name):
    pack = disc.read('menu' + SEP + 'help_board' + SEP + 'en' + SEP + name + '_en.img')
    return decode(im3_pictures(pack)[name.encode()])


# The map marks, where they stand on the port's own icon sheet (tools/map_icons, 8 times
# the game's size) and the colour the game side gives the light ones (square_minimap.cpp).
MARKS = {
    'ring': ((0, 0, 144, 144), None), 'chest': ((416, 4, 484, 66), None), 'shop': ((10, 396, 102, 512), None),
    'star': ((4, 150, 124, 262), None), 'blue star': ((4, 278, 124, 390), None),
    'stairs': ((132, 296, 222, 380), None),
    'orange orb': ((128, 398, 240, 512), (255, 148, 16)), 'blue orb': ((128, 398, 240, 512), (40, 152, 240)),
    'red ?': ((254, 398, 370, 512), (255, 70, 60)),
}


def legend(marks):
    """The scene of a legend page: each mark beside its meaning, in two columns or one."""
    sheet = Image.open(Path(__file__).resolve().parents[2] / 'textures/map-icons/icons.png').convert('RGBA')
    width, height = SCENE[2] - SCENE[0], SCENE[3] - SCENE[1]
    img = Image.new('RGBA', (width, height), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)
    pairs = list(zip(marks[::2], marks[1::2]))
    step = height // len(pairs)
    for k, (mark, words) in enumerate(pairs):
        box, tint = MARKS[mark]
        icon = sheet.crop(box)
        if tint:
            # A ball keeps its white shine; the ? takes the colour whole.
            shine = 250 if mark.endswith('orb') else 256
            icon.putdata([(r, g, b, a) if r > shine and b > shine else
                          (*(min(255, c * t // (190 if shine == 250 else 255)) for c, t in zip((r, g, b), tint)), a)
                          for r, g, b, a in icon.getdata()])
        size = step - 1
        icon = icon.resize((round(icon.width * size / icon.height), size), Image.LANCZOS)
        y = k * step + step // 2
        img.alpha_composite(icon, (84 - icon.width // 2, y - size // 2))
        draw.text((112, y), words, font=font(16), fill=(240, 240, 240, 255), anchor='lm',
                  stroke_width=2, stroke_fill=(20, 20, 30, 255))
    return img


def make(base, title, page, pages, caption, lines, scene):
    img = base.copy()
    # The scene: the old one cleared to the panel's colour, the topic's picture fitted in.
    panel = img.getpixel((74, 360))
    ImageDraw.Draw(img).rectangle((68, 96, 444, 299), fill=panel)
    x0, y0, x1, y1 = SCENE
    crop = scene
    scale = min((x1 - x0) / crop.width, (y1 - y0) / crop.height)
    fitted = crop.resize((max(1, round(crop.width * scale)), max(1, round(crop.height * scale))), Image.LANCZOS)
    img.alpha_composite(fitted, (x0 + (x1 - x0 - fitted.width) // 2, y0 + (y1 - y0 - fitted.height) // 2))
    # The title bar and its page count, then the lower panel, cleared.
    fill_rows(img, 72, 440, 64, 92, 71)
    fill_rows(img, 72, 440, 300, 376, 73)
    draw = ImageDraw.Draw(img)
    heading = title + (' (%d)' % (page + 1) if pages > 1 else '')
    draw.text((80, 78), heading, font=font(17), fill=(240, 240, 240, 255), anchor='lm')
    draw.text((432, 78), '%02d/%02d' % (page + 1, pages), font=font(17), fill=(240, 240, 240, 255), anchor='rm')
    # The gold oval, as the game's.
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
        for n, (caption, lines, source) in enumerate(pages):
            tex = 'hb90%s%d' % ('0123456789abcdef'[k], n)
            scene = legend(source) if isinstance(source, list) else sheet_picture(disc, source[0]).crop(source[1])
            page = encode(make(base, title, n, len(pages), caption, lines, scene), tim)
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
