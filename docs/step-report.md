# Effects plan: steps 0 and 1 report

Date: 2026-12-19. Branch `dev`. The plan is `effects-audit.md` (project files).
Status: written, compile-checked and unit-tested here. Not run in the game.

## 1. What changed

**Target check (done before any edit)**
- Repo: `github.com/DahSidiAbdallah/dorgenark`.
- Branch: `dev`. Local HEAD was c830879, the same as the remote `dev`.
- The CMake project is `Dorgenark` 0.7.0 ("Rogue Galaxy (PS2) static recompilation").
- `thirdparty/dq8-gfx` is part of this repo (not a submodule). It is built by
  `add_subdirectory(thirdparty/dq8-gfx)` when `RG_GS_SDLGPU` is ON, which is the default.
- So Dorgenark with dq8-gfx is the active target.

**Step 0, commit 0d499fa: stuck-shadow fix for c830879**

The problem: c830879 drops a kept caster only when "the game drew that object somewhere
else". That needs `MeshDraw::object`, which nothing ever fills. So a door that opened kept
its closed shadow for the whole place.

Files and functions:
- `thirdparty/dq8-gfx/src/gfx/native/standing_logic.h` (new):
  - `sphereInView`
  - `samePose`
  - `KeptSight`, `KeptCount`
  - `letGo`
- `thirdparty/dq8-gfx/src/gfx/native/native_meshes.cpp`:
  - `Renderer::keepStanding`
    - The cache key is now shape first (vertex positions and UVs, texture, vertex count),
      then the pose. Each kept caster stores its shape.
    - A kept caster that is not drawn this frame is **let go** when either:
      - **moved:** its centre is in view and the same shape is drawn within
        max(2 × radius, 50) in another pose, with none in its own pose, for 2 frames in a row
        (a door turned on its hinge); or
      - **gone:** its whole sphere is in view, its centre is within 20 m of the camera, and it
        is not drawn for 90 frames in a row.
    - Out of view, behind or above the camera: kept, as before.
    - When the store is full, later draws are still marked as seen (it used to `break`).
      This way a full store can't make a drawn caster look missing.
    - `RG_KEPT_STAY=1` turns the new rule off and keeps c830879's behaviour exactly.
  - `Renderer::drawSun`: stores the caster counts for the stats panel. The `RG_SUN_ALONE` log
    line now also shows "let go".
- `thirdparty/dq8-gfx/src/gfx/native/native_pipeline.h`: `Standing` gained `shape`,
  `movedFor` and `goneFor`.
- `thirdparty/dq8-gfx/src/gfx/backends/sdlgpu/sdlgpu_window.h`: the counters
  `g_castersDrawn`, `g_castersKept`, `g_castersNeeded`, `g_castersLetGo`.
- `tests/test_standing.cpp` (new, 7 tests) and one line in `tests/CMakeLists.txt`.

**Step 1, commit 2407ec6: debug views, off unless chosen**
- `sdlgpu_window.h`: the `EffectsView` list, plus `g_effectsView` and `effectsViewName`.
- `sdlgpu_backend.cpp`:
  - `nextEffectsView` and `watchEffectsView`: `RG_EFFECTS_VIEW` (a name or a number) is read
    at the start. In the game, **Insert** goes to the next view and **Shift+Insert** back.
    The watch is started from `lookNative` and `finishScene`.
  - In `finishPasses`, the view is sent in `clock.w`, the slot `RG_SUN_ALONE` already used.
- `shaders/scene_finish.frag`: new `effectsView()` and `waterUnder()`. `main` calls
  `effectsView` only when `clock.w > 0`. View 1 is exactly the picture `RG_SUN_ALONE` showed
  before.
- `thirdparty/dq8-gfx/src/ui/ui_pages.cpp`, `Overlay::drawStats`: the Shift+F3 panel gained
  an "Effects" section with the view name and the caster counts.

The views, in Insert order:

| # | Name | Shows |
|---|---|---|
| 0 | off | the normal picture |
| 1 | sun | room (red), shadow (green), shafts (blue): the old `RG_SUN_ALONE` picture |
| 2 | occlusion | ambient occlusion |
| 3 | room | how much sun shadow each pixel may take |
| 4 | shadow | the sun shadow alone |
| 5 | sunmap | fine box green, wide box blue, off both red, darker in shadow |
| 6 | shafts | the light shafts |
| 7 | bounce | the soft light |
| 8 | shine | what mirrors |
| 9 | water | where a water level lies (cyan) |
| 10 | gates | the whole-frame gates: sun seen (red), roof share (green), not blown out (blue) |

**Not changed:** every settings row, toggle and fallback, and the settings file. The 8 files
restored in 7b51a51 (diff against 7b51a51 is empty), the Toady fix, Exchange Points, menus,
gameplay and step 2 onward. `RG_SUN_ALONE`, `RG_SHINE_ALONE` and `DQ8_GFX_SHOW_SHADE` behave as
before.

## 2. Unconfirmed assumptions and risks

- **No game object id.** The shape (vertices, texture, count) stands in for the object.
  - Identical props side by side: if one is plainly in view but culled while its twin nearby
    is drawn, it could be let go by mistake. It comes back 4 frames after it is drawn again.
  - A kept caster that is fully in view and within 20 m, but hidden behind a wall by the
    game's occlusion, is let go after 1.5 s. Its shadow returns 4 frames after you see it
    again.
- **The in-view test** assumes the game's projection gives -w..w clip space, as the existing
  `meets()` test already assumes.
- **Store space.** A let-go caster's space in the kept-caster store is not reused until the
  next place, so a busy place may fill the store sooner. When it is full, nothing new is kept
  (as before).
- **Normal play does change in one way:** stuck shadows of moved or removed things now go.
  That is step 0's purpose. With the view off, step 1 changes nothing.
- **The Insert key** could clash if the player bound Insert to a pad button. The default
  bindings don't use it.
- **A view shows nothing if its effect is off** (for example, `shadow` needs Sun Shadows on
  and the native renderer).
- **Two changes from the written plan:**
  - The view is chosen by `RG_EFFECTS_VIEW` and the Insert key, not by a settings-file key,
    so the settings file stays as it is. F1 and the other F-keys were all taken.
  - The "casters" view is counts in the Shift+F3 panel, not casters drawn in colour.
- **Not run in the game.** "Written, compile-checked and unit-tested here" is all this report
  claims.

## 3. Test and build results

- **Unit tests:** `tests/test_standing.cpp`, 7 new tests: sphere in view, same pose, kept out
  of sight, moved let go, drawn never let go, gone after 90 frames, the count starting again.
- **Full suite:** `rg_tests` 201 tests, 201 passed, 0 failed (it was 194 before, plus the 7).
  Built with the suite's strict warnings and no warnings.
- **glslangValidator 11:15.1.0:** `scene_finish.frag` OK; `scene_light.frag` and
  `scene_ao.frag` OK (unchanged).
- **Compile checks** (clang++ `-std=c++20 -fsyntax-only -DIMGUI_DISABLE_OBSOLETE_FUNCTIONS
  -Wall -Wextra`, the game's include paths):
  - `sdlgpu_backend.cpp`, `ui_pages.cpp` and `native_meshes.cpp`: the same output before and
    after (38 lines). For `ui_pages.cpp` that means stb_image and u8path warnings only.
  - `native_meshes.cpp` shows 2 errors here, `SDL_GPU_BLENDFACTOR_SRC1_*`. They come from
    this machine's unpatched SDL, not from the change.
  - Your build is not affected: it fetches SDL `release-3.2.24` and applies
    `cmake/patches/sdl3-dual-source-blend.patch`, which adds those names
    (`thirdparty/dq8-gfx/CMakeLists.txt:20-42`). The two lines date from 083a8b0
    (2026-12-12), and your PC has built them since.
  - **Troubleshooting, only if build.ps1 fails with `SDL_GPU_BLENDFACTOR_SRC1_ALPHA`** (the
    patch was not applied to a cached SDL):
    1. Close the game.
    2. Delete `sdl3-src`, `sdl3-build` and `sdl3-subbuild`, usually under
       `C:\RGRecomp\recomp\build\game\_deps\`.
    3. Run build.ps1 again. It fetches and patches SDL again. Nothing else needs touching.
  - `src/scene_surfaces.cpp` and `src/scene_blur.cpp`, which include the changed header:
    clean.
- **Diff scope** (c830879..HEAD): 9 files, +413 / −11. The removed lines are only the ones
  replaced: the `clock.w` comment and its use, the old key order, `break` → `continue`, and
  the log line.
  - The diff against 7b51a51 for the restored plan-text files, `settings_list.cpp`,
    `play_style_logic.h` and `ui_settings.cpp` is empty.
  - No test was removed or loosened: the only change to existing test files is one added
    line in `tests/CMakeLists.txt`.

## 4. For Gemini review

### Step 2: the surface pass (not built yet)

**What:** a second pass after the scene, modelled on `drawShine`. It re-draws the scene's
solid model draws into an RGBA8 target the size of the scene:
- RG: the octahedral-packed view-space normal;
- B: the game's fog factor;
- A: flags (bit 0 valid, 1 shiny, 2 caster, 3 skinned).

**Avoiding z-fighting, by construction:**
1. Reuse the scene's own vertex shader (`m_meshVertex`, which has `invariant gl_Position`).
   Feed it the exact same uniforms `drawMeshes` builds: `clipAndDepth`, `depthRow` made in
   double with the draw's `depthScale`, `depthLimit`, and the `target.w` half-pixel shift.
   Position and depth are then bit-identical to the scene's.
2. Depth test **EQUAL** against the scene depth, depth write off. A fragment passes only
   where this draw made the final depth. There is no bias and no epsilon.
3. Same draw order as the scene. Coplanar layers (terrain layers, decals) pass together and
   share one plane, so the normal is the same.
4. Decals (`depthScale` > 1) keep their own `depthScale` and pass where they won in the
   scene.
5. No `cullBack` on the surface pass. The producer already dropped what the game culled,
   exactly as for the scene.

**Alpha cutout, corrected 2026-12-19** (the first version of this report had it wrong).

The game's renderer does not discard a failing pixel when the draw has an alpha-fail mode
(ColorOnly, DepthOnly or RgbOnly). It sets `test.z = 0` (`native/native_meshes.cpp:1060`), and
such draws use the no-discard SOLID variant (`:984`). So those pixels write colour **and**
depth. The earlier rule, `depthWrite && (passed || ZbOnly)`, did not match that.

The rule now:
1. The surface fragment shader is a variant of `native_mesh.frag` (a `SURFACE` define).
   It keeps everything that decides a discard, exactly as the scene does:
   - the same texture and palette fetch and filtering;
   - `material.test` (compare, ref; discard only when `test.z ≠ 0`, `native_mesh.frag:314-315`);
   - `fixedTextureAlpha` and AEM (`:291-292`);
   - the destination alpha test (`:260-263`);
   - the weighted-blend step discard (`:334-335`);
   - the same DQ8_SOLID choice per draw.
   It gets the same uniforms `drawMeshes` builds for that draw.
2. The depth test is EQUAL. A clear texel of a leaf has the depth of what lies behind it, so
   the leaf fails there even before its discard runs. The discard copy is a second guard for
   surfaces that share one depth.
3. Any pixel whose final depth came from a draw the pass does not replay stays empty
   (A = 0) and keeps today's depth normal. So a halo at an edge cannot appear.
4. **Halo sources checked:**
   - no MSAA or alpha-to-coverage: no pipeline sets a sample count, so it is single-sample;
   - no depth bias on the mesh pipelines (only the sun map's, `native/native_meshes.cpp:1712`);
   - the half-pixel shift `target.w = 0.5 / scale` is the same value in both
     (`:1137`, `:1656`);
   - filtering on cutout edges: same inputs, same filter, so the same discard;
   - exact depth: the vertex shader is `invariant` and gets the same values, and the depth
     target is the scene's own D32F (D24 where D32F is missing, `:533-536`).
5. **Float rounding:** EQUAL depends on the GPU giving bit-identical depth for the same draw.
   That is standard for depth pre-passes, but if any GPU shows misses (holes in the surface
   buffer on solid surfaces, visible in the `normals` view), verify in the game before locking
   EQUAL in. Missed pixels only fall back to the depth normal; they are never wrong data.
6. Draws are left out when they are blended without writing depth, screen-space
   (`!hasModel`), a narrow view, or have depth test Always. Their pixels stay empty
   (point 3).
4. **Normal:** n = normalize(cross(dFdx(P), dFdy(P))), with P the perspective-correct
   view-space position. Flip n so that dot(n, −P) > 0.
   - If |cross| < 1e-12·|P|², mark the pixel not valid (a degenerate triangle) and let the
     finish pass use the depth normal.
   - Derivatives taken before any discard, as `native_mesh.frag` already does (`:245`).
5. **Packing:** octahedral, n.xy / (|x| + |y| + |z|), folded when z < 0, × 0.5 + 0.5. Error
   about 1° at 8 bits. Use RG16 if a check shows banding.
6. **Fog factor:** f = clamp(fog.x + fog.w × clip.w, fog.z, fog.y) / 255 for model draws,
   the vertex fog when `target.z ≠ 0`, and 1 when `material.fog` is off.
7. Sky, or anything never drawn: cleared to A = 0, and the finish keeps today's path there.
8. **Check:** the `normals` view. On flat ground, the mean angle between the surface normal
   and the depth normal must be under 5°, measured at 3 places.
9. **Fallback (kept):** `effects_surface_pass=0` (or the pass failing) returns to the depth
   normals, pixel for pixel as now.
10. **A flags:**
    - bit 0: valid
    - bit 1: shiny
    - bit 2: caster
    - bit 3: skinned
    - bit 4: other fog colour (step 3)
    - bit 5: no fog

### Step 3: fog undo (not built yet)

The game blends: c = f·s + (1 − f)·F, with f in [0, 1] (1 = no fog), s the surface colour and
F the fog colour (`native_mesh.frag:319`).

1. **Multiplying effects** (shadow factor k, AO factor k): needs no division, so a fog factor
   near zero is harmless.
   c' = (1 − f)·F + k·(c − (1 − f)·F)
   When f → 0, c' → c. When f = 1, c' = k·c (today's result).
2. **Adding effects** (soft light g(s)):
   ŝ = clamp((c − (1 − f)·F) / max(f, 0.08), 0, 1), then c' = c + f·g(ŝ).
   As f → 0 the term goes to 0 whatever ŝ is.
   Error: c is quantised by ±0.5/255, so ŝ is off by at most ±0.5/(255·0.08) = ±0.0245. That
   is weighted by f ≤ 0.08, so at most ±0.002 in c'.
3. **The clamp** on ŝ absorbs 8-bit rounding that makes c − (1 − f)·F slightly below 0 or
   above f.
4. **F** is one uniform per frame: the most common `fogColor` among this frame's fogged draws.
   - Each draw carries its own `MeshDraw.fogColor` and `material.fog`, so the replay knows
     per draw.
   - A draw whose fog colour differs from F writes bit 4 in the surface buffer. A draw with
     fog off writes bit 5.
   - The finish shader reads those bits and sets f = 1 there (no undo), which is today's
     behaviour.
   - Whether a frame ever mixes fog colours is **unconfirmed**.
   - Limit: where glass or a glow that writes no depth is laid over a surface, that pixel
     uses the surface underneath's f, not the glow's. Marking those too is possible later if
     the pictures show a problem.
5. **Fallback:** where the surface pass is not valid, or the material had no fog, f = 1, which
   is exactly today's result. The old distance fades (shadow 2200-3400, AO 900-1800, light
   1200-2200) stay as an option until your pictures show fog-weighted fades are right.

## 5. What to film and photograph before approving step 2

Build `dev` first (close the game):

```
cd C:\RGRecomp\recomp
git fetch --no-tags dorgenark dev
git merge --no-edit FETCH_HEAD
powershell.exe -ExecutionPolicy Bypass -File C:\RGRecomp\build.ps1
```

In the game, **Insert** goes to the next view and **Shift+Insert** goes back. Shift+F3 shows
the view's name and the caster counts. F12 takes the screenshot. The list is grouped by place:

1. **Zerard plaza, under the awning:**
   - A video, about 20 s, turning the camera all the way round with the view **off**.
   - The same video with the view on **sunmap**.
   - From one spot, one F12 each of: **off, occlusion, room, shadow, bounce, shine** (6 pictures).
   - One F12 with the Shift+F3 panel open after turning round, so the caster counts show.
2. **Any door or gate that opens in front of you** (Zerard if there is one):
   - A video with the view on **shadow**: stand facing it closed, open it, look for 3 s.
   - What to check: no shadow of the closed door is left.
3. **Burkaqua temple:**
   - A video turning the camera with the view **off**.
   - The same with the view on **gates**.
4. **Salgin canal:**
   - One F12 with the view **off**.
   - One F12 with the view on **water**.
   - A short video turning the camera with the view **off**.

Also say if anything looks different from before with the view **off**. Only stuck shadows
should differ.
