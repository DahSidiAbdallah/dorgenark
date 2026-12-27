#!/usr/bin/env python3
"""What blinks in frames taken right after each other.

    flicker.py run.raw                         one burst
    flicker.py on=a.raw,b.raw off=c.raw,d.raw  a thing on against off, several bursts each
    flicker.py --parts on@510,off@530,on@550 run.raw
                                               one burst in which a thing went on and off as the
                                               camera turned, at these frames of the game
    flicker.py --selftest                      made-up pictures with a known answer

A burst is the script command "burst 60 NAME" (thirdparty/dq8-gfx/src/ui/ui_script.cpp), which
writes Burst_NAME.raw beside the screenshots. The frames before and after are moved to where the
picture is now, so what only moves counts for nothing. A pixel blinks when it is brighter, or
darker, than both: "fast" against the next frames, "slow" against those three away, which finds
a blink that lasts up to five frames. Fire, water and sparkles blink by themselves: judge by on
against off, never by one number, and best by --parts: each part against the ones beside it, which
show nearly the same view. Needs numpy and opencv-python. The pictures it writes with
--out are of the game: never for git.
"""
import argparse
import concurrent.futures
import os
import sys
import time

import cv2
import numpy as np

SETTLE = 3  # frames of the game after a turn from on to off that are not judged
SEEN, STRONG = 12.0, 30.0  # of 255, after a little softening
CELL = 60  # pixels, for the worst places
# Frames are judged side by side, on a third of the processor: somebody may be using the computer.
WORKERS = max(1, min(8, (os.cpu_count() or 3) // 3))
cv2.setNumThreads(1)


def read(path):
    """The frames and their numbers in the game."""
    with open(path, "rb") as f:
        width, height, count = map(int, f.readline().split())
        when = [w.split(":") for w in f.readline().decode().split()]
        frames = np.frombuffer(f.read(), np.uint8)
    size = width * height * 3
    if len(when) != count or frames.size != size * count:
        raise SystemExit(f"{path}: not a whole burst")
    return frames.reshape(count, height, width, 3), [int(a) for a, _ in when], [float(b) for _, b in when]


def distinct(frames, numbers):
    """Without the frames shown twice, and the longest gap between two in the game's count."""
    keep = [0] if len(frames) else []
    for i in range(1, len(frames)):
        if not np.array_equal(frames[i], frames[keep[-1]]):
            keep.append(i)
    gaps = [numbers[b] - numbers[a] for a, b in zip(keep, keep[1:])]
    return keep, max(gaps, default=0)


class Watch:
    def __init__(self, frames):
        self.height, self.width = frames[0].shape[:2]
        with concurrent.futures.ThreadPoolExecutor(WORKERS) as pool:
            grey = list(pool.map(lambda f: cv2.cvtColor(f, cv2.COLOR_RGB2GRAY), frames))
            # Softened a hair: moving a picture by part of a pixel softens it too, and must not count.
            self.soft = list(pool.map(lambda g: cv2.GaussianBlur(g.astype(np.float32), (0, 0), 0.8), grey))
            self.small = list(pool.map(lambda g: cv2.resize(g, None, fx=0.5, fy=0.5, interpolation=cv2.INTER_AREA), grey))
        self.x, self.y = np.meshgrid(np.arange(self.width, dtype=np.float32), np.arange(self.height, dtype=np.float32))

    def way(self, i, other):
        """Where each patch of 16 pixels of frame i is in the other: a patch, so a single blade
        that comes and goes is not taken for one that moved."""
        finder = cv2.DISOpticalFlow_create(cv2.DISOPTICAL_FLOW_PRESET_FAST)  # its own: not to be shared
        flow = finder.calc(self.small[i], self.small[other], None)
        h, w = flow.shape[:2]
        rough = cv2.resize(flow, (max(w // 8, 1), max(h // 8, 1)), interpolation=cv2.INTER_AREA)
        return np.dstack([cv2.medianBlur(rough[..., c].copy(), 5) for c in (0, 1)]) * 2.0

    def full(self, rough):
        return cv2.resize(rough, (self.width, self.height), interpolation=cv2.INTER_LINEAR)

    def blinks(self, i, step):
        """How much each pixel of frame i blinks (0 to 255), and where it could not be followed."""
        ways = [self.way(i, i - step), self.way(i, i + step)]
        # What goes one way before and another after was hidden, or is a guess: not judged. Nor
        # what comes from outside the picture.
        far = np.linalg.norm(ways[0], axis=2) + np.linalg.norm(ways[1], axis=2)
        lost = np.linalg.norm(ways[0] + ways[1], axis=2) > 2.0 * step + 0.25 * far
        h, w = lost.shape
        x = (np.arange(w) + 0.5) * self.width / w
        y = (np.arange(h) + 0.5)[:, None] * self.height / h
        apart = []
        for way, other in zip(ways, (i - step, i + step)):
            to = x + way[..., 0], y + way[..., 1]
            lost |= (to[0] < 8) | (to[1] < 8) | (to[0] > self.width - 9) | (to[1] > self.height - 9)
            moved = cv2.remap(self.soft[other], cv2.add(self.x, self.full(way[..., 0])), cv2.add(self.y, self.full(way[..., 1])),
                              cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE)
            apart.append(cv2.subtract(self.soft[i], moved))
        # Brighter than both by the less of the two, or darker than both.
        both = cv2.max(cv2.min(apart[0], apart[1]), cv2.min(-apart[0], -apart[1]))
        # Nor what is right beside those, where a guess half right looks like a blink.
        lost = cv2.dilate(lost.astype(np.uint8), np.ones((5, 5), np.uint8))
        lost = cv2.resize(lost, (self.width, self.height), interpolation=cv2.INTER_NEAREST) != 0
        both[lost] = 0
        return both, lost


def measure(frames, most=0):
    """Shares of the picture, in percent, and a map of how often each place blinked."""
    watch = Watch(frames)
    out = {}
    heat = np.zeros((watch.height, watch.width), np.float32)
    worst = (0.0, 1)

    def one(i, step):
        much, gone = watch.blinks(i, step)
        seen = much > SEEN
        return i, seen, 100.0 * seen.mean(), 100.0 * (much > STRONG).mean(), gone.mean()

    for name, step in (("fast", 1), ("slow", 3)):
        shares, strong, lost = [], [], []
        middle = list(range(step, len(frames) - step))
        if most and len(middle) > most:
            middle = [middle[k] for k in np.linspace(0, len(middle) - 1, most).astype(int)]
        with concurrent.futures.ThreadPoolExecutor(WORKERS) as pool:
            for i, seen, much, very, gone in pool.map(one, middle, [step] * len(middle)):
                judged = max(1.0 - gone, 1e-3)
                shares.append(much / judged)
                strong.append(very / judged)
                lost.append(100.0 * gone)
                heat += seen.astype(np.float32) / (2.0 * len(middle))
                if name == "fast" and shares[-1] > worst[0]:
                    worst = (shares[-1], i)
        if not middle:
            raise SystemExit("too few different frames to judge")
        out[name], out[name + " strong"] = float(np.mean(shares)), float(np.mean(strong))
        # What there is at most times: a wall that comes between for a moment does not count.
        out[name + " usual"] = float(np.median(shares))
        out[name + " lost"] = float(np.mean(lost))
    out["worst"], out["worst frame"] = worst
    return out, heat


def places(heat, count=4):
    h, w = heat.shape[0] // CELL, heat.shape[1] // CELL
    cells = heat[:h * CELL, :w * CELL].reshape(h, CELL, w, CELL).mean((1, 3))
    best = np.argsort(-cells.ravel())[:count]
    return [(int(k % w) * CELL + CELL // 2, int(k // w) * CELL + CELL // 2, float(100 * cells.ravel()[k])) for k in best]


def pictures(frames, heat, result, out, name):
    """The map of the blinks over the picture, and the worst place in three frames in a row."""
    os.makedirs(out, exist_ok=True)
    i = result["worst frame"]
    grey = cv2.cvtColor(cv2.cvtColor(frames[i], cv2.COLOR_RGB2GRAY), cv2.COLOR_GRAY2BGR) // 2
    # Red where it blinks, full where one pixel in thirty does at any moment; the same for every burst.
    red = np.clip(cv2.GaussianBlur(heat, (0, 0), 7) * 30 * 255, 0, 255).astype(np.uint8)
    grey[..., 2] = np.maximum(grey[..., 2], red)
    cv2.imwrite(f"{out}/{name}-where.jpg", cv2.resize(grey, None, fx=0.5, fy=0.5, interpolation=cv2.INTER_AREA))
    x, y, _ = places(heat, 1)[0]
    x, y = np.clip(x - 80, 0, frames[0].shape[1] - 160), np.clip(y - 80, 0, frames[0].shape[0] - 160)
    row = np.hstack([cv2.resize(frames[k][y:y + 160, x:x + 160], None, fx=3, fy=3, interpolation=cv2.INTER_NEAREST)
                     for k in (i - 1, i, i + 1)])
    cv2.imwrite(f"{out}/{name}-worst.jpg", row[..., ::-1])


def judge(path, out, most):
    frames, numbers, times = read(path)
    keep, gap = distinct(frames, numbers)
    result, heat = measure([frames[k] for k in keep], most)
    name = os.path.splitext(os.path.basename(path))[0].removeprefix("Burst_")
    print("%-22s fast %.3f%% (strong %.3f%%)  slow %.3f%% (strong %.3f%%)  worst frame %.2f%%  not followed %.0f%%/%.0f%%"
          "  | %d frames, %d twice, longest gap %d, %.0f ms each" %
          (name, result["fast"], result["fast strong"], result["slow"], result["slow strong"], result["worst"],
           result["fast lost"], result["slow lost"], len(keep), len(frames) - len(keep), gap,
           (times[-1] - times[0]) / max(len(times) - 1, 1)))
    print("     most at " + "  ".join("%d,%d (%.1f%%)" % p for p in places(heat)), flush=True)
    if out:
        pictures([frames[k] for k in keep], heat, result, out, name)
    return result


def compare(groups):
    """The first group against the last: more than the bursts of one group differ among themselves?"""
    (a, first), (b, last) = groups[0], groups[-1]
    for key in ("fast", "fast strong", "slow", "slow strong"):
        x, y = [r[key] for r in first], [r[key] for r in last]
        # Apart in every burst, and by more than nobody would see.
        apart = (min(x) > max(y) or max(x) < min(y)) and abs(np.mean(x) - np.mean(y)) > max(0.01, 0.1 * np.mean(y))
        word = "the same, as far as this shows" if not apart else "MORE with " + a if np.mean(x) > np.mean(y) else "less with " + a
        if len(x) < 2 or len(y) < 2:
            word += " (one burst each: take more)"
        print("%-12s %s %.3f%% [%.3f to %.3f]   %s %.3f%% [%.3f to %.3f]   %s" %
              (key, a, np.mean(x), min(x), max(x), b, np.mean(y), min(y), max(y), word))


def parts(frames, numbers, turns):
    """The frames of each part, without the first ones after a turn, which may still be the old way."""
    keep, _ = distinct(frames, numbers)
    found = []
    for (name, start), after in zip(turns, turns[1:] + [("", 1 << 60)]):
        mine = [k for k in keep if start + SETTLE <= numbers[k] < after[1]]
        if len(mine) >= 7:
            found.append((name, mine))
    return found


def alternate(frames, numbers, turns, out, name):
    """Each part against the mean of the ones beside it: the view is nearly the same there."""
    found = parts(frames, numbers, turns)
    results, heats = [], {}
    for part, mine in found:
        result, heat = measure([frames[k] for k in mine])
        results.append(result)
        heats.setdefault(part, []).append((heat, mine, result))
    names = list(dict.fromkeys(part for part, _ in found))
    if len(names) != 2 or len(found) < 5:
        raise SystemExit(f"{name}: too few parts to compare ({len(found)})")
    verdicts = {}
    for key in ("fast", "fast usual", "slow", "slow usual"):
        apart = []
        for i in range(1, len(found) - 1):
            if found[i - 1][0] != found[i][0] and found[i][0] != found[i + 1][0]:
                beside = 0.5 * (results[i - 1][key] + results[i + 1][key])
                apart.append((results[i][key] - beside) * (1 if found[i][0] == names[0] else -1))
        means = [float(np.mean([r[key] for (p, _), r in zip(found, results) if p == n])) for n in names]
        more = float(np.mean(apart))
        # Neighbours share a part, so the parts are fewer than they look.
        unsure = 2.0 * float(np.std(apart, ddof=1)) / max(len(apart) / 2.0, 1.0) ** 0.5
        word = "the same"
        if abs(more) > unsure and abs(more) > max(0.01, 0.1 * means[1]):
            word = ("MORE with " if more > 0 else "less with ") + names[0]
        elif unsure > max(0.25, 0.5 * means[1]):
            word = "cannot tell"
        verdicts[key] = word
        print("%-20s %-12s %s %.3f%%  %s %.3f%%   apart %+.3f%% +- %.3f%%   %s" %
              (name, key, names[0], means[0], names[1], means[1], more, unsure, word))
    if out:
        for part, those in heats.items():
            heat, mine, result = max(those, key=lambda t: t[2]["slow"])
            pictures([frames[k] for k in mine], heat, result, out, f"{name}-{part}")
    return verdicts


# Made-up pictures: a painted field that moves by parts of a pixel, as a turning camera's does.
def field(kind, count=14, width=640, height=360, speed=(2.3, 0.4)):
    rng = np.random.default_rng(5)
    big = 4
    base = cv2.GaussianBlur(rng.random((height * 2, width * 2)).astype(np.float32), (0, 0), 3)
    base = (base - base.min()) / (base.max() - base.min())
    fine = np.kron(rng.random((height * big // 2, width * big // 2)) > 0.8, np.ones((big, big))).astype(np.float32)
    frames = []
    y, x = np.mgrid[0:height, 0:width].astype(np.float32)
    for i in range(count):
        dx, dy = speed[0] * i, speed[1] * i
        # A spot of the ground, so it moves along; its edge is as smooth as the picture's.
        spot = np.clip(50.5 - np.abs(x + dx - 266), 0, 1) * np.clip(30.5 - np.abs(y + dy - 133), 0, 1)
        ground = cv2.remap(base, x + dx + 20, y + dy + 20, cv2.INTER_LINEAR)
        picture = 60 + 110 * ground
        if kind == "steady lines":  # fine marks, each pixel the mean of what it covers
            soft = cv2.blur(fine, (big, big))
            picture += 60 * cv2.remap(soft, (x + dx) * big + 40, (y + dy) * big + 40, cv2.INTER_LINEAR)
        elif kind == "ragged lines":  # finer than a pixel, one spot read of each: comes and goes
            picture += 60 * cv2.remap(np.kron(rng_marks(width, height), np.ones((2, 2), np.float32)),
                                      (x + dx) * big + 40, (y + dy) * big + 40, cv2.INTER_NEAREST)
        elif kind == "one blink" and i == count // 2:
            picture += 50 * spot
        elif kind == "slow blink" and count // 2 - 1 <= i <= count // 2 + 1:
            picture += 50 * spot
        elif kind == "brighter" and i >= count // 2:  # changes once and stays
            picture += 50 * spot
        elif kind == "sign":  # stands still on the screen, as the game's bars and maps do
            picture[100:160, 200:300] = 230
        frames.append(np.repeat(np.clip(picture, 0, 255).astype(np.uint8)[..., None], 3, axis=2))
    return frames


def rng_marks(width, height):
    return (np.random.default_rng(9).random((height * 4, width * 4)) > 0.8).astype(np.float32)


def judge_field(kind):
    return measure(field("plain", speed=(0, 0)) if kind == "still" else field(kind))


def selftest():
    shares = {}
    kinds = ("still", "plain", "steady lines", "ragged lines", "one blink", "slow blink", "brighter", "sign")
    with concurrent.futures.ProcessPoolExecutor(min(WORKERS, len(kinds))) as pool:
        judged = list(pool.map(judge_field, kinds))
    for kind, (result, heat) in zip(kinds, judged):
        shares[kind] = result
        print("%-13s fast %.3f%%  slow %.3f%%  most at %d,%d" % (kind, result["fast"], result["slow"], *places(heat, 1)[0][:2]))
        if kind in ("one blink", "slow blink"):
            shares[kind + " at"] = places(heat, 1)[0]
    s = shares
    checks = {
        "a still picture has none": s["still"]["fast"] == 0 and s["still"]["slow"] == 0,
        "moving alone is no blinking": s["plain"]["fast"] < 0.02 and s["plain"]["slow"] < 0.1,
        "steady fine marks are no blinking": s["steady lines"]["fast"] < 0.2,
        "ragged ones are": s["ragged lines"]["fast"] > 20 * max(s["steady lines"]["fast"], 0.02),
        "one frame's blink is found, fast": s["one blink"]["fast"] > 0.1,
        "in its place": abs(s["one blink at"][0] - 250) <= CELL and abs(s["one blink at"][1] - 130) <= CELL,
        "three frames' blink is found, slow": s["slow blink"]["slow"] > 5 * max(s["plain"]["slow"], 0.02),
        "and is no fast one": s["slow blink"]["fast"] < 0.1,
        "a change that stays is no blink": s["brighter"]["fast"] < 0.1 and s["brighter"]["slow"] < 0.1,
        "a sign that stands still over it is none": s["sign"]["fast"] < 0.1 and s["sign"]["slow"] < 0.2,
    }
    for kind in ("ragged lines", "steady lines"):
        one, other = field(kind, count=64), field("steady lines", count=64)
        mixed = np.stack([(one if (i // 16) % 2 == 0 else other)[i] for i in range(64)] + [other[63]])
        turns = [("on" if k % 2 == 0 else "off", k * 16) for k in range(4)] + [("on", 64)]
        # Five parts are wanted: the last again, from the first's pictures.
        mixed = np.concatenate([mixed[:64], np.stack([one[i] for i in range(16)])])
        said = alternate(mixed, list(range(80)), turns, None, kind[:6])
        if kind == "ragged lines":
            checks["on and off in one turn: more is seen as more"] = said["fast"] == "MORE with on"
        else:
            checks["and the same as the same"] = said["fast"] == "the same" == said["slow"]
    for name, good in checks.items():
        print("ok  " if good else "FAIL", name)
    return 0 if all(checks.values()) else 1


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("bursts", nargs="*", help="FILE.raw, or NAME=FILE.raw,FILE.raw")
    parser.add_argument("--out", help="a folder for pictures of where it blinks")
    parser.add_argument("--most", type=int, default=0, help="judge at most so many frames of each burst")
    parser.add_argument("--parts", help="NAME@FRAME,...: from which frame of the game each part runs")
    parser.add_argument("--selftest", action="store_true")
    options = parser.parse_args()
    if options.selftest:
        return selftest()
    if not options.bursts:
        parser.error("no burst named")
    start, groups = time.time(), []
    if options.parts:
        turns = [(w.split("@")[0], int(w.split("@")[1])) for w in options.parts.split(",")]
        for path in options.bursts:
            frames, numbers, _ = read(path)
            alternate(frames, numbers, turns, options.out, os.path.splitext(os.path.basename(path))[0].removeprefix("Burst_"))
        return 0
    for word in options.bursts:
        name, _, files = word.rpartition("=")
        results = [judge(f, options.out, options.most) for f in files.split(",")]
        if name:
            groups.append((name, results))
    if len(groups) > 1:
        compare(groups)
    print("%.0f s" % (time.time() - start))
    return 0


if __name__ == "__main__":
    sys.exit(main())
