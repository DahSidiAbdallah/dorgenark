"""What the leader did in a battle run, one stretch a line.  python battle_trace.py <err.log>"""
import sys

import battle_report as b

rows = b.load(sys.argv[1])
prev, start, out = None, 0, []
for i, r in enumerate(rows + [None]):
    key = None if r is None else (f"{r['btn']:04X}".replace('FFFF', '-'), r['lx'], r['ly'], r['pose'], r['lock'])
    if key != prev:
        if prev and i - start >= 2:
            out.append(f"{start}+{i - start} {prev[0]} {prev[1]},{prev[2]} {prev[3]} L{prev[4]} "
                       f"v{max(q['v'] for q in rows[start:i]):.1f}")
        prev, start = key, i
print(' ; '.join(out))
