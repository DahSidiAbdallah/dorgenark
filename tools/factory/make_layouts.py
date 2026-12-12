"""Lays out every production plan on the Factory's floor, as a player would by hand, for
src/factory_autobuild.cpp (src/factory_layouts.inc). The rules are the game's own
(FACTORY.BIN, FactoryProduceRun and FactoryStep): each kind of material needs its machine,
hot metal a cooler beside a conveyor, what meets in an assembler must arrive at the same
moment, and every machine but conveyors needs a power cord from one of the floor's sockets.

    python tools/factory/make_layouts.py [--show]
"""
import itertools
import sys
from collections import deque

N, F = 16, 3
DX, DY = (0, 1, 0, -1), (1, 0, -1, 0)

# id: (size, coarse cells taken, fine rects taken, power points, paths, speed). A path: the
# cell and heading it is entered by and the ones it is left by, facing 0 (down).
PARTS = {
    0: ((2, 2), [(0, 0, 1, 1)], [(1, 1, 2, 5), (3, 0, 4, 4)], [(0, 2, 1), (5, 2, 3)], [((1, 0, 0), (0, 1, 0))], 4),
    1: ((2, 1), [(0, 0, 1, 0)], [(1, 0, 4, 2), (0, 1, 0, 1), (5, 1, 5, 1)], [(-1, 1, 1), (6, 1, 3)],
        [((1, 0, 0), (1, 0, 0))], 5),
    2: ((1, 3), [(0, 0, 0, 2)], [(0, 1, 2, 5), (1, 0, 1, 0), (1, 6, 1, 8)], [(-1, 1, 1), (3, 1, 3)],
        [((0, 0, 0), (0, 2, 0))], 6),
    3: ((2, 2), [(0, 0, 0, 0), (1, 0, 1, 1)], [(3, 0, 5, 5), (1, 2, 1, 2), (2, 1, 2, 2)], [(6, 3, 3)],
        [((1, 0, 0), (1, 1, 0))], 2),
    4: ((3, 3), [(1, 0, 1, 2), (0, 1, 0, 1), (2, 1, 2, 1)],
        [(4, 0, 4, 0), (3, 1, 5, 5), (4, 6, 4, 8), (1, 3, 1, 4), (2, 3, 2, 5), (7, 4, 7, 5), (6, 3, 6, 5)],
        [(2, 1, 1), (6, 1, 3)], [((1, 0, 0), (1, 2, 0))], 5),
    5: ((1, 2), [(0, 0, 0, 1)], [(0, 0, 2, 5)], [(-1, 2, 1), (3, 2, 3)], [((0, 0, 0), (0, 1, 0))], 3),
    6: ((1, 1), [(0, 0, 0, 0)], [(0, 0, 2, 2)], [(1, -1, 0)], [], 0),
    11: ((1, 3), [(0, 0, 0, 2)], [(0, 0, 2, 5), (1, 6, 1, 6), (1, 8, 1, 8)], [(-1, 4, 1), (3, 4, 3)],
         [((0, 0, 1), (0, 2, 0)), ((0, 0, 3), (0, 2, 0))], 7),
    12: ((1, 3), [(0, 0, 0, 2)], [(0, 0, 2, 6), (1, 7, 1, 8)], [(-1, 5, 1), (3, 5, 3)],
         [((0, 0, 0), (0, 2, 0)), ((0, 0, 1), (0, 2, 0)), ((0, 0, 3), (0, 2, 0))], 8),
    13: ((1, 1), [(0, 0, 0, 0)], [(0, 0, 2, 2)], [(-1, 1, 1), (3, 1, 3)], [((0, 0, 0), (0, 0, 0))], 1),
    14: ((1, 1), [(0, 0, 0, 0)], [(0, 0, 2, 2)], [(-1, 1, 1), (3, 1, 3)], [((0, 0, 2), (0, 0, 2))], 1),
    15: ((1, 1), [(0, 0, 0, 0)], [(1, 0, 1, 0), (1, 2, 1, 2)], [], [((0, 0, 0), (0, 0, 0)), ((0, 0, 2), (0, 0, 2))], 1),
    16: ((1, 1), [(0, 0, 0, 0)], [(1, 1, 1, 2), (2, 1, 2, 1)], [], [((0, 0, 3), (0, 0, 0)), ((0, 0, 2), (0, 0, 1))], 1),
}
SOURCE, PRODUCT, BELT, CORNER, COOLER = 13, 14, 15, 16, 6
SMELTER, PRESS = 4, 5
CAPACITY = {0: 3, 1: 2, 2: 3, 3: 3, 4: 3, 5: 3, 6: 3, 11: 3, 12: 1, 13: 4, 14: 1, 15: 40, 16: 30}
CORDS, CORD_POINTS, CORD_TOTAL = 24, 36, 296
PORTS = ([(x, 1, 0) for x in (10, 13, 16, 31, 34, 37)] + [(x, 46, 2) for x in (10, 13, 16, 31, 34, 37)] +
         [(1, y, 1) for y in (10, 13, 16, 31, 34, 37)] + [(46, y, 3) for y in (10, 13, 16, 31, 34, 37)])

# What the materials need (item +4): the machine, or the metal's two and a cooler.
NEEDS = {'D': [0], 'B': [1], 'C': [2], 'E': [3], 'M': [SMELTER, PRESS]}

# The disc's plans: id, kind (which materials meet where), the materials' kinds.
PLANS = [
    (0, 2, 'MCB'), (1, 4, 'MMBC'), (2, 3, 'MMBB'), (3, 4, 'MMBD'), (4, 4, 'MMMC'), (5, 3, 'MMDD'), (6, 3, 'MBEE'),
    (7, 4, 'DDDM'), (8, 3, 'MBMC'), (9, 4, 'MEBC'), (10, 4, 'MMBD'), (11, 3, 'MEDD'), (12, 3, 'MBEE'), (13, 0, 'MC'),
    (14, 1, 'MCB'), (15, 1, 'MMB'), (16, 0, 'MC'), (24, 2, 'CCB'), (25, 1, 'CCC'), (26, 4, 'BCBC'), (27, 3, 'CCCB'),
    (28, 3, 'CCBB'), (31, 0, 'CD'), (32, 0, 'CE'), (33, 4, 'EEED'), (34, 0, 'ED'), (35, 0, 'EE'),
]


def rotate(size, rect0, p, d):
    """GridRotatePoint: p of a part facing 0, its cells' rect from rect0, facing d."""
    x0, y0 = rect0
    w, h = (size if d % 2 == 0 else size[::-1])
    x1, y1 = x0 + w - 1, y0 + h - 1
    x, y, t = p
    return [(x0 + x, y0 + y), (x0 + y, y1 - x), (x1 - x, y1 - y), (x1 - y, y0 + x)][d] + ((t + d) % 4,)


class Clash(Exception):
    pass


class Floor:
    def __init__(self):
        self.parts, self.cell, self.fine, self.count = [], {}, {}, {}

    def put(self, i, x, y, d=0):
        """x, y the part's first cell by the least column and row."""
        size, coarse, fine, _, _, _ = PARTS[i]
        n = len(self.parts)
        if self.count.get(i, 0) >= CAPACITY[i]:
            raise Clash
        self.count[i] = self.count.get(i, 0) + 1
        for grid, rects, k, taken in ((self.cell, coarse, 1, N), (self.fine, fine, F, N * F)):
            for r in rects:
                a = rotate((size[0] * k, size[1] * k), (x * k, y * k), (r[0], r[1], 0), d)
                b = rotate((size[0] * k, size[1] * k), (x * k, y * k), (r[2], r[3], 0), d)
                for cy in range(min(a[1], b[1]), max(a[1], b[1]) + 1):
                    for cx in range(min(a[0], b[0]), max(a[0], b[0]) + 1):
                        if not (0 <= cx < taken and 0 <= cy < taken) or (cx, cy) in grid:
                            raise Clash
                        if k == F and any((cx, cy) in (p[:2], (p[0] - DX[p[2]], p[1] - DY[p[2]])) for p in PORTS):
                            raise Clash
                        grid[cx, cy] = n
        self.parts.append((i, x, y, d))
        return n

    def walk(self, x, y):
        """The way of what is put on the source at x, y: [(part, ticks on leaving it)]."""
        n = self.cell[x, y]
        i, _, _, d = self.parts[n]
        way, t, heading = [], 0, d
        out = (x, y)
        while True:
            t += PARTS[i][5]
            way.append((n, t, heading))
            if i == PRODUCT:
                return way
            nx, ny = out[0] + DX[heading], out[1] + DY[heading]
            if (nx, ny) not in self.cell:
                return None
            n = self.cell[nx, ny]
            i, px, py, d = self.parts[n]
            for a, b in PARTS[i][4]:
                s = rotate(PARTS[i][0], (px, py), a, d)
                if s == (nx, ny, heading):
                    e = rotate(PARTS[i][0], (px, py), b, d)
                    out, heading = e[:2], e[2]
                    break
            else:
                return None
            if len(way) > 80:
                return None


def lane(floor, kind, x, bottom, rows, cooled_below, snake=None):
    """A material's lane down column x whose last cell is row bottom, rows cells long (and
    the source above it). cooled_below: the cell after the lane is a corner, which a cooler can face."""
    y = bottom - rows + 1
    if rows < 1 or y < 1:
        raise Clash
    need = NEEDS[kind]
    height = sum(PARTS[m][0][1] for m in need)
    cool = kind == 'M'
    if height + (1 if cool and not cooled_below else 0) > rows:
        raise Clash
    top = x + (1 if kind == 'D' else 0)
    plain = rows - height - (1 if cool and not cooled_below else 0)
    before = plain // 2 if not cool else 0
    if snake is None:
        source = floor.put(SOURCE, top, y - 1)
    else:
        # Up column x + 2, over, and down: room for the wait while the others are put together.
        side = top + 2 if kind != 'D' else top + 1
        floor.put(CORNER, top, y - 1, 0)
        for c in range(top + 1, side):
            floor.put(BELT, c, y - 1, 1)
        floor.put(CORNER, side, y - 1, 3)
        for r in range(y, y + snake):
            floor.put(BELT, side, r, 2)
        source = floor.put(SOURCE, side, y + snake, 2)
    r = y
    for _ in range(before):
        floor.put(BELT, top, r, 2)
        r += 1
    for m in need:
        w = {0: 0, 1: -1, 2: 0, 3: -1, 4: -1, 5: 0}[m]
        floor.put(m, x + w, r)
        r += PARTS[m][0][1]
    cooled = (x, r) if cool else None
    while r <= bottom:
        floor.put(BELT, x, r, 2)
        r += 1
    return source, cooled


def across(floor, x, y, to):
    """From the bottom of the lane in column x, cell y, sideways to beside column to."""
    s = 1 if to > x else -1
    floor.put(CORNER, x, y, 1 if s > 0 else 2)
    for c in range(x + s, to, s):
        floor.put(BELT, c, y, 1 if s > 0 else 3)


def skeleton(kind, variant):
    """What the lanes lead to: (parts to put, [(column, bottom row, corner below?)])."""
    f = Floor()
    v, s = variant
    if kind == 0:
        a, b, c, y = 7 - s, 7 + s, 7, 9 + v
        f.put(11, c, y)
        across(f, a, y, c)
        across(f, b, y, c)
        end = (c, y + 3)
        lanes = [(a, y - 1, True), (b, y - 1, True)]
    elif kind == 1:
        a, b, c, y = 8 - s, 8 + s, 8, 9 + v
        f.put(12, c, y)
        across(f, a, y, c)
        across(f, b, y, c)
        end = (c, y + 3)
        lanes = [(a, y - 1, True), (b, y - 1, True), (c, y - 1, False)]
    elif kind == 2:
        a, b, m, y = 2, 2 + 2 * s, 2 + s, 7 + v
        c, d = 9, 12
        f.put(11, m, y)
        across(f, a, y, m)
        across(f, b, y, m)
        z = y + 2
        f.put(11, c, z)
        joined(f, m, y + 3, c, z)
        across(f, d, z, c)
        end = (c, z + 3)
        lanes = [(a, y - 1, True), (b, y - 1, True), (d, z - 1, True)]
    elif kind == 3:
        y = 7 + v
        a, b, m1, m2, c, d, e = 8 - 3 - s, 8 - 1, 8 - 3 + (1 if s < 2 else 0) - (1 if s < 2 else 0), 11, 9, 13, 8
        a, b, m1, m2, c, d = 3, 7, 5, 11, 9, 13
        f.put(11, m1, y)
        f.put(11, m2, y)
        for p, q in ((a, m1), (b, m1), (c, m2), (d, m2)):
            across(f, p, y, q)
        z = y + 2
        f.put(11, e, z)
        joined(f, m1, y + 3, e, z)
        joined(f, m2, y + 3, e, z)
        end = (e, z + 3)
        lanes = [(a, y - 1, True), (b, y - 1, True), (c, y - 1, True), (d, y - 1, True)]
    else:
        y = 8 + v
        a, m, b, c, d = 5 - s, 5, 5 + s, 9, 12
        f.put(12, m, y)
        across(f, a, y, m)
        across(f, b, y, m)
        z = y + 1
        f.put(11, c, z)
        joined(f, m, y + 3, c, z)
        across(f, d, z, c)
        end = (c, z + 3)
        lanes = [(a, y - 1, True), (b, y - 1, True), (m, y - 1, False), (d, z - 1, True)]
    if end[1] + 1 < N - 1:
        f.put(BELT, end[0], end[1], 2)
        end = (end[0], end[1] + 1)
    f.put(PRODUCT, end[0], end[1], 2)
    return f, lanes


def joined(f, m, y, c, z):
    """From under the assembler in column m (cell y) to beside column c at row z, above y."""
    s = 1 if c > m else -1
    f.put(CORNER, m, y, 1 if s > 0 else 2)
    turn = c - 2 * s
    for x in range(m + s, turn, s):
        f.put(BELT, x, y, 1 if s > 0 else 3)
    if turn == m:
        raise Clash
    f.put(CORNER, turn, y, 2 if s > 0 else 1)
    for r in range(z + 1, y):
        f.put(BELT, turn, r, 2)
    f.put(CORNER, turn, z, 0 if s > 0 else 3)
    f.put(BELT, c - s, z, 1 if s > 0 else 3)
    f.through = abs(turn - m) + 1 + (y - z - 1) + 2


def meets(floor, sources, groups):
    """Whether the materials arrive together, as the game checks."""
    ways = [floor.walk(*floor.parts[s][1:3]) for s in sources]
    if any(w is None for w in ways):
        return False
    for group in groups:
        # The assembler a group meets in: the first its ways share.
        common = [n for n, _, _ in ways[group[0]] if floor.parts[n][0] in (11, 12) and
                  all(n in [q for q, _, _ in ways[g]] for g in group)]
        if not common:
            return False
        times = {next(t for q, t, _ in ways[g] if q == common[0]) for g in group}
        if len(times) != 1:
            return False
    return True


def cords(floor):
    """Power to every machine: [[port, (x, y)...]], or None."""
    wants = []
    for n, (i, x, y, d) in enumerate(floor.parts):
        size, pts = PARTS[i][0], PARTS[i][3]
        if pts:
            wants.append((n, [rotate((size[0] * F, size[1] * F), (x * F, y * F), p, d) for p in pts]))
    starts = {p: k for k, p in enumerate(PORTS)}
    ends = {p[:2] for p in PORTS}
    behind = {(p[0] - DX[p[2]], p[1] - DY[p[2]]) for p in PORTS}

    def route(points, used, taken):
        """The shortest way from a point back to a free port."""
        best = None
        for px, py, pd in points:
            first = (px - DX[pd], py - DY[pd])
            if not free((px, py), used) or not (free(first, used) or first in ends):
                continue
            seen, queue = {(px, py): None, first: (px, py)}, deque([first])
            while queue:
                c = queue.popleft()
                if c in ends:
                    k = next(k for k, p in enumerate(PORTS) if p[:2] == c)
                    back = seen[c]
                    if k not in taken and back != (c[0] - DX[PORTS[k][2]], c[1] - DY[PORTS[k][2]]):
                        way = [c]
                        while seen[way[-1]] is not None:
                            way.append(seen[way[-1]])
                        if len(way) <= CORD_POINTS and (best is None or len(way) < len(best[1])):
                            best = (k, way)
                        break
                    continue
                for a in range(4):
                    q = (c[0] + DX[a], c[1] + DY[a])
                    if q not in seen and (free(q, used) or (q in ends and q not in used)):
                        seen[q] = c
                        queue.append(q)
        return best

    def free(c, used):
        return 0 <= c[0] < N * F and 0 <= c[1] < N * F and c not in floor.fine and c not in used and \
            c not in behind and c not in ends

    order = list(range(len(wants)))
    for _ in range(25):
        used, taken, out = set(), set(), {}
        failed = None
        for w in order:
            got = route(wants[w][1], used, taken)
            if got is None:
                failed = w
                break
            k, way = got
            taken.add(k)
            used.update(way)
            out[k] = way
        if failed is None:
            total = sum(map(len, out.values())) + (CORDS - len(out))
            return out if total <= CORD_TOTAL else None
        order.remove(failed)
        order.insert(0, failed)
    return None


def solve(kind, needs):
    groups = {0: [(0, 1)], 1: [(0, 1, 2)], 2: [(0, 1), (0, 2)], 3: [(0, 1), (2, 3), (0, 2)], 4: [(0, 1, 2), (0, 3)]}[kind]
    # Which material takes which lane: any within the ones that meet first.
    if kind in (0, 2):
        orders = [p + tuple(range(2, len(needs))) for p in itertools.permutations(range(2))]
    elif kind in (1, 4):
        orders = [p + tuple(range(3, len(needs))) for p in itertools.permutations(range(3))]
    else:
        orders = [p + q for p in itertools.permutations(range(2)) for q in itertools.permutations(range(2, 4))]
    shifts = {0: [(0, 2), (1, 2)], 1: [(0, 5), (0, 4), (1, 4), (0, 3), (1, 3), (2, 3)],
              2: [(v, s) for v in (0, 1, 2) for s in (3, 2)], 3: [(0, 2), (1, 2), (2, 2)],
              4: [(v, 3) for v in (0, 1, 2)]}[kind]
    for variant in shifts:
        for order in orders:
            try:
                base, lanes = skeleton(kind, variant)
            except Clash:
                continue
            speed = {'M': 3, 'B': 4, 'C': 3, 'D': 2, 'E': 0}
            side = {0: [variant[1]] * 2, 1: [variant[1]] * 2 + [0], 2: [variant[1]] * 2, 3: [2] * 4,
                    4: [variant[1]] * 2 + [0]}[kind]
            # The lanes of the first meeting as long as their times agree.
            for time in range(20, 2, -1):
                rows = [time - speed[needs[order[k]]] - side[k] for k in range(len(side))]
                if min(rows) < 1 or max(rows) > 12:
                    continue
                for more in ([()] if len(side) == len(lanes) else [(n,) for n in range(12, 0, -1)]):
                    yield from attempt(kind, variant, needs, order, rows + list(more), groups, lanes, time)


def attempt(kind, variant, needs, order, rows, groups, lanes, time):
    last = len(lanes) - 1
    snakes = [None]
    if kind in (2, 4):
        # How long the last lane must be, to wait for the others: what its column lacks, beside it.
        kept = skeleton(kind, variant)[0].through + (7 if kind == 2 else 8) + time
        short = kept - (rows[last] + {'M': 3, 'B': 4, 'C': 3, 'D': 2, 'E': 0}[needs[order[last]]] + 3)
        over = 2 if needs[order[last]] == 'D' else 3
        if short != 0 and not over < short < 16:
            return
        snakes = [short - over if short else None]
    for snake in snakes:
        try:
            f, _ = skeleton(kind, variant)
            sources, cooled = [None] * len(lanes), []
            for k, (x, bottom, corner) in enumerate(lanes):
                src, c = lane(f, needs[order[k]], x, bottom, rows[k], corner, snake if k == last and snake else None)
                sources[order[k]] = src
                if c:
                    cooled.append(c)
            if not meets(f, sources, groups):
                continue
            # A cooler beside each cooled cell, facing it.
            for x, y in cooled:
                for d in (1, 3, 0, 2):
                    try:
                        f.put(COOLER, x - DX[d], y - DY[d], d)
                        break
                    except Clash:
                        f.count[COOLER] -= 0
                else:
                    raise Clash
        except Clash:
            continue
        yield f, sources


def put_safe(self, i, x, y, d=0, _put=Floor.put):
    """put, leaving the floor as it was when it clashes."""
    keep = dict(self.cell), dict(self.fine), dict(self.count)
    try:
        return _put(self, i, x, y, d)
    except Clash:
        self.cell, self.fine, self.count = keep
        raise


Floor.put = put_safe


def show(f, out):
    g = [['  . '] * N for _ in range(N)]
    for (x, y), n in f.cell.items():
        g[y][x] = '%3d ' % f.parts[n][0]
    return '\n'.join(''.join(r) for r in g) + '\ncords %d, points %d' % (len(out), sum(map(len, out.values())))


def emit(done, path):
    """The layouts as the C++ side reads them: bytes, see there."""
    out = ['// Made by tools/factory/make_layouts.py: do not edit.', '// clang-format off']
    data, index = [], []
    for (kind, needs), (f, sources, wires) in sorted(done.items()):
        at = len(data)
        data.append(len(f.parts))
        for i, x, y, d in f.parts:
            data += [x, y, i << 2 | d]
        for s in sources:
            data += f.parts[s][1:3]
        data.append(len(wires))
        for port, way in sorted(wires.items()):
            # The corners of its way and its end: the game takes it a cell at a time.
            turns = [p for k, p in enumerate(way) if k and (k == len(way) - 1 or
                     (way[k][0] - way[k - 1][0], way[k][1] - way[k - 1][1]) !=
                     (way[k + 1][0] - way[k][0], way[k + 1][1] - way[k][1]))]
            data += [port, len(turns)]
            for p in turns:
                data += p
        index.append('    {%d, "%s", %du},' % (kind, needs, at))
    out.append('constexpr Layout kLayouts[] = {')
    out += index + ['};', 'constexpr uint8_t kLayoutData[] = {']
    for k in range(0, len(data), 24):
        out.append('    ' + ', '.join(map(str, data[k:k + 24])) + ',')
    out += ['};', '// clang-format on', '']
    open(path, 'w', newline='\n').write('\n'.join(out))
    print(len(done), 'layouts,', len(data), 'bytes ->', path)


def main():
    done = {}
    for plan, kind, needs in PLANS:
        if (kind, needs) not in done:
            tried = 0
            for f, sources in solve(kind, needs):
                tried += 1
                out = cords(f)
                if out:
                    done[kind, needs] = (f, sources, out)
                    break
                if tried > 60:
                    break
        got = done.get((kind, needs))
        print(plan, kind, needs, 'no layout (%d tried)' % tried if not got else 'ok', flush=True)
        if got and '--show' in sys.argv:
            print(show(got[0], got[2]))
    if None in (done.get((k, n)) for _, k, n in PLANS):
        sys.exit('some plan has no layout')
    emit(done, 'src/factory_layouts.inc')


if __name__ == '__main__':
    main()
