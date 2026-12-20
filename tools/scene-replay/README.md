# Scene recordings

These are for fixing the effects from the game's own data, without a new build for every try.
The effects are sun shadows, shafts, soft light, ambient occlusion, water and metal reflections,
and fog handling.

## Making one (on the PC with the game)

1. Double-click `Record-Scene.bat` in the repository's folder. The game starts with recording
   turned on (`RG_RECORD=1`).
2. At the spot, press **Home**, or **End**, or the keypad's **7**. A red **REC** shows in the
   top left corner while it records.
3. Turn and tilt the camera, then walk a few steps.
4. Press the same key again to stop. A recording also stops by itself after 15 seconds.
5. Make as many recordings as you need, then close the game. Each recording is zipped into
   `Recordings to send\`, and that folder opens.

Without `RG_RECORD` nothing records. Home or End then only shows a line saying how to turn
recording on.

While a recording runs, the game is slower than usual. This is because every frame is written
to disk, and four times a second the effects' buffers are read back.

## What a recording holds

A recording is the folder `build\recordings\rec-<date>-<time>\`. Its format is in
`thirdparty/dq8-gfx/src/gfx/native/scene_record.h`.

- **frames.jsonl:** one line per frame, with:
  - the camera;
  - every 3D draw: its geometry by hash, its place, texture, material, fog and flags;
  - the sun's map;
  - the casters kept for the sun, with the texture they were kept with and the one there now;
  - the casters let go, and why.
- **finish.jsonl:** one line per frame, with:
  - the scene view: sun, leader, the roof test's nine places and its answer, the sun's share;
  - the uniforms of the AO, light, shaft and finish passes;
  - which effects ran, and the effects settings;
  - the game's light;
  - one `gate` line per frame, from the light pass's first pixel: how much of the view the sun
    reaches.
- **geometry.bin:** each piece of geometry once.
- **textures.bin:** each caster's texture and palette, once per upload.
- **pictures/:** saved every 15th frame and shrunk to at most 640 wide. For each:
  - the scene before and after the effects;
  - the AO buffer;
  - the light buffer and its first pass;
  - the shafts;
  - the surface pass.

## Replaying one (anywhere with Python 3, numpy and Pillow)

```
python3 tools/scene-replay/replay.py path/to/rec-20261220-101500 --every 60
```

The results go to the recording's `replay/` folder:

- **report.txt:** the events, each at the frame it starts. It covers:
  - the sun's share moving and what the roof test said;
  - the roof test flipping;
  - the gate dropping;
  - a kept caster cut by a different texture than it was kept with;
  - casters let go, with the reason.
- **timeline.csv** and **timeline.png:** the same values, frame by frame.
- **frames/:** for each frame looked at:
  - the sun map as drawn now;
  - the sun map as the kept casters were when kept, and the difference between the two;
  - the shadow seen from the camera;
  - the depth.

  The gate is also redrawn from the geometry and compared with the recorded one.

`python3 tools/scene-replay/test_replay.py` replays a made-up recording and checks these
results.
