"""Reads a run's [cam] lines (RG_CAMERA_PROBE=1): the camera's direction, tilt and distance,
where the leader stands in the view, and the stick's turn, a line every N steps.
usage: camera_report.py err.log [every, default 12] [from line] [to line]"""
import math
import re
import sys

rows = []
for line in open(sys.argv[1], errors='replace'):
    if line.startswith('[cam]'):
        v = [float(x) for x in re.findall(r'-?\d+\.?\d*(?:e-?\d+)?', line)]
        if len(v) == 14:
            rows.append(v)
every = int(sys.argv[2]) if len(sys.argv) > 2 else 12
first = int(sys.argv[3]) if len(sys.argv) > 3 else 0
last = int(sys.argv[4]) if len(sys.argv) > 4 else len(rows)
print(f'{len(rows)} steps\n step    ms  yaw   dyaw  tilt  dist  eye over feet  aim over feet  head  speed  turn      tilt in  pull')
before = None
for i in range(first, min(last, len(rows)), every):
    t, ax, ay, az, ex, ey, ez, x, y, z, tx, ty, pull, height = rows[i]
    flat = math.hypot(ax - ex, az - ez)
    yaw = math.degrees(math.atan2(ax - ex, az - ez))
    tilt = math.degrees(math.atan2(ay - ey, flat))
    # The leader's head (34 above the feet) in the view, degrees above its middle.
    head = math.degrees(math.atan2(y + 34 - ey, math.hypot(x - ex, z - ez))) - tilt
    dyaw = speed = 0.0
    if before:
        dyaw = (yaw - before[0] + 180) % 360 - 180
        speed = math.hypot(x - before[1], z - before[2]) / every
    before = (yaw, x, z)
    dist = math.dist((ax, ay, az), (ex, ey, ez))
    print(f'{i:5} {t - rows[0][0]:6.0f} {yaw:6.1f} {dyaw:6.1f} {tilt:5.1f} {dist:5.0f} {ey - y:8.1f} {ay - y:13.1f} {head:10.1f} {speed:6.2f} {tx:8.4f} {ty:8.3f} {pull:6.1f}')
