#!/usr/bin/env python3
"""Replays a Dorgenark scene recording (thirdparty/dq8-gfx/src/gfx/native/scene_record.h) away
from the game: steps through every frame, finds where the effects' inputs change, and redraws the
sun's map and its shadow from the recorded geometry.

    python3 tools/scene-replay/replay.py build/recordings/rec-20261220-101500 [--out DIR]
            [--frames 30,240] [--every 60] [--width 320]

Writes into DIR (default: the recording's replay/ folder):
  report.txt     what changed and when: the sun's share, the roof test, how much of the view the
                 sun reaches (the gate), casters kept, let go and why, kept casters whose cutout
                 changed since they were kept
  timeline.csv   one row a frame
  timeline.png   the same as lines over time
  frames/        for the frames asked for (and every --every-th, and each event's first frame):
                 the sun map's fine box as the GPU draws it now and as the kept casters were when
                 kept, the shadow seen from the camera, and its depth

Needs Python 3 with numpy and Pillow. Reads the recording; changes nothing in it.
"""

import argparse
import csv
import json
import math
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw

RGBA8, INDEX8 = 0, 1
FADE_TO = 2200.0  # scene_light.frag: past this the gate looks no further


# ----------------------------------------------------------------------------------------------
# Reading


def read_lines(path):
    out = []
    if not os.path.exists(path):
        return out
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line:
                try:
                    out.append(json.loads(line))
                except json.JSONDecodeError:
                    pass  # a line cut short when the game closed
    return out


def stream_lines(path, wanted=None):
    """(line number, object) for each line, or only those in `wanted`: a frame line can be over a
    megabyte, so a recording is read one line at a time and not all at once."""
    if not os.path.exists(path):
        return
    with open(path, "r", encoding="utf-8") as f:
        for number, line in enumerate(f):
            if wanted is not None and number not in wanted:
                continue
            line = line.strip()
            if not line:
                continue
            try:
                yield number, json.loads(line)
            except json.JSONDecodeError:
                pass  # a line cut short when the game closed


def read_geometry(path):
    """hash (hex) -> (positions Nx3, uvs Nx2, indices, away)"""
    geometry = {}
    if not os.path.exists(path):
        return geometry
    data = open(path, "rb").read()
    at = 0
    while at + 24 <= len(data):
        if data[at:at + 4] != b"GEOM":
            break
        (h,) = struct.unpack_from("<Q", data, at + 4)
        nv, ni, na = struct.unpack_from("<3I", data, at + 12)
        at += 24
        vertices = np.frombuffer(data, dtype="<f4", count=nv * 5, offset=at).reshape(nv, 5) if nv else np.zeros((0, 5), "f4")
        at += nv * 20
        indices = np.frombuffer(data, dtype="<u4", count=ni, offset=at) if ni else np.zeros(0, "u4")
        at += ni * 4
        away = np.frombuffer(data, dtype="<u4", count=na, offset=at) if na else np.zeros(0, "u4")
        at += na * 4
        geometry["%016x" % h] = (vertices[:, :3], vertices[:, 3:5], indices, away)
    return geometry


def read_textures(path):
    """(id, generation) -> dict; palettes under ('pal', id, generation)"""
    textures = {}
    if not os.path.exists(path):
        return textures
    data = open(path, "rb").read()
    at = 0
    while at + 4 <= len(data):
        magic = data[at:at + 4]
        if magic == b"TEXT":
            tid, gen, fmt, w, h, pal, scale, size = struct.unpack_from("<IIBHHIBI", data, at + 4)
            at += 4 + 22
            textures[(tid, gen)] = {"format": fmt, "width": w, "height": h, "palette": pal, "scale": scale,
                                    "bytes": data[at:at + size]}
            at += size
        elif magic == b"PALT":
            pid, gen, entries, size = struct.unpack_from("<IIHI", data, at + 4)
            at += 4 + 14
            textures[("pal", pid, gen)] = {"entries": entries, "bytes": data[at:at + size]}
            at += size
        else:
            break
    return textures


# ----------------------------------------------------------------------------------------------
# The game's numbers


def gate_seen(rgba):
    """scene_light.frag's first pixel: how much of what is seen the sun reaches, r + g / 255."""
    r, g = rgba[0] / 255.0, rgba[1] / 255.0
    return r + g / 255.0, rgba[3] / 255.0


def world_of(positions, model):
    m = np.asarray(model, dtype=np.float64).reshape(4, 4)
    return positions.astype(np.float64) @ m[:3, :3] + m[3, :3]


def alpha_mask(texture, palette, fixed_alpha):
    """Where a texel is clear for the sun (sun_shadow.frag): alpha under 0.25, or black with a
    fixed alpha. None: no cutout."""
    if texture is None:
        return None
    w, h = texture["width"], texture["height"]
    raw = np.frombuffer(texture["bytes"], dtype=np.uint8)
    if texture["format"] == RGBA8:
        if raw.size < w * h * 4:
            return None
        rgba = raw[: w * h * 4].reshape(h, w, 4)
    elif texture["format"] == INDEX8:
        if palette is None or raw.size < w * h:
            return None
        colours = np.frombuffer(palette["bytes"], dtype=np.uint8).reshape(-1, 4)
        index = np.minimum(raw[: w * h].reshape(h, w), len(colours) - 1)
        rgba = colours[index]
    else:
        return None  # compressed: not read here
    if fixed_alpha >= 0:
        return np.all(rgba[:, :, :3] == 0, axis=2)
    return rgba[:, :, 3] < 64


# ----------------------------------------------------------------------------------------------
# Drawing triangles on the CPU


def raster(points, depth, size, uvs=None, clear=None, tex_size=None, out=None):
    """Nearest depth of triangles. points: (T,3,2) in pixels; depth: (T,3); uvs: (T,3,2) with
    `clear` (a texture's clear texels) and tex_size (the uv's scale). Returns the depth buffer."""
    w, h = size
    if out is None:
        out = np.full((h, w), np.inf)
    for t in range(len(points)):
        p = points[t]
        x0, y0 = np.floor(p.min(axis=0)).astype(int)
        x1, y1 = np.ceil(p.max(axis=0)).astype(int)
        x0, y0, x1, y1 = max(x0, 0), max(y0, 0), min(x1, w - 1), min(y1, h - 1)
        if x0 > x1 or y0 > y1:
            continue
        (ax, ay), (bx, by), (cx, cy) = p
        area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax)
        if abs(area) < 1e-9:
            continue
        xs, ys = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
        l1 = ((cx - bx) * (ys - by) - (cy - by) * (xs - bx)) / area
        l2 = ((ax - cx) * (ys - cy) - (ay - cy) * (xs - cx)) / area
        l3 = 1.0 - l1 - l2
        inside = (l1 >= 0) & (l2 >= 0) & (l3 >= 0)
        if not inside.any():
            continue
        z = l1 * depth[t, 0] + l2 * depth[t, 1] + l3 * depth[t, 2]
        if clear is not None and uvs is not None:
            u = l1 * uvs[t, 0, 0] + l2 * uvs[t, 1, 0] + l3 * uvs[t, 2, 0]
            v = l1 * uvs[t, 0, 1] + l2 * uvs[t, 1, 1] + l3 * uvs[t, 2, 1]
            th, tw = clear.shape
            tx = np.floor(u * tex_size[0]).astype(np.int64) % tw
            ty = np.floor(v * tex_size[1]).astype(np.int64) % th
            inside &= ~clear[ty, tx]
        region = out[y0:y1 + 1, x0:x1 + 1]
        nearer = inside & (z < region)
        region[nearer] = z[nearer]
    return out


def triangles_of(geometry, strip):
    _, _, indices, away = geometry
    count = len(geometry[0])
    if strip or len(indices) == 0:
        return np.array([[i, i + 1, i + 2] for i in range(max(count - 2, 0))], dtype=np.int64).reshape(-1, 3)
    both = np.concatenate([indices, away]).astype(np.int64)
    both = both[: len(both) // 3 * 3].reshape(-1, 3)
    return both[(both < count).all(axis=1)]


# ----------------------------------------------------------------------------------------------
# The sun's map (native_meshes.cpp drawSun)


def sun_box(frame, world, box):
    """World points to (u, v, depth) of one of the sun map's boxes: u, v 0..1 across it."""
    sun = frame["sun"]
    across, down, along = np.array(sun["across"]), np.array(sun["down"]), np.array(sun["along"])
    b = sun["boxes"][box * 4:box * 4 + 4]
    cu = (world @ across - b[0]) * b[2]
    cv = (world @ down - b[1]) * b[2]
    return cu * 0.5 + 0.5, cv * 0.5 + 0.5, world @ along[:3] + along[3]


def casters(frame, geometry, textures, as_kept):
    """The sun's casters this frame: what the game drew that casts, then the kept ones that are
    needed. as_kept: the kept ones cut by the texels they were kept with, not those there now."""
    out = []
    for d in frame["draws"]:
        if d["casts"] and d["g"] in geometry:
            out.append((geometry[d["g"]], d["model"], d, d.get("texGen", 0), d.get("palGen", 0), d["cut"], d["strip"]))
    for k in frame.get("kept", []):
        if not k.get("needed") or k.get("g") not in geometry or k.get("lastSeen") == frame.get("frames"):
            continue
        if as_kept:
            gens, cut = (k.get("texGenKept", 0), k.get("palGenKept", 0)), k.get("cutKept", 0)
        else:
            gens, cut = (k.get("texGen", 0), k.get("palGen", 0)), k.get("cut", 0)
        out.append((geometry[k["g"]], k["model"], k, gens[0], gens[1], cut, 0))
    return out


def draw_sun_map(frame, geometry, textures, size, as_kept=False):
    depth = np.full((size, size), np.inf)
    for geom, model, d, tex_gen, pal_gen, cut, strip in casters(frame, geometry, textures, as_kept):
        tris = triangles_of(geom, strip)
        if len(tris) == 0:
            continue
        world = world_of(geom[0], model)
        u, v, z = sun_box(frame, world, 0)
        pts = np.stack([u * size, v * size], axis=1)[tris]
        if not ((pts[..., 0] >= 0).any() and (pts[..., 0] < size).any() and (pts[..., 1] >= 0).any() and (pts[..., 1] < size).any()):
            continue
        clear = None
        tex_size = None
        if cut:
            texture = textures.get((d.get("tex", 0), tex_gen))
            palette = textures.get(("pal", d.get("pal", 0), pal_gen)) if cut == 2 else None
            clear = alpha_mask(texture, palette, d.get("fixedTextureAlpha", -1))
            if clear is not None:
                ts = d.get("texSize", [0, 0])
                tex_size = (ts[0] or texture["width"], ts[1] or texture["height"])
        raster(pts, z[tris], (size, size), geom[1][tris] if clear is not None else None, clear, tex_size, depth)
    return depth


# ----------------------------------------------------------------------------------------------
# The camera's view (the effects' own: scene_light.frag placeAt)


def view_of(finish):
    v = finish["view"]
    axes = np.array(v["axes"]).reshape(3, 3)
    fc = v["focalCentre"]
    return np.array(v["eye"]), axes, fc[0], fc[1], fc[2], fc[3]


def area_of(finish):
    """The scene's size in game pixels (the AO's or the finish's bounds), 640 by 448 if unknown."""
    if finish.get("ao"):
        return float(finish["ao"][14]) or 640.0, float(finish["ao"][15]) or 448.0
    fin = finish.get("finish")
    if fin and fin[16]:
        return fin[14] / fin[16], fin[15] / fin[16]
    return 640.0, 448.0


def draw_view(frame, finish, geometry, width):
    """The distance (along the view) of the nearest solid surface at each point of a picture
    `width` wide, in the game's 640x448 frame."""
    eye, axes, fx, fy, cx, cy = view_of(finish)
    gw, gh = area_of(finish)
    s = width / gw
    height = int(round(gh * s))
    depth = np.full((height, width), np.inf)
    for d in frame["draws"]:
        if not d["depthWrite"] or d["g"] not in geometry:
            continue
        geom = geometry[d["g"]]
        tris = triangles_of(geom, d["strip"])
        if len(tris) == 0:
            continue
        rel = world_of(geom[0], d["model"]) - eye
        vx, vy, vz = rel @ axes[0], rel @ axes[1], rel @ axes[2]
        ok = vz[tris].min(axis=1) > 10.0
        if not ok.any():
            continue
        tris = tris[ok]
        gx = (cx + fx * vx / np.maximum(vz, 1e-3)) * s
        gy = (cy + fy * vy / np.maximum(vz, 1e-3)) * s
        pts = np.stack([gx, gy], axis=1)[tris]
        # 1 / distance is what runs straight across the screen: drawn as -1/w, nearest first.
        raster(pts, -1.0 / vz[tris], (width, height), out=depth)
    with np.errstate(divide="ignore"):
        depth = np.where(np.isfinite(depth), -1.0 / depth, np.inf)
    return depth, s


def shadow_seen(frame, finish, depth, s, sun_map):
    """Where the sun reaches each point seen (1 lit, 0 shaded, nan off the map or nothing)."""
    eye, axes, fx, fy, cx, cy = view_of(finish)
    h, w = depth.shape
    gx, gy = np.meshgrid((np.arange(w) + 0.5) / s, (np.arange(h) + 0.5) / s)
    wz = np.where(np.isfinite(depth), depth, 0.0)
    world = eye + (((gx - cx) * wz / fx)[..., None] * axes[0] + ((gy - cy) * wz / fy)[..., None] * axes[1] +
                   wz[..., None] * axes[2])
    size = sun_map.shape[0]
    flat = world.reshape(-1, 3)
    u, v, z = sun_box(frame, flat, 0)
    out = np.full(flat.shape[0], np.nan)
    on = np.isfinite(depth.reshape(-1)) & (u >= 0) & (u < 1) & (v >= 0) & (v < 1)
    iu, iv = (u[on] * size).astype(int), (v[on] * size).astype(int)
    out[on] = (z[on] - 0.0005 <= sun_map[iv, iu]).astype(float)
    return out.reshape(h, w)


def gate_from(frame, finish, depth, s, sun_map):
    """scene_light.frag sunSeen, recomputed: 16 x 14 points of the picture, within FADE_TO."""
    lit = shadow_seen(frame, finish, depth, s, sun_map)
    h, w = depth.shape
    total, seen = 0, 0.0
    for y in range(14):
        for x in range(16):
            px, py = int((x + 0.5) / 16 * w), int((y + 0.5) / 14 * h)
            if depth[py, px] > FADE_TO or not np.isfinite(lit[py, px]):
                continue
            total += 1
            seen += lit[py, px]
    return 1.0 if total < 8 else seen / total


# ----------------------------------------------------------------------------------------------
# Pictures


def save_depth(path, depth, far=None):
    finite = np.isfinite(depth)
    img = np.zeros(depth.shape, np.uint8)
    if finite.any():
        lo, hi = depth[finite].min(), far or depth[finite].max()
        img[finite] = (255 * (1.0 - np.clip((depth[finite] - lo) / max(hi - lo, 1e-6), 0, 1))).astype(np.uint8)
    Image.fromarray(img).save(path)


def save_shadow(path, lit):
    img = np.full(lit.shape + (3,), 40, np.uint8)
    img[lit == 1.0] = (230, 220, 180)
    img[lit == 0.0] = (60, 70, 120)
    Image.fromarray(img).save(path)


def save_timeline(path, rows):
    w, h, pad = 1200, 360, 40
    img = Image.new("RGB", (w, h), (24, 24, 28))
    draw = ImageDraw.Draw(img)
    n = max(len(rows) - 1, 1)
    series = [("sunShare", (240, 200, 80)), ("gate", (120, 200, 255)), ("roof", (230, 90, 90)),
              ("keptShare", (140, 220, 140)), ("cutChanged", (220, 120, 220))]
    most_kept = max([r["kept"] for r in rows] + [1])
    most_cut = max([r["cutChanged"] for r in rows] + [1])
    for name, colour in series:
        pts = []
        for i, r in enumerate(rows):
            if name == "keptShare":
                value = r["kept"] / most_kept
            elif name == "cutChanged":
                value = r["cutChanged"] / most_cut
            else:
                value = r[name]
            if value is None or value == "":
                continue
            pts.append((pad + (w - 2 * pad) * i / n, h - pad - (h - 2 * pad) * float(value)))
        if len(pts) > 1:
            draw.line(pts, fill=colour, width=2)
    x = pad
    for name, colour in series:
        draw.text((x, 8), name, fill=colour)
        x += 140
    draw.text((pad, h - pad + 8), "frame 0", fill=(200, 200, 200))
    draw.text((w - pad - 80, h - pad + 8), "frame %d" % (len(rows) - 1), fill=(200, 200, 200))
    img.save(path)


# ----------------------------------------------------------------------------------------------


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("recording")
    ap.add_argument("--out")
    ap.add_argument("--frames", default="")
    ap.add_argument("--every", type=int, default=0)
    ap.add_argument("--width", type=int, default=320)
    ap.add_argument("--map", type=int, default=512, help="the sun map's side, redrawn")
    ap.add_argument("--events", type=int, default=12, help="how many events' first frames to draw")
    args = ap.parse_args(argv)

    rec = args.recording
    out = args.out or os.path.join(rec, "replay")
    os.makedirs(os.path.join(out, "frames"), exist_ok=True)
    frames_path = os.path.join(rec, "frames.jsonl")
    finish_lines = read_lines(os.path.join(rec, "finish.jsonl"))
    finishes = {l["f"]: l for l in finish_lines if "f" in l}
    gates = {l["gate"]: l["rgba"] for l in finish_lines if "gate" in l}
    geometry = read_geometry(os.path.join(rec, "geometry.bin"))
    textures = read_textures(os.path.join(rec, "textures.bin"))

    rows, events = [], []
    line_of = {}
    last = {}
    for number, fr in stream_lines(frames_path):
        f = fr["f"]
        line_of[f] = number
        fin = finishes.get(f, {})
        view = fin.get("view", {})
        roof = view.get("roof", {})
        kept = fr.get("kept", [])
        changed = [k for k in kept if k.get("cutKept", 0) and (k.get("cut", 0) != k.get("cutKept") or
                   k.get("texGen") != k.get("texGenKept") or k.get("palGen") != k.get("palGenKept"))]
        gate = gate_seen(gates[f])[0] if f in gates else ""
        row = {
            "frame": f,
            "sunShare": view.get("sunShare", ""),
            "gate": gate,
            "roof": int(roof.get("answer", 0)) if roof else "",
            "roofCovered": roof.get("covered", ""),
            "hasFocus": view.get("hasFocus", ""),
            "shadowsRan": fin.get("ran", {}).get("shadows", ""),
            "draws": len(fr["draws"]),
            "castersDrawn": sum(1 for d in fr["draws"] if d["casts"]),
            "kept": len(kept),
            "needed": sum(1 for k in kept if k.get("needed")),
            "cutChanged": len(changed),
            "letGo": len(fr.get("letGo", [])),
            "eye": " ".join("%.0f" % v for v in view.get("eye", [])),
            "ahead": " ".join("%.2f" % v for v in view.get("axes", [0] * 9)[6:9]),
            "leader": " ".join("%.0f" % v for v in view.get("focus", [])),
            "sun": int(fr.get("sun") is not None),
        }
        rows.append(row)
        # Events: the first frame of each change worth looking at.
        if last:
            if row["sunShare"] != "" and last["sunShare"] != "" and row["sunShare"] != last["sunShare"] and \
                    (len(rows) < 3 or rows[-3]["sunShare"] == last["sunShare"]):
                events.append((f, "the sun's share starts to move (%.2f to %.2f): the roof test said %s, %s of 9 covered, asked at %s" %
                               (last["sunShare"], row["sunShare"], "roof" if row["roof"] else "open", row["roofCovered"],
                                " ".join("%.0f" % v for v in roof.get("at", [])))))
            if row["roof"] != last["roof"]:
                events.append((f, "the roof test's answer flips to %s (%s of 9 covered)" %
                               ("roof" if row["roof"] else "open", row["roofCovered"])))
            if row["hasFocus"] != last["hasFocus"]:
                events.append((f, "the sun's maps are now laid about %s" %
                               ("the party's leader" if row["hasFocus"] else "the camera (the leader was not found)")))
            if row["sun"] != last["sun"]:
                events.append((f, "the sun's map is %s" % ("drawn again" if row["sun"] else "no longer drawn")))
            if row["gate"] != "" and last["gate"] != "" and last["gate"] - row["gate"] > 0.08:
                events.append((f, "the gate drops from %.2f to %.2f (shadows, shafts and glint fade with it)" % (last["gate"], row["gate"])))
            if row["cutChanged"] > last["cutChanged"]:
                for k in changed:
                    if k["k"] not in last.get("changedKeys", set()):
                        events.append((f, "kept caster %s is now cut %s by texture %s upload %s (kept cut %s by upload %s): its shadow's shape changes" %
                                       (k["k"], k.get("cut"), k.get("tex"), k.get("texGen"), k.get("cutKept"), k.get("texGenKept"))))
        for g in fr.get("letGo", []):
            events.append((f, "let go: %s" % json.dumps(g)))
        row["changedKeys"] = {k["k"] for k in changed}
        last = row
    if not rows:
        print("No frames in %s" % rec)
        return 1

    picked = set()
    for part in args.frames.split(","):
        if part.strip().isdigit():
            picked.add(int(part))
    if args.every:
        picked.update(r["frame"] for r in rows if r["frame"] % args.every == 0)
    picked.update(f for f, _ in events[:args.events])
    by_frame = {fr["f"]: fr for _, fr in stream_lines(frames_path, {line_of[f] for f in picked if f in line_of})}
    redrawn = {}
    for f in sorted(picked):
        fr = by_frame.get(f)
        fin = finishes.get(f)
        if not fr or not fin or fr.get("sun") is None:
            continue
        sun_now = draw_sun_map(fr, geometry, textures, args.map)
        sun_kept = draw_sun_map(fr, geometry, textures, args.map, as_kept=True)
        save_depth(os.path.join(out, "frames", "%05d-sunmap.png" % f), sun_now)
        save_depth(os.path.join(out, "frames", "%05d-sunmap-as-kept.png" % f), sun_kept)
        differ = np.isfinite(sun_now) != np.isfinite(sun_kept)
        Image.fromarray((differ * 255).astype(np.uint8)).save(os.path.join(out, "frames", "%05d-sunmap-difference.png" % f))
        depth, s = draw_view(fr, fin, geometry, args.width)
        save_depth(os.path.join(out, "frames", "%05d-view-depth.png" % f), depth, FADE_TO)
        save_shadow(os.path.join(out, "frames", "%05d-shadow.png" % f), shadow_seen(fr, fin, depth, s, sun_now))
        redrawn[f] = gate_from(fr, fin, depth, s, sun_now)

    with open(os.path.join(out, "timeline.csv"), "w", newline="") as f:
        names = [k for k in rows[0] if k != "changedKeys"]
        writer = csv.DictWriter(f, fieldnames=names + ["gateRedrawn"])
        writer.writeheader()
        for r in rows:
            r2 = {k: r[k] for k in names}
            r2["gateRedrawn"] = "%.3f" % redrawn[r["frame"]] if r["frame"] in redrawn else ""
            writer.writerow(r2)
    save_timeline(os.path.join(out, "timeline.png"), rows)
    with open(os.path.join(out, "report.txt"), "w") as f:
        f.write("Recording %s: %d frames, %d pieces of geometry, %d textures and palettes\n" %
                (rec, len(rows), len(geometry), len(textures)))
        shares = [r["sunShare"] for r in rows if r["sunShare"] != ""]
        gate_values = [r["gate"] for r in rows if r["gate"] != ""]
        if shares:
            f.write("sun's share: %.2f to %.2f\n" % (min(shares), max(shares)))
        if gate_values:
            f.write("gate (how much of the view the sun reaches): %.2f to %.2f\n" % (min(gate_values), max(gate_values)))
        f.write("most kept casters: %d; most with a changed cutout: %d\n" %
                (max(r["kept"] for r in rows), max(r["cutChanged"] for r in rows)))
        for fnum, g in sorted(redrawn.items()):
            f.write("frame %d: gate redrawn from the geometry %.2f, recorded %s\n" %
                    (fnum, g, "%.2f" % rows[[r["frame"] for r in rows].index(fnum)]["gate"]
                     if rows[[r["frame"] for r in rows].index(fnum)]["gate"] != "" else "none"))
        f.write("\nEvents:\n")
        for fnum, text in events:
            f.write("frame %d: %s\n" % (fnum, text))
    print("Replay written to %s (%d events)" % (out, len(events)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
