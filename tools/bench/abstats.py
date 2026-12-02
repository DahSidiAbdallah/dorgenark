"""Summary of perfrun.ps1 runs: mean and lowest fps in the game (intervals with
more than 30k draws, the first two dropped), VIF1/GIF/backend busy, the
longest frame, and the GPU load from gpu.txt.

    python tools/bench/abstats.py C:/RGRecomp/test-shots/NAME [...]
"""
import os
import re
import statistics as st
import sys


def load(path):
    lines = open(path, encoding='utf-8', errors='replace').read().split('\n')
    rows = []
    for i, line in enumerate(lines):
        m = re.match(r'\[gfx\] ([\d.]+) fps \(backend (\d+)%.*draws=(\d+)', line)
        if not m:
            continue
        v = re.search(r'vif1 busy=(\d+)% gif busy=(\d+)%', lines[i - 1])
        lf = re.search(r'longest frame ([\d.]+)', ' '.join(lines[i + 1:i + 5]))
        rows.append(dict(fps=float(m.group(1)), be=int(m.group(2)), draws=int(m.group(3)),
                         vif=int(v.group(1)) if v else 0, gif=int(v.group(2)) if v else 0,
                         lf=float(lf.group(1)) if lf else 0.0))
    return [r for r in rows if r['draws'] > 30000][2:]


for d in sys.argv[1:]:
    g = load(os.path.join(d, 'err.log'))
    if not g:
        print(d, 'no in-game intervals')
        continue
    gpu = ''
    gp = os.path.join(d, 'gpu.txt')
    if os.path.exists(gp):
        u = [int(x.split(',')[0].strip().rstrip(' %')) for x in open(gp) if '%' in x]
        if u:
            gpu = ' gpu %.0f%%' % st.mean(u)
    f = [r['fps'] for r in g]
    print('%-14s n=%2d fps mean %5.1f min %5.1f | vif %3.0f%% gif %3.0f%% be %3.0f%% | longest frame avg %5.1f max %5.1f%s' % (
        os.path.basename(d.rstrip('/\\')), len(g), st.mean(f), min(f), st.mean(r['vif'] for r in g),
        st.mean(r['gif'] for r in g), st.mean(r['be'] for r in g), st.mean(r['lf'] for r in g),
        max(r['lf'] for r in g), gpu))
