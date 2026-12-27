#pragma once

// Surface Detail (Rogue Galaxy: added; native_mesh.frag DQ8_DETAIL, drawn by native_meshes.cpp
// drawSurface): fine grain, and bumps read out of the texture's own light and dark, on the
// scenery. The surface pass writes one number a pixel, what the picture is multiplied by
// there, and scene_finish.frag lays it on the surface under the game's fog. The scene's own
// draws are untouched. The shaders do the same sums as the functions here, which the tests
// check (tests/test_detail.cpp). The method follows rac-rs's detailfx (AsobiCodes, GPL-3.0).

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dq8::gfx::native::logic
{

// 0 off, 1 the grain, 2 the grain and the bumps.
constexpr int kDetailOff = 0, kDetailGrain = 1, kDetailBumps = 2;
constexpr int kDetailDeep = 3;  // whole stones, frames and ledges, and dark grooves
constexpr int kDetailShade = 4; // which throw small shadows

// How far the detail reaches, in the game's units (20 to a metre): there to `near`, gone by `far`.
constexpr float kGrainNear = 200.0f, kGrainFar = 600.0f;
constexpr float kBumpsNear = 600.0f, kBumpsFar = 1800.0f;
// How much the bumps may darken or brighten.
constexpr float kBumpsMost = 0.55f;

inline float smoothly(float from, float to, float x)
{
    const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// How much of the grain is left where a pixel is `cells` of it wide: finer than about two pixels
// a cell it would only shimmer.
inline float grainLeft(float cells)
{
    return 1.0f - smoothly(0.35f, 0.6f, cells);
}

// How much of the bumps is left at `texels` of the texture to a pixel: none where the texture
// itself shimmers, nor where one texel is so large that its bump is a blot (`finest`).
inline float bumpsLeft(float texels, float finest)
{
    return smoothly(finest, 2.0f * finest, texels) * (1.0f - smoothly(1.5f, 3.0f, texels));
}

// A number of a place on the grain's lattice, -1 to 1, the same on every GPU: whole numbers only.
inline float latticeNoise(int32_t x, int32_t y)
{
    uint32_t h = uint32_t(x) * 0x9E3779B1u ^ uint32_t(y) * 0x85EBCA77u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return float(h >> 8) / 8388607.5f - 1.0f;
}

// The same between the lattice's places, smoothly.
inline float valueNoise(float x, float y)
{
    const float bx = std::floor(x), by = std::floor(y);
    float wx = x - bx, wy = y - by;
    wx = wx * wx * (3.0f - 2.0f * wx);
    wy = wy * wy * (3.0f - 2.0f * wy);
    const int32_t ix = int32_t(bx), iy = int32_t(by);
    const float a = latticeNoise(ix, iy), b = latticeNoise(ix + 1, iy);
    const float c = latticeNoise(ix, iy + 1), d = latticeNoise(ix + 1, iy + 1);
    const float top = a + (b - a) * wx, bottom = c + (d - c) * wx;
    return top + (bottom - top) * wy;
}

// The light the bumps are judged by, for a way `n` the surface faces: some from everywhere, the
// sun's (`l`, the way to it) and a little from the eye (`v`). The sun's goes round to the far side,
// weaker, or a wall in its own shade, which is most of them, would stay flat.
inline float bumpLight(const float n[3], const float l[3], const float v[3])
{
    const auto dot = [](const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    const float round = 0.5f + 0.5f * dot(n, l);
    return 0.35f + round * round + 0.2f * std::max(dot(n, v), 0.0f);
}

// What a bump makes of the light the surface has as the game drew it: 1 where it leans no way.
inline float bumpFactor(const float leaning[3], const float flat[3], const float l[3], const float v[3])
{
    return std::clamp(bumpLight(leaning, l, v) / bumpLight(flat, l, v), 1.0f - kBumpsMost, 1.0f + kBumpsMost);
}

// A slope of the texture's brightness without its noise: a small step goes, an edge stays.
// `noise`: the step half of which is left.
inline float slopeKept(float slope, float noise = 0.04f)
{
    return slope * slope * slope / (slope * slope + noise * noise);
}

// What a groove makes of it: `close` how bright the texture is right round here, `wide` further
// round. Lower than what is round it, it is darker, more than what stands out is lighter.
inline float grooveFactor(float close, float wide, float strength)
{
    const float by = slopeKept((close - wide) / std::max(wide, 0.15f), 0.06f);
    return 1.0f + strength * (by < 0.0f ? by : 0.4f * by);
}

// The factor as the picture of it holds it, 8 bits: 128 is exactly 1, nothing changed.
inline float detailStored(float factor)
{
    return std::clamp(factor * (128.0f / 255.0f), 0.0f, 1.0f);
}
inline float detailRead(float stored)
{
    return stored * (255.0f / 128.0f);
}

// On the surface alone, the fog's share left as it was: f from 0 (all fog) to 1 (none).
inline float detailed(float c, float fog, float f, float factor)
{
    return std::clamp(c + (factor - 1.0f) * (c - (1.0f - f) * fog), 0.0f, 1.0f);
}

// The way the light comes, going slowly to a new one: walking in under a roof the bumps must not
// turn over at once. `known`: `now` holds one already.
inline void easeWay(float now[3], const float to[3], bool known, float share)
{
    float next[3], length = 0.0f;
    for (int i = 0; i < 3; ++i)
    {
        next[i] = known ? now[i] + (to[i] - now[i]) * share : to[i];
        length += next[i] * next[i];
    }
    length = std::sqrt(length);
    for (int i = 0; i < 3; ++i)
        now[i] = length > 1.0e-3f ? next[i] / length : to[i];
}

// Surface Detail for a settings file from before it: with the look the player has. Low and
// Classic, which have none of the effects, stay without it.
inline int detailForOlder(uint32_t resolution, int occlusion, bool reflections, bool shadows)
{
    if (occlusion == 0 && !reflections && !shadows)
        return kDetailOff;
    return resolution >= 4u ? kDetailBumps : kDetailGrain;
}

// The same for each effect's levels, Off to Ultra: Medium's to a PC that draws at 2x, High's from 4x on.
inline int levelForOlder(uint32_t resolution, int occlusion, bool reflections, bool shadows)
{
    const int kind = detailForOlder(resolution, occlusion, reflections, shadows);
    return kind == kDetailOff ? 0 : kind == kDetailGrain ? 2 : resolution >= 6u ? 4 : 3;
}

} // namespace dq8::gfx::native::logic
