"""Battle feel, measured from battle.ps1 runs.  python battle_report.py <label=err.log> ...

Frames (60 a second) from the press: strafing left then right while locked on (to moving,
to the strafe's own pose, to full speed), one blow (to the swing, to its hit, to walking
off), the five-blow string (to its last blow, and to walking off after it). A stretch where
the leader is struck, the lock is gone or the battle is won is left out.
"""
import math
import re
import sys

MOVE = re.compile(r'btn (\w{4}) lx (\d+) ly (\d+) \| \d+ stick \S+ \S+ yaw (\S+) pos (\S+) (\S+) (\S+) speed \S+ '
                  r'motion (\S*) (\S+) mode (\d) lock (-?\d+)')
PLAY = re.compile(r'\[motion\] ra \w+ (\S*) blend (\S+)')


def load(path):
    rows, last, asked = [], None, []
    for line in open(path, 'rb').read().decode('shift_jis', 'replace').split('\n'):
        p = PLAY.search(line)
        if p:
            asked.append(p[1])
        m = MOVE.search(line)
        if not m:
            continue
        x, z = float(m[5]), float(m[7])
        rows.append(dict(btn=int(m[1], 16), lx=int(m[2]), ly=int(m[3]), x=x, z=z, yaw=float(m[4]), pose=m[8], at=float(m[9]),
                         battle=m[10] == '7', lock=int(m[11]), asked=asked,
                         v=math.hypot(x - last[0], z - last[1]) if last else 0.0))
        last, asked = (x, z), []
    return [r for r in rows if r['battle']]


def after(rows, i, test, most=140):
    return next((k - i for k in range(i, min(len(rows), i + most)) if test(rows[k])), None)


def struck(rows, a, b):
    return any('ダメ' in r['pose'] or '勝' in r['pose'] or '吹' in r['pose'] or any('ダメ' in q or '吹' in q for q in r['asked'])
               for r in rows[a:b])


def measure(rows):
    out = {}

    def add(name, value):
        if value is not None:
            out.setdefault(name, []).append(value)
    cross = [i for i in range(1, len(rows)) if not rows[i]['btn'] & 0x40 and rows[i - 1]['btn'] & 0x40]
    side = [i for i in range(1, len(rows)) if abs(rows[i]['lx'] - 128) > 100 and rows[i]['lx'] != rows[i - 1]['lx']]
    for i in side:
        if rows[i]['lock'] < 0 or struck(rows, i, i + 45) or any(0 < i - c < 130 for c in cross):
            continue
        kind = 'strafe ' if rows[i - 1]['lx'] == 128 else 'reverse '
        pose = 'ステ左' if rows[i]['lx'] < 128 else 'ステ右'
        top = sorted(r['v'] for r in rows[i:i + 45])[-6]
        turned = i
        if kind == 'reverse ':
            turned = i + (after(rows, i, lambda r: r['v'] < 0.3 * top, 30) or 0)
        add(kind + 'to moving', turned - i + (after(rows, turned, lambda r: r['v'] > 0.3 * top) or 0))
        add(kind + 'to its pose', after(rows, i, lambda r: pose in r['pose'], 49))
        add(kind + 'to full speed', turned - i + (after(rows, turned, lambda r: r['v'] > 0.9 * top) or 0))
        add('strafe top speed', round(top, 2))
        if kind == 'strafe ' and rows[i + 45]['lock'] >= 0:
            # How far off a true circle: the way moved against the way faced, 90 is a circle.
            a, b = rows[i + 20], rows[i + 45]
            way = math.atan2(b['x'] - a['x'], b['z'] - a['z'])
            off = abs((way - (a['yaw'] + b['yaw']) / 2 + math.pi) % (2 * math.pi) - math.pi)
            add('strafe angle to the enemy', math.degrees(off))
    for n, i in enumerate(cross):
        if n and i - cross[n - 1] < 40:
            continue
        string = [i]
        for c in cross[n + 1:]:
            if c - string[-1] >= 40:
                break
            string.append(c)
        free = next((k for k in range(string[-1], min(len(rows), i + 400)) if rows[k]['lx'] < 100), None)
        if free is None or struck(rows, i, free + 60):
            continue
        add('blow to swing', after(rows, i, lambda r: any('攻撃' in q for q in r['asked'])))
        if len(string) == 1:
            add('blow to hit', after(rows, i, lambda r: '連続攻撃1' in r['pose'] and r['at'] >= 0.18))
        else:
            add('string to its last blow', after(rows, i, lambda r: '連続攻撃5' in r['pose']))
        off = after(rows, free, lambda r: '走' in r['pose'] or 'ステ左' in r['pose'], 200)
        if off is not None:
            add('blow to walking off' if len(string) == 1 else 'string to walking off', free + off - i)
    return out


def main():
    runs = [(a.split('=', 1)[0], measure(load(a.split('=', 1)[1]))) for a in sys.argv[1:]]
    names = list(dict.fromkeys(n for _, r in runs for n in r))
    print(f"{'':24s}" + ''.join(f'{label:>18s}' for label, _ in runs))
    for n in names:
        print(f'{n:24s}' + ''.join(
            f"{(f'{sum(r[n]) / len(r[n]):.1f} ({len(r[n])}x)' if n in r else '-'):>18s}" for _, r in runs))


if __name__ == '__main__':
    main()
