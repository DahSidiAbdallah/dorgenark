"""Each jump of a feel run: speed through the take-off, time in the air, reach.  python jumps.py <err.log>"""
import math
import sys

import feel_report as f

rows = f.load(sys.argv[1])
for k, ground in f.takeoffs(rows):
    land = f.first(rows, k + 5, lambda r: r['y'] <= ground + 0.03, 120)
    if land:
        reach = math.hypot(rows[land]['x'] - rows[k]['x'], rows[land]['z'] - rows[k]['z'])
        print(k, ' '.join(f"{r['v']:.2f}" for r in rows[k - 6:k + 10]), 'air', land - k, 'reach', round(reach, 3))
