# Effects plan: step 2 report

Date: 2026-12-20. Branch `dev`. The plan is `effects-audit.md` (project files). Steps 0 and
1 are reported in this file's earlier version (commits 8553beb and 41bf1cc).
Status: written, compile-checked and unit-tested here. Not run in the game.

## 1. Files changed, and how the surface pass is wired

Two commits:
- **731ec01:** the surface pass itself (the renderer side).
- **9f2f0ea:** the effects take its normals (the finishing side).

**What the surface pass is.** At the scene's end, the scene's solid model draws are drawn
once more. Each one reuses exactly what drawMeshes drew it with:
- the same vertex uniforms, copied byte for byte;
- the same material uniforms and texture bindings;
- the same scissor, viewport and vertex code.

The depth test is **EQUAL** against the scene's own depth, with no depth write. So a pixel is
written only where that draw made the depth the scene kept.

It writes a picture the size of the scene (RGBA8):
- **rg:** the triangle's normal in the world, packed (octahedral);
- **b:** the game's fog factor (1 = no fog);
- **a:** flags: bit 0 valid, bit 1 shiny, bit 2 caster.

A pixel no replayed draw made stays 0. There, every effect keeps today's normal from the depth.

**The flow in one frame:**
1. `drawFrame`: if the pass is wanted (`Look.surface`), the records are cleared and turned on.
2. `drawMeshes`: each draw that may be replayed is recorded as it is drawn: its uniforms,
   bindings, scissor and variant, plus its model matrix moved to the camera's eye.
3. At the scene end, `finishScene` calls `drawShine`, then the new `drawSurface`. The picture
   goes out in `SceneEnd.surface`.
4. `sdlgpu_backend.cpp finishPasses` binds it in the occlusion, light and finish passes, with
   `surfaceOn = 1`. Without it, a dummy texture is bound and `surfaceOn = 0`.
5. Each of those shaders replaces its depth normal with the surface normal, only where the
   surface pixel is valid. The normal is turned into the view by the view's own axes.

**Which draws are replayed** (`surface_logic.h replays`, tested):
- the draw has a model and a camera;
- it writes depth, into a pass that has the scene's depth target;
- its target is the scene's size;
- it is not the redrawn map;
- a draw that reads a target's picture or the destination alpha is replayed only if it
  discards nothing. A later draw may replace that picture, so its discards could differ.
  (Its textures are swapped for the white texel, since nothing it writes depends on them.)

**The alpha cutout** (the corrected rule from 2026-12-19). The fragment shader is the scene's
own `native_mesh.frag` with `DQ8_SURFACE`:
- every discard is the scene's: the texture fetch and filtering, `material.test`, TEXA/AEM,
  the destination alpha test, the weighted-blend step discard;
- the same SOLID (no discard) and READS variant as the draw used;
- the colour is still worked out, then replaced at the very end by the surface data.

**Files:**

| File | Change |
|---|---|
| `src/gfx/native/surface_logic.h` (new) | `replays`, `octEncode`/`octDecode`, `facingNormal`, `fogFactor`, `inView`, `degreesApart` |
| `src/gfx/native/shaders/native_mesh.vert` | `DQ8_SURFACE`: a `world` matrix after the scene's uniforms, and an `outWorld` output |
| `src/gfx/native/shaders/native_mesh.frag` | `DQ8_SURFACE`: derivatives of `inWorld` before any discard; the surface data written last |
| `src/gfx/native/native_meshes.cpp` | records in `drawMeshes`; `drawSurface`; the call in `finishScene`; release |
| `src/gfx/native/native_pipeline.h` | `Look.surface`, `SceneEnd.surface`, `SurfaceRecord`, the pass's members |
| `src/gfx/backends/sdlgpu/sdlgpu_window.h` | `surfacePass` option; views `normals`, `normalgap`, `fog`; `g_surfaceDraws` |
| `src/gfx/backends/sdlgpu/sdlgpu_backend.cpp` | `finishPasses` binds the picture and sets `surfaceOn`; `lookNative` asks for the pass |
| `src/gfx/backends/sdlgpu/sdlgpu_display.cpp` | the scene passes take 2, 5 and 8 samplers |
| `shaders/scene_ao.frag`, `scene_light.frag`, `scene_finish.frag` | the surface sampler (before the sun's map); the normal replaced where valid; views 11-13 |
| `src/ui/ui_settings.cpp` | `effects_surface_pass` read and written, default 1 |
| `src/ui/ui_pages.cpp` | "Surface draws" in the Shift+F3 panel |
| `CMakeLists.txt`, `cmake/Dq8Shaders.cmake` | the `SURFACE` shader option and its 7 variants |
| `tests/test_surface.cpp` (new), `tests/CMakeLists.txt` | 5 tests |

(Paths above `tests/` are under `thirdparty/dq8-gfx/`.)

**The off switch.** In `settings.ini`, under `[display]`:

```
effects_surface_pass = 0
```

That gives today's picture: no records, no pass, and every effect takes its normal from the
depth by the same sums as before. It has no menu row: it is a way back, not an option to play
with. (A kSettings line needs a menu row, which the Play Style test checks, so none was added.)

**The new views** (Insert goes on to them after `gates`):
- **11 normals:** the surface normal in the view as colour. Black where the pass has nothing.
- **12 normalgap:** the angle between the surface normal and the depth normal. Black = they
  agree, mid grey = 5 degrees, white = 10 or more. Black where the pass has nothing.
- **13 fog:** the fog factor, white = no fog. Red where the pass has nothing.

**Not changed:**
- the scene's own draws, pipelines and shaders. The scene's `native_mesh.vert` and all 12
  `native_mesh.frag` builds compile to the same SPIR-V as before, byte for byte;
- every settings row and toggle;
- steps 0 and 1;
- the 8 plan-text files of 7b51a51 (diff empty), `settings_list.cpp`, `play_style_logic.h`;
- the Toady fix, Exchange Points, menus, gameplay, the GS renderer's path.

## 2. Test, shader, compile and diff results

- **Unit tests:** `tests/test_surface.cpp`, 5 new tests:
  1. which draws are replayed;
  2. the packing round trip at 8 bits: under 1.5 degrees everywhere checked (measured worst
     0.95 degrees over 531,440 directions; axes 0.23 degrees);
  3. the normal is the triangle's own and faces the eye; a sliver gives none;
  4. the fog factor as the scene applies it;
  5. a world normal in the view.
- **Full suite:** `rg_tests` 206 tests, 206 passed, 0 failed (201 before, plus the 5). Built
  with the suite's strict warnings, none shown.
- **glslangValidator 11:15.1.0:** 23 builds, all clean:
  - `native_mesh.frag`: the 12 scene variants and the 6 surface variants;
  - `native_mesh.vert`: scene and surface;
  - `scene_ao.frag`, `scene_light.frag`, `scene_finish.frag`.
- **Same SPIR-V:** the scene's vertex shader and all 12 fragment variants are byte for byte
  as before. The surface vertex shader's `main` is the scene's instruction for instruction,
  with only the `outWorld` lines after it, and `gl_Position` keeps its `Invariant`.
- **Compile checks** (clang++ `-std=c++20 -fsyntax-only -DIMGUI_DISABLE_OBSOLETE_FUNCTIONS
  -Wall -Wextra`, the game's include paths):
  - `native_meshes.cpp`, `sdlgpu_backend.cpp`, `sdlgpu_display.cpp`, `ui_pages.cpp`,
    `ui_settings.cpp`, `src/scene_surfaces.cpp`, `src/scene_blur.cpp`: the output is the same
    before and after (45 lines, line numbers aside: stb_image and u8path warnings, and the
    2 known `SDL_GPU_BLENDFACTOR_SRC1_*` errors from this machine's unpatched SDL).
  - With SDL's header patched as your build patches it, `native_meshes.cpp` is clean.
- **Diff scope** (41bf1cc..9f2f0ea): 17 files, +801 / −24.
  - Every removed line is one replaced: uniform array sizes, sampler counts and lists, the
    sun map's binding number, the views list, `finishPasses`' last parameter and the CMake
    option list.
  - No test was removed or loosened: the only change to existing test files is one added line
    in `tests/CMakeLists.txt`.

## 3. For Gemini review

### The EQUAL depth test

1. **Same position, bit for bit.**
   - The vertex uniforms are the bytes `drawMeshes` pushed (`clip` and `depthRow` made in
     double with the draw's `depthScale`, `depthLimit`, `target.w`), not computed again.
   - The vertex code before `gl_Position` is the same SPIR-V, and `gl_Position` is `Invariant`
     in both modules.
   - The same viewport, the same depth clamp (`enable_depth_clip = false`), no depth bias on
     either.
2. **EQUAL, no write, no epsilon.** A fragment passes only where this draw left the final
   depth. Coplanar layers (terrain layers, a decal on a wall) pass together and share one
   plane, so one normal. The last one drawn wins, as in the scene.
3. **GPU rounding.** Invariance across two pipelines is what depth pre-passes rely on. Two
   risks:
   - A driver may compile the two modules differently in spite of `Invariant`.
   - On D24 (used only where D32F is missing) the stored depth is quantised. The same value
     still rounds the same way, so EQUAL holds there too.

   If a GPU misses, the symptom is black specks or rows in the `normals` view on solid
   ground, and the "Surface draws" count is normal. A missed pixel falls back to the depth
   normal: it is never wrong data, only less of the new one.
4. **Cutouts.** The discard code is the scene's, with the same inputs, so a leaf's clear texel
   is lost in both. Most clear texels fail EQUAL anyway, since what is behind holds the depth.

### The normal

- n = normalize(cross(dFdx(P), dFdy(P))), P = the world position relative to the camera's
  eye, interpolated with perspective. It is exact per triangle: no depth guessing.
- It is turned to face the eye: dot(n, −P) > 0.
- If |cross| ≤ 1e-12 · max(|P|², 1) (a sliver seen edge on), the pixel is not valid and the
  depth normal is used.
- Packing: octahedral, xy / (|x| + |y| + |z|), folded for z < 0, then × 0.5 + 0.5 at 8 bits.
  Measured worst error 0.95 degrees.
- In the finishing passes: n_view = (n · right, n · down, n · ahead), with the view's axes as
  drawn (`asDrawn`), then turned to face the eye again.

### The 3-spot check, under 5 degrees

View 12 (`normalgap`) shows the angle between the surface normal and today's depth normal:
grey level = angle / 10 degrees, clamped. So 5 degrees = 50% grey (RGB about 128).

On **flat ground**, at 3 spots, the mean grey must stay under about 128. Measured from your
F12 pictures:
- the Zerard plaza floor;
- the Salgin canal pier;
- the Burkaqua temple floor.

Expect:
- near black on flat floors and walls;
- white only at edges and on people, where the depth normal is the rough one.

### Fog factor (for step 3)

- f = clamp(floor(vertex fog), 0, 255) / 255 where the material has fog, else 1. It is the
  same truncation `native_mesh.frag` uses for its fog mix.
- Step 3 (fog undo) is unchanged from the earlier report: the multiplying effects use
  c' = (1 − f)·F + k·(c − (1 − f)·F), and the adding ones use ŝ clamped with f ≥ 0.08.
  Nothing in step 2 uses f yet. It is only shown in view 13.

### Cost (unconfirmed)

- A second vertex submit of the solid draws, plus one RGBA8 target. The estimate is 0.5 to
  1.5 ms at 5x.
- CPU: one copy of about 450 bytes per draw while the pass is on.
- `effects_surface_pass = 0` costs nothing.

## 4. What to film and photograph after step 2

Build `dev` first (close the game):

```
cd C:\RGRecomp\recomp
git fetch --no-tags dorgenark dev
git merge --no-edit FETCH_HEAD
powershell.exe -ExecutionPolicy Bypass -File C:\RGRecomp\build.ps1
```

In the game:
- **Insert** goes to the next view, **Shift+Insert** back.
- **Shift+F3** shows the view's name and "Surface draws" (a number means the pass runs; "off"
  means it does not).
- **F12** takes the screenshot.

Take these:

1. **Zerard plaza floor, under the awning:** one F12 each of **off**, **normals**,
   **normalgap**, **occlusion**. Keep Shift+F3 open on one of them.
2. **Salgin canal pier:** one F12 each of **normalgap** and **fog**. Then a 20 s video with the
   view **off**, turning the camera all the way round.
3. **Burkaqua temple floor:** one F12 of **normalgap**, and one with the view **off**.
4. **Speed:** at the canal pier, two runs with the view **off**:
   - first as it is;
   - then with `effects_surface_pass = 0` in `settings.ini` under `[display]` (close the game,
     change it, start it again).
   Tell me the FPS of each, at 5x and Draw Distance 200%.
5. **Anything metal close up** (a weapon in a story scene, or a shiny wall): one F12 with the
   view **off**. Its mirror now takes the triangle's own lean.

Also tell me:
- if anything looks different with the view **off** that should not: occlusion, soft light
  and metal should look the same or cleaner, never broken;
- if any view shows black specks or rows on flat ground.

Put `effects_surface_pass = 0` back to 1 (or remove the line) after the speed run.
