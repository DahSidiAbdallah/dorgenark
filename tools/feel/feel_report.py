"""Movement feel, measured: speed curves and numbers from a game run's [move] lines.

A run with RG_MOVE_PROBE=1 and the course in course.txt (tools/feel/run_course.ps1)
logs the leader every frame: host time, pad buttons and left stick, position, facing
and motion. This reads that log and measures each stick push and jump of the course
against target ranges for a modern third-person action game, and draws the speed and
height over time, the original game's run and ours on the same axes.

usage: python tools/feel/feel_report.py <err.log> [<err.log of the original>] [-o out.png]
"""
import math
import re
import sys

LINE = re.compile(
    r'\[move\] t (?P<t>[\d.]+) btn (?P<btn>[0-9A-F]{4}) lx (?P<lx>\d+) ly (?P<ly>\d+) \| \d+ stick \S+ \S+ '
    r'yaw (?P<yaw>\S+) pos (?P<x>\S+) (?P<y>\S+) (?P<z>\S+) speed (?P<speed>\S+) motion (?P<motion>\S*)')
CIRCLE = 1 << 5  # active low; printed as pad byte 2 then byte 3, Circle is byte 3 bit 5

# Target ranges (seconds, metres, metres a second). Sources of the shape: what players
# call "responsive" in today's third-person action games (quick start, quick stop, no
# slide, turns that arc but finish fast, jumps that rise fast and fall a bit faster).
TARGETS = {
    'start_latency': (0.0, 0.067, 's from stick to first movement (≤4 frames)'),
    'accel_time': (0.08, 0.25, 's from 10% to 90% of top speed'),
    'stop_time': (0.05, 0.20, 's from release to under 10% speed'),
    'stop_slide': (0.0, 0.35, 'm slid after release'),
    'speed_jitter': (0.0, 0.04, 'typical share the run speed strays from its usual value'),
    'turn180_time': (0.10, 0.30, 's to face the other way'),
    'jump_latency': (0.0, 0.067, 's from button to leaving the ground'),
    'jump_airtime': (0.45, 0.90, 's in the air'),
    'fall_rise_ratio': (1.0, 1.8, 'rise time over fall time (fall faster or equal)'),
    'apex_hang': (0.0, 0.25, 's within 2 cm of the top (a true arc spends some)'),
    'flat_top': (0.0, 0.05, 's dead still in the air (the old jump froze at the top)'),
    'rise_ease': (0.0, 0.5, 'rise speed near the top over rise speed at take-off (an arc slows)'),
}
FRAME = 1.0 / 60.0  # the probe logs once a game frame

UNITS_PER_METRE = 100.0  # the game's world unit is a centimetre


def load(path):
    rows = []
    for raw in open(path, encoding='utf-8', errors='replace'):
        m = LINE.search(raw)
        if not m:
            continue
        d = m.groupdict()
        rows.append({
            't': float(d['t']), 'btn': int(d['btn'], 16), 'lx': int(d['lx']), 'ly': int(d['ly']),
            'yaw': float(d['yaw']), 'x': float(d['x']) / UNITS_PER_METRE, 'y': float(d['y']) / UNITS_PER_METRE,
            'z': float(d['z']) / UNITS_PER_METRE, 'speed': float(d['speed']), 'motion': d['motion'],
        })
    # Time in game frames (the probe logs once a frame): the host's clock also counts
    # frames the logging itself made late.
    for i, r in enumerate(rows):
        r['host_t'] = r['t']
        r['t'] = i * FRAME
    # Horizontal speed from position over 2 game frames (frame steps, not the host's
    # clock, whose own wobble would read as speed wobble).
    for i, r in enumerate(rows):
        j = max(0, i - 2)
        dt = (i - j) * FRAME
        r['v'] = math.hypot(r['x'] - rows[j]['x'], r['z'] - rows[j]['z']) / dt if dt > 0 else 0.0
        r['stick'] = math.hypot(r['lx'] - 128, r['ly'] - 128) > 40
        r['jump'] = not (r['btn'] & CIRCLE)
    return rows


def segments(rows):
    """Stick pushes: (start index, end index) of each run of frames with the stick held."""
    out, start = [], None
    for i, r in enumerate(rows):
        if r['stick'] and start is None:
            start = i
        elif not r['stick'] and start is not None:
            out.append((start, i))
            start = None
    return out


def first(rows, i0, test, limit=120):
    for i in range(i0, min(len(rows), i0 + limit)):
        if test(rows[i]):
            return i
    return None


def measure(rows):
    found = {k: [] for k in TARGETS}
    for s, e in segments(rows):
        if e - s < 20:
            continue
        top = sorted(r['v'] for r in rows[s:e])[int((e - s) * 0.8)]
        if top < 0.5:
            continue
        moved = first(rows, s, lambda r: r['v'] > 0.05 * top)
        lo = first(rows, s, lambda r: r['v'] >= 0.1 * top)
        hi = first(rows, s, lambda r: r['v'] >= 0.9 * top)
        if moved is not None:
            found['start_latency'].append(rows[moved]['t'] - rows[s]['t'])
        if lo is not None and hi is not None:
            found['accel_time'].append(rows[hi]['t'] - rows[lo]['t'])
        steady = [r['v'] for r in rows[s:e] if hi is not None and r['t'] > rows[hi]['t'] + 0.15]
        if len(steady) > 10:
            # Typical frame-to-frame departure from the usual speed (a turn or a
            # landing that slows the run is not wobble).
            steady.sort()
            mid = steady[len(steady) // 2]
            dev = sorted(abs(v - mid) for v in steady)
            found['speed_jitter'].append(dev[len(dev) // 2] / mid)
        stop = first(rows, e, lambda r: r['v'] < 0.1 * top)
        if stop is not None:
            found['stop_time'].append(rows[stop]['t'] - rows[e]['t'])
            rest = first(rows, e, lambda r: r['v'] < 0.02, 90) or stop
            found['stop_slide'].append(math.hypot(rows[rest]['x'] - rows[e]['x'], rows[rest]['z'] - rows[e]['z']))
        # A push the other way from the last one: the turn round.
        if s > 30:
            prev = rows[s - 1]
            before = next((rows[k] for k in range(s - 1, max(0, s - 200), -1) if rows[k]['stick']), None)
            if before and (before['ly'] - 128) * (rows[s]['ly'] - 128) < 0:
                y0 = rows[s]['yaw']
                turned = first(rows, s, lambda r: abs(math.remainder(r['yaw'] - y0, math.tau)) > 0.9 * math.pi)
                if turned is not None:
                    found['turn180_time'].append(rows[turned]['t'] - rows[s]['t'])
    # Jumps: the button pressed, then the height.
    i = 0
    while i < len(rows):
        if rows[i]['jump'] and (i == 0 or not rows[i - 1]['jump']):
            ground = rows[i]['y']
            up = first(rows, i, lambda r: r['y'] > ground + 0.03, 30)
            if up is not None:
                found['jump_latency'].append(rows[up]['t'] - rows[i]['t'])
                apex = max(range(up, min(len(rows), up + 120)), key=lambda k: rows[k]['y'])
                land = first(rows, apex, lambda r: r['y'] <= ground + 0.03, 120)
                if land is not None:
                    top = rows[apex]['y']
                    found['jump_airtime'].append(rows[land]['t'] - rows[up]['t'])
                    near = [k for k in range(up, land) if rows[k]['y'] >= top - 0.02]
                    hang0, hang1 = near[0], near[-1]
                    found['apex_hang'].append((hang1 - hang0) * FRAME)
                    still = sum(1 for k in range(up, land - 1) if abs(rows[k + 1]['y'] - rows[k]['y']) < 0.001)
                    found['flat_top'].append(still * FRAME)
                    rise = (hang0 - up) * FRAME
                    fall = (land - hang1) * FRAME
                    if fall > 0:
                        found['fall_rise_ratio'].append(rise / fall)
                    if hang0 - up >= 4:
                        q = max(1, (hang0 - up) // 4)
                        v_start = (rows[up + q]['y'] - rows[up]['y']) / q
                        v_end = (rows[hang0]['y'] - rows[hang0 - q]['y']) / q
                        if v_start > 0:
                            found['rise_ease'].append(v_end / v_start)
                    found.setdefault('jump_height', []).append(top - ground)
            i += 10
        i += 1
    return found


def verdict(name, values):
    if name not in TARGETS or not values:
        return ''
    lo, hi, _ = TARGETS[name]
    mean = sum(values) / len(values)
    return 'ok' if lo <= mean <= hi else ('too low' if mean < lo else 'too high')


def report(label, found):
    print(f'== {label}')
    for name in list(TARGETS) + ['jump_height']:
        values = found.get(name, [])
        if not values:
            print(f'  {name:16s} -')
            continue
        mean = sum(values) / len(values)
        band = TARGETS.get(name)
        target = f'target {band[0]:.2f}-{band[1]:.2f}' if band else ''
        print(f'  {name:16s} {mean:6.3f}  ({len(values)}x)  {target:18s} {verdict(name, values)}')


def takeoffs(rows):
    """Index of each jump's first frame off the ground."""
    out, i = [], 0
    while i < len(rows):
        if rows[i]['jump'] and (i == 0 or not rows[i - 1]['jump']):
            ground = rows[i]['y']
            up = first(rows, i, lambda r: r['y'] > ground + 0.03, 30)
            if up is not None:
                out.append((up - 1, ground))
            i += 10
        i += 1
    return out


def plot(runs, out):
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    fig = plt.figure(figsize=(11, 8))
    grid = fig.add_gridspec(3, 2)
    a = fig.add_subplot(grid[0, :])
    b = fig.add_subplot(grid[1, :], sharex=a)
    c = fig.add_subplot(grid[2, 0])
    d = fig.add_subplot(grid[2, 1])
    for label, rows, colour in runs:
        t0 = rows[0]['t']
        a.plot([r['t'] - t0 for r in rows], [r['v'] for r in rows], label=label, color=colour, lw=1.4)
        b.plot([r['t'] - t0 for r in rows], [r['y'] - rows[0]['y'] for r in rows], color=colour, lw=1.4)
        # The first jump, from take-off: height, and the start of the first long push: speed.
        jumps = takeoffs(rows)
        if jumps:
            k, ground = jumps[0]
            span = rows[k:k + 70]
            c.plot([(i) * FRAME for i in range(len(span))], [(r['y'] - ground) * 100 for r in span], color=colour,
                   lw=1.8, marker='.', ms=3, label=label)
        pushes = [(s0, e0) for s0, e0 in segments(rows) if e0 - s0 >= 40]
        if len(pushes) > 2:
            s0, e0 = pushes[2]
            span = rows[s0 - 5:e0 + 25]
            d.plot([(i - 5) * FRAME for i in range(len(span))], [r['v'] for r in span], color=colour, lw=1.8,
                   marker='.', ms=3, label=label)
            d.axvline((e0 - s0) * FRAME, color='#888', lw=0.8, ls='--')
    held = runs[-1][1]
    t0 = held[0]['t']
    for s0, e0 in segments(held):
        a.axvspan(held[s0]['t'] - t0, held[e0 - 1]['t'] - t0, color='#8888', alpha=0.15, lw=0)
    a.set_ylabel('speed (m/s)')
    b.set_ylabel('height (m)')
    b.set_xlabel('seconds (grey: stick held)')
    c.set_title('a standing jump, from take-off', fontsize=10)
    c.set_xlabel('seconds')
    c.set_ylabel('height (game units)')
    d.set_title('a start and a stop (dashed: stick let go)', fontsize=10)
    d.set_xlabel('seconds from the push')
    d.set_ylabel('speed (m/s)')
    a.legend(loc='upper right')
    for ax in (a, b, c, d):
        ax.grid(alpha=0.3)
        ax.spines[['top', 'right']].set_visible(False)
    fig.tight_layout()
    fig.savefig(out, dpi=110)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('-o')]
    out = next((sys.argv[i + 1] for i, a in enumerate(sys.argv) if a == '-o'), 'feel.png')
    args = [a for a in args if a != out]
    runs = []
    names = ['ours', 'original'] if len(args) > 1 else ['run']
    colours = ['#d9480f', '#495057']
    for path, label, colour in zip(args, names, colours):
        rows = load(path)
        if not rows:
            print(f'{path}: no [move] lines')
            continue
        report(label, measure(rows))
        runs.append((label, rows, colour))
    if runs:
        plot(list(reversed(runs)), out)
        print(f'chart: {out}')


if __name__ == '__main__':
    main()
