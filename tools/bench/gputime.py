"""GPU time from DQ8_GFX_GPU_TIMES=1 logs: the average "ms of GPU per second"
over the blocks from --skip on (1000 = the GPU never idle), and the labels
that cost most. Several logs side by side for before/after.

    python tools/bench/gputime.py LOG [LOG...] [--skip 12] [--top 12]
"""
import argparse
import collections
import re

ap = argparse.ArgumentParser()
ap.add_argument('logs', nargs='+')
ap.add_argument('--skip', type=int, default=12)
ap.add_argument('--top', type=int, default=12)
args = ap.parse_args()
for path in args.logs:
    blocks, cur = [], None
    for line in open(path, encoding='utf-8', errors='replace'):
        m = re.match(r'\[gputime\] ([\d.]+) ms of GPU per second', line)
        if m:
            cur = {'total': float(m.group(1)), 'labels': []}
            blocks.append(cur)
            continue
        m = re.match(r'\[gputime\]\s+([\d.]+)\s+([\d.]+)\s+(.*)', line)
        if m and cur is not None:
            cur['labels'].append((float(m.group(1)), m.group(3).strip()))
    use = blocks[args.skip:]
    if not use:
        print(path, ': no blocks')
        continue
    agg = collections.Counter()
    for b in use:
        for ms, label in b['labels']:
            agg[label] += ms / len(use)
    print('== %s: %d blocks, GPU %.0f ms/s' % (path, len(use), sum(b['total'] for b in use) / len(use)))
    for label, ms in agg.most_common(args.top):
        print('   %6.1f  %s' % (ms, label))
