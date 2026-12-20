#!/usr/bin/env python3
"""A made-up scene recording, in the game's format (scene_record.h), replayed: checks that
replay.py reads every file, finds the made-up changes and draws the lattice's holes.

    python3 tools/scene-replay/test_replay.py

The scene: a floor 20 m square, a lattice 6 m over it (a texture with holes, by a palette), the
sun straight above. The lattice is kept for the sun from frame 10; at frame 30 its texture's
memory is given another texture with no holes (as the game does when it goes off screen); the
sun's share drops from frame 50 under a made-up roof; the gate drops at frame 60.
"""

import json
import os
import shutil
import struct
import sys
import tempfile

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import replay  # noqa: E402


def geom_blob(positions, uvs, indices):
    payload = struct.pack("<3I", len(positions), len(indices), 0)
    for p, uv in zip(positions, uvs):
        payload += struct.pack("<5f", *p, *uv)
    payload += struct.pack("<%dI" % len(indices), *indices)
    h = 0xcbf29ce484222325
    for b in payload:  # the same FNV-1a as scene_record_logic.h hashBytes
        h = ((h ^ b) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return b"GEOM" + struct.pack("<Q", h) + payload, "%016x" % h


def texture_blob(tid, gen, fmt, w, h, palette, data):
    return b"TEXT" + struct.pack("<IIBHHIBI", tid, gen, fmt, w, h, palette, 1, len(data)) + data


def palette_blob(pid, gen, colours):
    return b"PALT" + struct.pack("<IIHI", pid, gen, len(colours) // 4, len(colours)) + colours


def make(folder):
    floor, floor_hash = geom_blob([(-200, 0, -200), (200, 0, -200), (200, 0, 200), (-200, 0, 200)],
                                  [(0, 0), (1, 0), (1, 1), (0, 1)], [0, 1, 2, 0, 2, 3])
    lattice, lattice_hash = geom_blob([(-60, 120, -60), (60, 120, -60), (60, 120, 60), (-60, 120, 60)],
                                      [(0, 0), (2, 0), (2, 2), (0, 2)], [0, 1, 2, 0, 2, 3])
    with open(os.path.join(folder, "geometry.bin"), "wb") as f:
        f.write(floor + lattice)
    # The lattice's texture: 8x8 indices, a grid of holes (index 1 clear) ...
    grid = bytes(1 if (x % 4 >= 2 and y % 4 >= 2) else 0 for y in range(8) for x in range(8))
    # ... and later, at the same id, one with no holes at all.
    solid = bytes(8 * 8)
    colours = bytes([200, 200, 200, 128, 0, 0, 0, 0] + [0, 0, 0, 128] * 14)
    with open(os.path.join(folder, "textures.bin"), "wb") as f:
        f.write(texture_blob(7, 1, replay.INDEX8, 8, 8, 9, grid))
        f.write(palette_blob(9, 1, colours))
        f.write(texture_blob(7, 2, replay.INDEX8, 8, 8, 9, solid))
    identity = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]
    sun = {"across": [1, 0, 0], "down": [0, 0, 1], "along": [0, -1 / 8000, 0, 0.5], "boxes": [0, 0, 1 / 300, 0, 0, 0, 1 / 1500, 0],
           "size": 2048}
    with open(os.path.join(folder, "frames.jsonl"), "w") as frames, open(os.path.join(folder, "finish.jsonl"), "w") as finish:
        for f in range(80):
            gen = 1 if f < 30 else 2
            lattice_seen = f < 20  # off screen after frame 20: only the kept copy casts
            draws = [{"n": 0, "g": floor_hash, "model": identity, "camera": 1, "casts": 1, "depthWrite": 1, "strip": 0,
                      "tex": 0, "texGen": 0, "pal": 0, "palGen": 0, "cut": 0, "texSize": [0, 0]}]
            if lattice_seen:
                draws.append({"n": 1, "g": lattice_hash, "model": identity, "camera": 1, "casts": 1, "depthWrite": 1,
                              "strip": 0, "tex": 7, "texGen": gen, "pal": 9, "palGen": 1, "cut": 2, "texSize": [8, 8]})
            kept = []
            if f >= 10:
                kept.append({"k": "00000000000000aa", "g": lattice_hash, "model": identity, "needed": 1,
                             "lastSeen": f if lattice_seen else 19, "texGenKept": 1, "palGenKept": 1, "cutKept": 2,
                             "tex": 7, "texGen": gen, "pal": 9, "palGen": 1, "cut": 2, "texSize": [8, 8]})
            frames.write(json.dumps({"f": f, "frames": f, "sun": sun, "draws": draws, "kept": kept,
                                     "letGo": []}) + "\n")
            share = 1.0 if f < 50 else max(0.0, 1.0 - (f - 50) / 45.0)
            view = {"eye": [0, 300, -600], "axes": [1, 0, 0, 0, -0.894, -0.447, 0, -0.447, 0.894],
                    "focalCentre": [500, 500, 320, 224], "sun": [0, 1, 0], "focus": [0, 0, 0], "sunShare": share,
                    "roof": {"covered": 8 if f >= 50 else 1, "any": 9, "answer": int(f >= 50), "at": [0, 300, -600]}}
            finish.write(json.dumps({"f": f, "view": view}) + "\n")
            seen = 0.6 if f < 60 else 0.2
            r = int(seen * 255) / 255.0
            finish.write(json.dumps({"gate": f, "rgba": [int(seen * 255), int((seen - r) * 255 * 255), 0, 0]}) + "\n")


def main():
    folder = tempfile.mkdtemp(prefix="replay-test-")
    try:
        make(folder)
        assert replay.main([folder, "--frames", "15,35", "--map", "128", "--width", "160"]) == 0
        report = open(os.path.join(folder, "replay", "report.txt")).read()
        print(report)
        checks = {
            "the cutout change at frame 30": "frame 30: kept caster 00000000000000aa is now cut 2 by texture 7 upload 2" in report,
            "the sun's share moving at frame 51": "frame 51: the sun's share starts to move" in report,
            "the roof flip at frame 50": "frame 50: the roof test's answer flips to roof" in report,
            "the gate drop at frame 60": "frame 60: the gate drops" in report,
        }
        # The lattice's shadow has holes at frame 15 (drawn and kept alike) and none at frame 35,
        # where the kept copy is cut by the new texture: under the lattice, how much of the map
        # shows the floor (depth 0.5) through it.
        frames = replay.read_lines(os.path.join(folder, "frames.jsonl"))
        geometry = replay.read_geometry(os.path.join(folder, "geometry.bin"))
        textures = replay.read_textures(os.path.join(folder, "textures.bin"))
        under = (slice(54, 74), slice(54, 74))

        def floor_share(frame, as_kept):
            depth = replay.draw_sun_map(frames[frame], geometry, textures, 128, as_kept)[under]
            return float(np.mean(depth > 0.49))

        checks["holes at frame 15"] = 0.1 < floor_share(15, False) < 0.5
        checks["no holes at frame 35"] = floor_share(35, False) == 0.0
        checks["holes as kept at frame 35"] = 0.1 < floor_share(35, True) < 0.5
        checks["pictures written"] = all(os.path.exists(os.path.join(folder, "replay", "frames", name)) for name in
                                          ("00035-sunmap.png", "00035-sunmap-as-kept.png", "00035-shadow.png",
                                           "00035-view-depth.png"))
        checks["timeline written"] = os.path.exists(os.path.join(folder, "replay", "timeline.png"))
        failed = [name for name, ok in checks.items() if not ok]
        for name, ok in checks.items():
            print(("ok    " if ok else "FAIL  ") + name)
        return 1 if failed else 0
    finally:
        shutil.rmtree(folder, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
