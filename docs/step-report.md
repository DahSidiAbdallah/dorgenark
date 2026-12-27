# Effects plan: steps 3 to 5 report (batch 1)

Commits on `dev`, in order. Each step has its own `settings.ini` switch under `[display]`.
Turning a switch to the "as before" value gives exactly the earlier picture.

| Step | Commit | Switch (default) | "As before" |
|---|---|---|---|
| 3 | cfdc883 | `effects_fog_undo = 1` | `0` |
| 4 | 7f6e486 | `effects_light_shadow = 1` | `0` |
| 5, part 1 | df353b3 | `effects_old_gates = 0` | `1` |

Edit `settings.ini` only with the game closed; the game rewrites it when it quits.

Status of all three: written, not run in the game.

## Step 3: shadows and occlusion under the game's fog

**What changed.**
- Before, the sun's shadow and the occlusion (AO) were laid over the finished picture after the
  game's fog. A shadow far away stayed dark inside thick fog.
- Now, where the fog factor is known (from the step 2 surface pass), the fog is taken out of
  the pixel, the shadow is applied to the surface, and the fog is put back. AO is darkened the
  same way, under the fog.
- The fog colour comes from the game's own draws in that frame. When those draws disagree on
  the colour, it is not used, and the effects fall back to the old way for that frame.
- Files:
  - `surface_logic.h` (unfogged, refogged, darkenedUnderFog, FogColour);
  - `native_meshes.cpp` (collects the fog colour);
  - `native_pipeline.h`;
  - `sdlgpu_backend.cpp` (uniforms 108..111);
  - `scene_finish.frag` (fogAt, unfogged; the inLight and AO lines);
  - `sdlgpu_window.h`;
  - `ui_settings.cpp`.
- **Off:** `effects_fog_undo = 0`. The surface pass off (`effects_surface_pass = 0`) also turns
  it off, because the fog factor then is not known.

**Results.**
- 3 new tests in `tests/test_surface.cpp`.
- Shader builds (43) clean; only `scene_finish.frag`'s SPIR-V differs.
- Compile output of the changed C++ files is identical before and after (exit 0).

**For Gemini review.**
- The game's fog: `c = f·s + (1 − f)·F`, with `s` the surface colour, `F` the fog colour and `f`
  the fog factor (1 = no fog).
- Undo: `s = (c − (1 − f)·F) / f`, used only when `f > 0.001`.
- Shadow under the fog: `out = c + f·(E(s) − s)`, where `E` is the shadow applied to the surface.
  This equals `f·E(s) + (1 − f)·F`, the fog put back over the shaded surface.
- AO under the fog, with AO factor `k`: `out = c·k + (1 − f)·F·(1 − k)`, which equals
  `f·(s·k) + (1 − f)·F`.
- With no fog (`f` near 1) both reduce to the old formulas. That is why `f ≥ 0.999` uses the
  old path exactly.

## Step 4: the shadow as deep as the game's own light says

**What changed.**
- Before, every sun shadow used one fixed blue-grey tint (0.50, 0.54, 0.62).
- Now the shadow keeps the game's ambient light and takes away only the sun's part, per colour,
  scaled by how much the surface faces the sun. A warm place gets warm shade and a grey place
  grey shade.
- The light comes from the game's lit draws of characters (VU1: the sun colour in quads 33..36,
  the ambient in quad 37). The brightest sun of each frame is used, eased in over a few frames.
  If no lit draw has given a light for a second, the fixed tint is used again.
- The shade is never darker than 40% (`kShadeFloor`).
- Effects Strength does not deepen it, because deeper shade at Rich and Bold made people look
  blue before.
- Files:
  - `shade_logic.h` (new);
  - `vu1_native.cpp` (noteGameLight);
  - `sdlgpu_backend.cpp` (easing, uniforms 112..119);
  - `scene_finish.frag` (gameShade; debug view 14 "shaderatio");
  - `sdlgpu_window.h`;
  - `ui_settings.cpp`.
- **Off:** `effects_light_shadow = 0`.
- **Log:** start with `RG_LIGHT_LOG=1` to print the light in use every 2 seconds.

**Results.**
- 5 new tests in `tests/test_shade.cpp`.
- Shader builds (43) clean; only `scene_finish.frag`'s SPIR-V differs.
- Compile output of `vu1_native.cpp`, `sdlgpu_backend.cpp`, `ui_settings.cpp` and
  `native_meshes.cpp` is identical before and after (exit 0).

**For Gemini review.**
- The ratio per channel: `r = A / (A + S·max(n·l, 0))`, clamped to at least 0.40, where:
  - `A` is the ambient;
  - `S` is the sun colour;
  - `n` is the view-space normal (the surface pass, else from depth);
  - `l` is the sun's way, turned into view space with the view's axes.
- Facing away from the sun (`n·l ≤ 0`), or no sun, gives `r = 1`: nothing is taken.
- Final colour: `c · mix(1, r, sun·dark·smoothstep(0.06, 0.34, bright))`. This is the same blend
  as before, with `r` in place of the fixed tint.
- **Unconfirmed:**
  - whether the map is lit by the same light as the characters (the log can tell);
  - whether the colours are on the same scale as the screen. Only their ratio is used, so the
    scale does not matter.

## Step 5, part 1: the sun map's depth about the leader

**What changed.**
- The sun map already sat about the party's leader across and down (0e98426). But its depth
  (200 m each way along the sun's way) was still measured from the camera's eye.
- Now, with a leader, the depth is measured from the leader too. Story scenes with no leader are
  as before.
- Files: `sun_window_logic.h` (new), `sdlgpu_backend.cpp` (sunView), `sdlgpu_window.h`,
  `ui_settings.cpp`.
- **Off:** `effects_old_gates = 1`.

**Results.**
- 3 new tests in `tests/test_sun_window.cpp`, including one that checks the old formula on the
  eye.
- No shader changed.
- Compile output of the changed files is identical before and after (exit 0).

**For Gemini review.**
- Map depth is `d = along·p + along₃`, where:
  - `along = −sun / (2·4000)`;
  - `along₃ = 0.5 + sun·centre / (2·4000)`.
- `d = 0.5` at the centre, and 0 or 1 at 4000 units towards or away from the sun.
- Every reader of the map takes `along` from the same struct, so the shaders need no change.

## Step 5, rest: the shadows no longer follow the camera

Written 2026-12-23. One switch each, so each can be undone alone:

| Part | Switch (default) | "As before" |
|---|---|---|
| 1, the place's memory | `effects_place_memory = 1` | `0` |
| 2, the roof sticks | `effects_roof_sticks = 1` | `0` |
| 3, no screen gate where the leader is known | `effects_screen_gate = 0` | `1` |
| Salgin's high cloths cast (since 2026-12-24) | `effects_cloth_shadow = 1` | `0`: nothing |
| 4, the log | `RG_SUN_LOG=1` (environment) | unset |

**The cause.** What the shadows went by was worked out from what the frame drew, and that
follows the camera:

- A mesh the picture's edge cuts gets new corners, so its key changed with every turn, and it
  was taken for another object: kept late, kept twice, or let go. Its own corners come first and
  are always all there; the key and the kept copy are now of those alone.
- The game's sun was taken to stand 5000 from the leader. `SceneGetSunPos` (0x1C4FC0) says:
  `TimeOfDaySunDir(sky) * 5000`, plus x and z of a tracked object, plus a height of the sky's own.
  The way is now asked of `TimeOfDaySunDir` (0x18D2D0), which goes by the hour alone.
- The roof test counted anything drawn over the camera, also a lattice with holes. Now: the solid
  ceilings seen so far in the place, over nine places round the leader, however high.

**On the five recordings of 2026-12-20** (places covered of nine, by the new rule): labyrinth 7
to 9, temple 7 to 9 once its ceiling was seen, plaza 0 or 1, pier 0, Zerard 0 or 1.

**For Gemini review.**
- `way = normalize(TimeOfDaySunDir)`. Boxes and depth window are centred on the leader as in part 1.
- Ceiling: triangle with `ny^2 >= 0.04 |n|^2`; height at (x, z) by barycentric weights of its
  xz projection; the lowest more than 20 over a point 40 above the leader's feet.
- Roof on at 7 of 9, a place without a ceiling behind a wall counting when the leader has one
  overhead (a room smaller than the nine places); off at 2 or fewer, or at 4 or fewer with nothing
  overhead; three rounds of nine frames agreeing. A wall: the triangle cut level at head height is
  a line, and the way from the leader to the place crosses it.
- Processor time, `RG_SUN_LOG=1`, 5x and Draw Distance 200%: ceilings 0.07 ms a frame (looked for
  one frame of four; 0.24 before), kept casters 0.43 ms (0.59 before), by the first region measured.
- Another place: another planet, a jump over 4000, or over 400 with the area changed.

## Step 5, rest: the choice as it stood before 2026-12-23

The plan's step 5 also says: shadows from every caster in the place, and then remove the screen
gates (`sunSeen`/`sunLeft`, `roofed`/`sunShare`, `blownOut`). I stopped here, because both ways
to do it carry a risk I cannot check without the game:

- **(a) Call the game's own culling for the whole area.** Its side effects are unknown. It could
  change what the game itself draws or keeps loaded.
- **(b) Use the map's collision (roofs and walls) as extra casters.** The game already lets us
  read the collision (we do it for water). But invisible walls (map edges, cliffs) are in it
  too, and we do not know which collision kinds they are. They would cast shadows where nothing
  stands.
- Removing the gates **before** real roofs cast shadows would bring back the dark rooms in the
  labyrinth and in Burkaqua. So the gates stay until (a) or (b) works.

**Suggestion.** I suggest (b), switched **off** by default. A debug view would show only the
collision's shadows, so that one look in 2 or 3 places shows whether invisible walls cast
anything. Only after that would it be turned on, and only then would the gates go.

## Tests in total

223 tests, 223 passed (215 before this batch; 11 added; none removed or loosened).

## What to check in the game

Build `dev` (game closed), then with the debug view **off**:

1. **Salgin canal pier:** shadows and dark corners far away fade into the fog, not dark patches
   on top of it.
2. **Zerard plaza in the sun:** the shade under the awning has the place's own colour (not
   blue), and is not darker than before.
3. **Burkaqua temple or a labyrinth room:** nothing worse than before.
4. **Zerard plaza, camera turned far from the party:** the shadows near the party stay put.

If a spot looks wrong, set that step's switch to its "as before" value to see whether it is the
cause, and send one picture of each.

## Step 6: the water's mirror

Written 2026-12-23. **Off:** `effects_water_mirror = 0`: the water mirrors only what the picture
itself shows, as before.

**The cause.** The water's reflections were looked for in the finished picture. Tilt the camera
down, and what stands over the water leaves the picture, and its reflection with it.

**What changed.**
- While water shows (1 % of the picture or more), what stands over its level is drawn once more,
  upside down under it, by the same camera (`native_meshes.cpp` drawMirror). A place of the water
  shows what lies at the same place of that picture, moved a little by the waves.
- It draws what the frame drew and also what is kept of the place for the sun's shadows, whole.
  Walls facing away from the camera are recorded too: the water sees their front.
- Where the mirror holds nothing (the sky), the picture is searched as before.
- Cost is held down four ways: one level of water, the box it takes in the picture, twice the
  game's size at most, and nothing that would be a speck in it.
- Rules without the GPU: `mirror_logic.h`, tests in `tests/test_mirror.cpp`.

**For Gemini review.**
- Under a level `L`, a model's row vectors become `m[r][1] = 2 L m[r][3] - m[r][1]`. View and
  projection stay, so a reflected ray meets the same thing at the same pixel.
- A pixel is thrown away when its own height, before the turn, is under `L + 1`.
- Sun's shadow in it: the sun's map read at the true place; in shade `x (1 - 0.38 * sun share)`.
  That number is an estimate, not the game's.
- Waves: the pixel moves by `0.6 * focal * lean`. Also an estimate: the true factor depends on how
  far away the mirrored thing is.

## Step 7: what is hardly to be seen takes no shade

Written 2026-12-23. **Off:** `effects_see_through = 0`.

**The cause.** Dark corners, shadows and soft light are worked out from the scene's depth. The game
leaves a full depth also for what it shows hardly or not at all, so its shape lay dark on what is
behind it. Two ways it does so:
- a thing blended by its corners' alpha (leaves before the camera);
- someone fading in or out: drawn solid into a picture of their own against the scene's depth, and
  that picture laid over the scene (scene 13046: with 11 of 128).

**What changed.**
- The surface pass marks such pixels (`kSurfaceFaint`), and the passes leave them alone. Under half
  (64 of 128) counts as faint, the same line the sun's map already drew for the first kind.
- Someone in a faint picture of their own casts no sun shadow either.
- Rules: `surface_logic.h` (`faint`, `LaidOver`), two tests in `tests/test_surface.cpp`.

**For Gemini review.**
- `LaidOver` goes over the frame's draws last to first and keeps, for each picture, the most it was
  laid with since it was last drawn into. A laying into another picture counts at most what that one
  is laid with. One pass over the draws, no reading back from the graphics card.
- The mark switches at half: a figure fading in gets its shade in one step, not gradually.

## Step 8: what light falls through is no roof in story scenes either

Written 2026-12-23. **Off:** `effects_roof_sticks = 0` (the same switch as the roof rule outside scenes).

**The cause.** Outside scenes a ceiling with holes in its picture already counted as no roof. Story
scenes kept the older rule, which took any level thing overhead. Salgin's metal grid over the plaza
made scene 11072 a room, and its sun shadows faded out.

**What changed.** `ceilingOver` passes over a material with holes cut in its picture (`cutNow`),
straight up and towards the sun. It is asked only about things that do hang over the place, so it
costs next to nothing.

**For Gemini review.**
- A real roof drawn wholly with a picture with holes would now count as open. The indoor scenes
  13046, 16005 and 14081 kept their roof. Scene 15022, which went back and forth between the two,
  is now open in most shots; its shadows look right, but it is worth a look.

## The cost of steps 5 to 8

Measured 2026-12-23 at 5x, four launches, new and old by turns, no logs (average FPS, and the graphics
card's time for a frame):

| Place | New | Old |
| --- | --- | --- |
| Salgin plaza | 58.8, 16.6 ms | 59.7, 15.4 ms |
| Salgin pier | 55.4, 18.0 ms | 55.4, 18.0 ms |
| Mariglenn | 56.5, 17.6 ms | 56.2, 17.7 ms |

The plaza was cheaper before because it counted as indoors: no sun's map was drawn at all. The water's
mirror takes 0.2 to 0.5 ms. The finishing pass takes about 7 ms with either.

## The stop after loading a save on a first start

Not an effects step; written 2026-12-23 after a player's report on 0.7.0. **Off:** `DQ8_GFX_NO_WARM_UP=1`.

**The cause.** A driver compiles a pipeline when it is made. The map's draw shader takes 9 to 13 s, the
others 0.2 to 0.6 s each, and they were made in the middle of a frame. The GS path prepared only what
that player's list held; the native renderer prepared nothing.

**What changed.** `prepared_store.h`: setups by key, made ahead on up to three low-priority threads. One
being made is waited for, not made twice. The map's is never waited for: its draw is left out until
it is ready. `gs_setups.inc` (80) and `mesh_setups.inc` (97) hold those the game is known to use.

| First start, longest frame after launch | Before | After |
| --- | --- | --- |
| NVIDIA, native renderer | 14.5 s | 0.55 s |
| NVIDIA, GS path | 13.0 s | 0.56 s |
| Intel, native renderer | 8.6 s | 0.76 s |
| Intel, GS path | 6.1 s | 1.5 s |

**For Gemini review.** No AMD card was tested. Battles were not in the tour that filled the list; what
they need beyond it is made when first drawn, as before, and noted for the next start.

## A place is known before it is looked at

Written 2026-12-24, after Dah found Leo King's Castle and the Rosa labyrinth dark on coming in.
**Off:** `effects_place_scan = 0`.

**The cause.** Ceilings and casters were remembered only once the camera had seen them. On coming into
a room with a sky by the map's flags, the ceiling was unknown, the sun shone, and the walls laid their
shadow over everything until the ceiling was known.

**What changed.** The game leaves things out at three levels, and each is opened for a while near the
leader (`place_scan_logic.h`, hooks in `scene_surfaces.cpp`), so the renderer learns them:

- a whole piece of the map, by its box (0x1886B0, `+0x554`): opened until all in it was shown;
- an object (0x194200, 0x194100): shown once for 20 frames, 16 at a time, the nearest first, only if it
  lies outside the picture: what the game hides inside it stays hidden;
- a part of an object, by its own box (0x14F760 through 0x14FED0): all parts for 20 frames when the object
  is first drawn, and again once the leader is 800 units on. Without this level the other two taught
  nothing: an object let through had every part left out one by one.

After a jump to another place the sun waits until what is around the leader is known, 20 to 150 frames
from the first thing about the leader, then the roof is answered at once and the sun is there at once.

**A transporter** (Dah 2026-12-24: the shadows vanish while teleporting). Its two scenes (mode 11, scripts
0x320 and 0x321) and the loading between them (mode 5) counted as a story scene, so nothing of the new
place was looked at until they were over: no sun for about 1.5 s of visible picture. The whole trip is
now play (`Trip` in `place_scan_logic.h`), and the wait is over behind the black picture. A jump is told
by the leader (400 units in a frame), as the camera glides after a near one and never cuts.
The wait counts from when the ground under the leader was drawn (`Ground`): a piece of the place before
could reach near them, and in the labyrinth the sun came on before its ceiling was known. Where no ground
is ever found, 150 frames are waited instead. While it waits, 64 objects at once are shown, not 16.

**The blink in the beam** (Dah 2026-12-24, still there after the above). As the beam comes and goes the
game lays a faint copy of the whole scene back over it. `LaidOver` (`surface_logic.h`), which finds people
faded in a picture of their own, took the scene for such a picture: every draw counted as faint, and all
shadows were left out for some frames, leaving and landing. A picture that a copy of itself is laid back
into is now never the faint one. Seen with the shadow layer alone (`view shadow`) on two trips in Salgin.
Found by `RG_SUN_FRAMES=1`, which said the sun was on while the picture had no shadows.

**Salgin's cloths** (`effects_cloth_shadow`, 0: none) are parts of the plaza, overhead, and sway: they
were kept only after looking up, and under a new key each frame. They are now known by their uv.

| First hall of the castle, light of the picture | 1.6 s after arriving | 2.4 s |
| --- | --- | --- |
| Before | 0.121 | 0.210 |
| After | 0.168 (the game's own fade in) | 0.208 |

**For Gemini review.** The roof is still one answer for the whole picture: in a doorway the outdoors
loses its shadows too. The black patch a building's shadow makes on the pier's water is older than this step.
(Both changed in the next section.) Story scenes were not tested. Transporters were tried on Rosa only,
with Fast Transporters on.

## The sun outdoors, seen from indoors; water in shade; a small depth

Written 2026-12-24. One switch each:

| Part | Switch (default) | "As before" |
|---|---|---|
| Outdoors keeps its sun from a doorway | `effects_open_sky = 1` | `0` |
| A shadow on water is faint | `effects_water_shade = 1` | `0` |
| The occlusion and the light read a small depth | `effects_small_depth = 1` | `0` |

**From a doorway** (`RoofMap` in `place_logic.h`). The roof was one answer for the whole picture, the
leader's: under one, the garden outside lost its shadows, and coming out of the castle the temple's came
in only then. Now the ceilings already remembered are laid out as a map of 128 by 128 spots of 2.5 m
about the leader: what lies highest over each. A pixel well below that is indoors. Nothing known counts as
indoors, and a spot takes the middle one of the nine about it, so a gap between two slabs is no sky. The sun
stays only while at least 100 open spots are known. 160 spots are looked at a frame, and the map goes to
the GPU only when something in it changed. Outdoors none of this runs.

**Water** (the pier in Salgin). The shade of a building laid on water as on stone wiped the waves out, a
flat black patch with a hard edge. Water throws light back more than it takes shade: it now has a quarter
of it. It is looked for only at pixels that are in shade. The levels are the reflections' own.

**The small depth** (`scene_depth.frag`). The occlusion and the light look about each pixel, over the
whole 5x depth. They now read a copy at their own size, each pixel the depth they would have read there.

**Looked at and left alone.** The desert's haze is the game's own sandstorm (Rosa's Kuje Desert: the
same with every effect off, by turns, seven times each). Special moves have no dark smears with the native
renderer (Flash Sword and Whirlwind, occlusion strong): it shades the scene before the glows are drawn.
They remain with it off.

| 5x, by turns with the three switches on and off | On | Off |
| --- | --- | --- |
| Pier, the finish on the GPU | 6.20 ms | 7.85 ms |
| Pier, frames a second | 57.7 | 53.0 |
| Mariglenn, the finish on the GPU | 5.80 ms | 7.39 ms |
| Mariglenn, frames a second | 50.8 | 50.1 |

Two unit tests for the roof map. In 37 places, one after the other, `effects_open_sky` changed the light
of none. The door of Leo King's Castle was walked through, with the views `shadow` and `gates`.

**For Gemini review.** In `RoofMap` a tree's crown or a bridge counts as a roof for what is under it; its
own shadow lies there anyway, and only while the leader is under a roof too.

## No outlines on the water beside people

Written 2026-12-25, after Dah saw a halo about Jaster before the pier's water. **Off:** `effects_water_edges = 0`.

**The cause.** The water's own waves are laid over what it mirrors, by how light a pixel is against the
mean of four places about it, 7 GS pixels to the sides and 4 up and down. Next to a person or the pier one
of the four was their clothes or the sand, so their outline lay on the water that far aside. As old as
the reflections (0.7.0). The small depth and the water's mirror had no part in it.

**What changed.** Only places that show the water itself count (`mirror_logic.h` isWater, `scene_finish.frag`
showsWater). With none left, the reflection is laid on as it is.

Seen at Salgin's pier, five pictures laid over each other to still the waves: the outlines are there with
the switch off and gone with it on. By turns at 5x: 59.5 frames a second with it, 59.1 without; the
finish 5.77 and 5.72 ms. One unit test. Other waters were not looked at.

## Surface Detail

Written 2026-12-25, in the game since 2026-12-26.
**Off:** Settings > Graphics > Surface Detail, `surface_detail = 0`; also off with `effects_surface_pass = 0`.

**What it is.** Fine grain, and bumps read from a texture's own light and dark, on what a place is built
of. The method follows rac-rs's detailfx (AsobiCodes, GPL-3.0); the code is our own.

**Where.** In the surface pass, which already draws each solid draw again at an equal depth, so a pixel is
worked out once whatever lies behind it. It writes one number a pixel into a second picture (R8, 128 is
nothing changed). `scene_finish.frag` multiplies the surface by it under the game's fog, before the
shadows. The scene's own draws are untouched. Off, the second picture is not made and the shaders are the
old ones; compiled, the variants used before are the same to the byte.

**On what.** `isScenery` (`vu1_native.h`): the game's programs with no bones and none of its moving lights.
Not on what mirrors, on water, or on what glows near white. No bumps on textures with holes in them. A
layer blended over the ground covers as much of the detail as of the colour.

**How far.** The grain is some 4 cm wide on every surface, however large its texture lies there: by the
texture's own size a path looked like sand and the floor beside it smooth. Grain from 10 m, gone at 30; bumps from 30 m, gone at 90; each also goes where it would
shimmer. The bumps are lit by the sun, or from high on one side without one, turning slowly between.

**Depth.** The first bumps were too weak to see: walls stayed flat. They are read twice now: next to the spot,
for scratches and mortar, and three texels off out of the texture's smaller copy, for whole stones, frames and
ledges. A groove is a little darker whichever way the sun is, and a wall in its own shade has bumps too. Steps
as small as a texture's own noise count for nothing (`slopeKept`): in the desert town they stood as stripes
along the walls. The wall's brightness on the whole stays within 1 in 100.

**To look at it.** The effects view `detail`; `RG_SURFACE_LOG` counts the draws that have it. The script's
`detailtune grain|bumps|cells|finest|wide|grooves <number>` tries other numbers in the running game.

Seven unit tests for the sums. The shaders were compiled and the changed files checked by themselves.

**Measured** at 5x on Dah's card: 0.9 to 2 ms of the graphics card a frame, the most in the desert town. Filmed by
turns on and off, it blinks no more than the picture without it, standing and turning.

**For Gemini review.** Smoke or a thin glow over a wall takes the wall's detail too. The bumps take eight reads
of the texture a pixel.

## Less for the processor to do (from Rogue Galaxy Recompiled)

Written 2026-12-25. **Not built or seen in the game yet.** Taken from victor-takai's project (GPL-3.0),
seven changes, joined with our sun shadows, the memory of a place, ceilings, metal, the water's mirror
and Surface Detail.

**What it is.** Draws alike in every way go as one call. Corners are read four at a time. Packets that only
set registers go straight in. What a model is built of when it loads stays on the graphics card, and the
card moves the people by their bones.

**Off.** `RG_NATIVE_JOIN_DRAWS=0`, `RG_PIECES=0` and `RG_GPU_BONES=0`, for developers: the picture is meant to be
the same, so there is no row in the settings.

**What we changed.** Our passes read a draw's corners from two buffers now. While the sun or the mirror looks,
each piece is a draw of its own, or the memory of a place would not know a wall again. The sun, the metal,
the surface pass and the mirror each move people as the scene does. What stands still with its bones, a
sign or a closed door, is moved by the processor as before, or its shadow would go when the camera turns.

**Checked so far.** The changed files and shaders compile, and seven unit tests more pass (290 in all).

**To check in the game.** `RG_SELFTEST=all`; `RG_PIECES=check` must say `differ 0`; shadows, the mirror and
Surface Detail on people and walls against `RG_PIECES=0`; the time each saves.

**For Gemini review.** A vertex moved in the surface pass must come out at the same depth to the bit as in the
scene, or people lose their surface: both use one source with `invariant gl_Position`. The new setups are not
in `mesh_setups.inc` yet, so the first people met may stop the picture for a moment until they are.

## The new look: smaller texture copies, grass, water, metal, fires, sky

Written and first run 2026-12-26. Each part has its own switch, and is off with Low
and Classic. All but the smaller copies need the surface pass, and so the Native Renderer.

**Which picture is what.** `src/texture_kinds.inc` lists 660 of the disc's textures by hash alone, looked at
by eye: grass, leaves, water, metal, worn metal, mossy ground, sand, old walls. The surface pass keeps the kind in bits 4 to 7 of its flags,
7 for people and what they carry. The effects view `kinds` shows it. A sword or a robot's plate is a stiff
piece like a wall; one that keeps turning up beside where it was is taken as carried (`carried_logic.h`).
A texture with leaves often has a wall or a lawn beside them, so each piece is looked at once: only one with
holes where its own triangles read it is leaves and sways; the level parts of the others may grow grass.

**Smaller copies** (`mip_logic.h`). A texture gets up to three, with its palette already in, so that far away
one read does what up to 16 palette reads did. Leaves keep as much of themselves as the whole picture has. The
script's `mipmaps on|off` compares.

**Leaves** no longer get bumps from Surface Detail: their cut edges made them blink.

**Grass** (`grass_logic.h`, `native_grass.cpp`). Clumps stand on level ground whose own texture is green there,
in the ground's colour, not under water, on a path laid over it or close under a rock. They are made a few
squares a frame and kept. A blade is never thinner than a pixel, takes the ground's colour far off, and shrinks
into the ground at the edge. The nearest people bend it. A town's square holds thousands of triangles, so each
is asked by small parts of itself, and only the squares in reach are gone through: Mariglenn's took 3 to 27 ms
a frame before that and take under 0.1 ms now.

**Water** has finer waves near by, which rest where a pixel holds more than one; glints; a line at the shore.
**Metal** looks one way for what it mirrors. **Fires** (`src/scene_fires.cpp`) are the game's own list, flames and the
swirls a bonfire is made of: at most
four, by turns and never at once. The place already has their glow painted on, so they light only people, and
people throw a shadow into it. Who stands near is handed over (`peopleByFires`), and a shadow is looked for only
where someone stands between the spot and a fire: without that it cost 3.7 ms by a bonfire. **Sky**: one sheet of clouds is seen above and throws the shadows; none on a
dark sky. Birds not in story scenes (`life_logic.h`).

**A fuller world.** Each effect has four levels (OPTIONS.md); an older settings file's level is carried over
(`detail_logic.h levelForOlder`). Mossy ground grows low plants where it is green. Leaves climb steep parts that
are green, and on the walls marked as old also in patches where the stone is bare, in the light of the wall
(`GrassGround::climbers`); none on a stair. Vines hang from some. A tile keeps at most 1500 of them.
Seventeen textures taken for water by their colours were cliffs, a boat, ice and far scenery: looked at by eye.
`RG_KIND_LOG` lists each texture's hash and how green it looks in the place.

**The stop at the first start.** The surface pass made its setups when first drawn, up to 2.4 s in one frame.
One background thread makes them from the start on now, and until one is ready its piece goes without. The
longest frame of a cold start went from 2392 to 261 ms.

**To try numbers.** `looktune <name> <number>` in the running game's script; `RG_GRASS_LOG`, `RG_FIRE_LOG`.

**Which side a wall is seen from.** The game draws many walls from their front alone, and leaves on the back of
one hung in the air. The strip's own facing test tells the front (`grass_logic.h frontOf`); `RG_GRASS_LOG` counts
fronts right and wrong (22695 and 132 at the waterfall). Climbing leaves also shrink away within 5.5 m of the camera.

**A trip within one area** (`place_logic.h leaderTrip`). Mariglenn's castle hall and its plaza are both area 600, so
what was kept of the hall threw its shadows on the plaza. The leader standing elsewhere all at once now counts
as a new place.

**The mirror's setups** are made in the background too: the first water in view stopped a first start for 0.9 s.
The longest frame of a cold start is 275 ms with that, while loading.

**The sound's freeze**, found on the way: patch 0061 (`patches/README.md`).

**Checked** on 2026-12-26 on an RTX 3050 laptop at 5x. 315 unit tests and `RG_SELFTEST=all` pass; `RG_PIECES=check`: 731,960
pieces, 0 differ. 36 stops at High after the sound fix (31 places, five of them empty sky): 51 to 60 FPS, no sound
timeout. The broad leaves were redrawn after that and seen at four places. Ultra: 47 to 60 before the last savings, 54 to 60
at eight places after. Blinking, on against off, standing, turning and running: plants the same within the
measure's spread. Two battles, four story scenes, saving, loading, maps, menus and the Factory opened as before.
Not checked: night, the target cursor at 60, birds, butterflies and sparks close up, other graphics cards.

**For Gemini review.** (Since changed: grass is drawn before the first light laid over the scene; next section.) Fire
shadows are found in the picture: someone out of view throws none. Water that writes its own depth has no shore
line. It is not known whether the game still gives a sun at night; the clouds go by how bright the sky is.

## Depth and rounder shapes

Written and run 2026-12-26, after the new look. Asked for: less flat, less blocky, without new textures or models.

**Round Shapes** (`round_logic.h`, setting `rounder_shapes`). Each triangle whose corners face different ways is cut
into smaller ones, and the new corners are moved out onto the curve those ways describe. A straight edge's new corners are
exact copies of the nearest old one, and a flat triangle is drawn as it was, to the bit: other layers lie on it at the
same depth. An open end stays straight. Scenery runs that really bend and are wholly before the camera are cut on the
GPU's copy; the rest is left alone. Every corner also gets the surface's smooth way, kept in the detail picture's green and blue.

**Light by the way a thing faces** (`scene_finish.frag form()`, level of Surface Detail). The game lights places by painted
corner colours, mostly alike all round. Level ground keeps that light; what faces the sun gets more, what faces away a
little less, edges catch light and corners lose some. The sun is always taken from a middling height, or a noon sun would
darken every wall. Dark places are hardly touched. Leaves are cards, so theirs goes by depth: what is behind its
neighbours is darker. With Occlusion on High there is a second, wide shade (3.2 m). Fires light walls and gear by the way they face.

**People in leaf shade.** Sun Shadows drew hard dark patches on faces; on people the shade is soft now (`shadedPerson`).

**Grass** is drawn before the first light laid over the scene, so a transporter's beams are no longer cut out by blades.
**Ivy** has the outline of a leaf, veins, and a green of its own in the wall's light: on bare bark it was grey and hard.

**Checked** on an RTX 3050 laptop at 5x, High: 325 unit tests, `RG_SELFTEST=all`; `RG_PIECES=check` 798,103 pieces, 0 differ (before
the ivy and the last strength); a tour of 36 places on against off (before the last tuning). Speed with everything of this section on / off:
51.5 / 55.3, 55.0 / 58.8 and 59.2 / 59.9 FPS at three places, measured before the last strength, which changes numbers only.
Blinking at three places, on against off: the same within the measure's spread.

**For Gemini review.** People drawn by another program than the usual two, or in their first two frames, are not rounded.
(A column in one piece with open ends is round since; next section.) The light by facing uses one sun way for indoors too.
The strengths (`kForm`) were judged by eye at a handful of places.

## Living world, lamps and motion blur

Written and run 2026-12-26 and 27. Asked for: something small of its own in every region and dungeon, lamps that light
people, motion blur, and the small faults seen on the way.

**Living World** (`living_logic.h`, `native_living.cpp`, setting `living_world`). A table goes from the map's block to what
the place has: motes, spores, embers, petals, dust, drips, steam, paper, animals, wandering lights, and a tint and mist of
its own. Each is worked out from the clock and its number, so nothing is kept from frame to frame. Steam rises from
grates the game draws, drips fall by water, lights and lamps light people as fires do. Animals keep out of story scenes. The tint and the
mist are part of the last step (`scene_finish.frag misted()`).

**Lamps** (`src/scene_fires.cpp`, `src/texture_glows.inc`, level of Fire and Lamps): spots the game marks and glows it paints.

**Motion Blur** (`scene_blur.frag`, `blur_logic.h`, setting `motion_blur`): the way each pixel came since the last frame, from
depth and the camera alone. People stay sharp. A cut or a jump has none, and a camera at rest costs nothing.

**Round Shapes** also rounds pillars in one piece and small balls (a sphere is fitted to their corners; one side may be
missing). A corner that is not a number had made it write past its own memory: a rare crash, fixed, with a test.

**Also**: broad plants are no longer flat stars; our plants follow the map's light at night; ivy leaves no leaf alone;
the Pause screen shows the controller's own button (`src/prompt_regions.cpp`).

**Speed.** The rounded edges' light skips spots that face the same way, the mist its finer banks where thin, and a wandering light
looks for no shadows. On / off for this section, High at 5x, a hot laptop RTX 3050: 59.9 / 60.0 (labyrinth), 58.8 / 59.5
(castle), 50.9 / 52.6 (jungle), 51.9 / 54.7 (Vedan). Five more places before the last saving: 1 to 2.2 FPS less with it on.

**Checked**: 336 unit tests, `RG_SELFTEST=all`; `RG_PIECES=check` 539,055 pieces, 0 differ (before the last speed changes); 41 places on
against off, before the last strengths, and twelve again after; two story scenes and a battle. A cold start's longest
frame is 294 ms. Blinking, on against off: one of 48 measures was higher at first (the castle, standing: 0.03% of
the picture), the rest alike.

**For Gemini review.** Not seen in the game: lizards, rats, bats, dragonflies and moths where they live (the log places them), and
a real night. Motion blur over a cut was not looked at, only unit-tested (`a_cut_is_no_motion`). The tints were judged by eye.
