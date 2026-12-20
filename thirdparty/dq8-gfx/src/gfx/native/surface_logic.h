#pragma once

// The surface pass (Rogue Galaxy: added; native_meshes.cpp drawSurface, effects plan step 2):
// the scene's solid model draws drawn once more, with the same vertex shader and the same
// uniforms, at an EQUAL depth test, into a picture of what each pixel's own triangle is:
//   rg: the triangle's normal in the world, packed octahedrally (octEncode);
//   b:  the game's fog factor there (1 no fog, 0 all fog);
//   a:  flags (kSurfaceValid, kSurfaceShiny, kSurfaceCaster) over 255.
// A pixel no replayed draw made stays 0: the finishing passes keep their normal from the
// depth there, as before. The shaders (native_mesh.frag DQ8_SURFACE, scene_ao.frag,
// scene_light.frag, scene_finish.frag) do the same sums as the functions here, which the
// tests check (tests/test_surface.cpp).

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dq8::gfx::native::logic
{

constexpr uint32_t kSurfaceValid = 1u, kSurfaceShiny = 2u, kSurfaceCaster = 4u;

// What decides whether a draw of the scene is drawn again in the surface pass. A draw that
// leaves no depth of its own (a glow, glass, a draw that only blends) has nothing to meet at
// an equal depth; one in window space or without its camera is not a surface of the world.
// One that reads a target (a copy of the one it draws into, or another, which a later draw
// may grow and so replace) or the destination alpha could discard otherwise when drawn again:
// it is left out unless it discards nothing (`solid`). Left out, its pixels keep the depth's
// normal.
struct SurfaceDraw
{
    bool hasModel = false;
    bool camera = false;
    bool depthWrite = false;    // as drawn: the material the pipeline was made from
    bool depthAttached = false; // the pass had a depth target
    bool sameDepth = false;     // that depth target is the scene's
    bool map = false;           // the redrawn map's own shader
    bool readsCopy = false;     // a target's picture, or the destination alpha test
    bool solid = false;         // drawn with no discard
    bool sameSize = false;      // its target is the scene's size (people's layer, as a rule)
};

inline bool replays(const SurfaceDraw &d)
{
    return d.hasModel && d.camera && d.depthWrite && d.depthAttached && d.sameDepth && !d.map && d.sameSize &&
           (!d.readsCopy || d.solid);
}

// A unit vector to two numbers in 0..1 and back (octahedral): about 1 degree at 8 bits.
inline void octEncode(const float n[3], float out[2])
{
    const float sum = std::fabs(n[0]) + std::fabs(n[1]) + std::fabs(n[2]);
    float x = sum > 0.0f ? n[0] / sum : 0.0f, y = sum > 0.0f ? n[1] / sum : 0.0f;
    if (n[2] < 0.0f)
    {
        const float fx = (1.0f - std::fabs(y)) * (x >= 0.0f ? 1.0f : -1.0f);
        const float fy = (1.0f - std::fabs(x)) * (y >= 0.0f ? 1.0f : -1.0f);
        x = fx;
        y = fy;
    }
    out[0] = x * 0.5f + 0.5f;
    out[1] = y * 0.5f + 0.5f;
}

inline void octDecode(const float in[2], float n[3])
{
    float x = in[0] * 2.0f - 1.0f, y = in[1] * 2.0f - 1.0f;
    const float z = 1.0f - std::fabs(x) - std::fabs(y);
    if (z < 0.0f)
    {
        const float fx = (1.0f - std::fabs(y)) * (x >= 0.0f ? 1.0f : -1.0f);
        const float fy = (1.0f - std::fabs(x)) * (y >= 0.0f ? 1.0f : -1.0f);
        x = fx;
        y = fy;
    }
    const float length = std::sqrt(x * x + y * y + z * z);
    n[0] = x / length;
    n[1] = y / length;
    n[2] = z / length;
}

// A triangle's normal from the steps of its place across a pixel (dFdx, dFdy of the place
// relative to the eye), turned toward the eye. False: too thin a triangle to tell, which the
// finishing then takes from the depth.
inline bool facingNormal(const float dx[3], const float dy[3], const float place[3], float n[3])
{
    const float c[3] = {dx[1] * dy[2] - dx[2] * dy[1], dx[2] * dy[0] - dx[0] * dy[2], dx[0] * dy[1] - dx[1] * dy[0]};
    const float length = std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
    const float far = place[0] * place[0] + place[1] * place[1] + place[2] * place[2];
    if (!(length > 1.0e-12f * std::max(far, 1.0f)))
        return false;
    const float toward = -(c[0] * place[0] + c[1] * place[1] + c[2] * place[2]) < 0.0f ? -1.0f : 1.0f;
    for (int i = 0; i < 3; ++i)
        n[i] = toward * c[i] / length;
    return true;
}

// The game's fog factor as native_mesh.frag applies it: the vertex fog (0-255) truncated,
// over 255; 1 where the material has no fog.
inline float fogFactor(bool fogOn, float vertexFog)
{
    return fogOn ? std::clamp(std::floor(vertexFog), 0.0f, 255.0f) / 255.0f : 1.0f;
}

// A world normal in the finishing passes' view: right, down and ahead, the view's axes in the
// world (sdlgpu_backend.cpp asDrawn), each a unit vector.
inline void inView(const float world[3], const float axes[9], float view[3])
{
    for (int k = 0; k < 3; ++k)
        view[k] = world[0] * axes[k * 3] + world[1] * axes[k * 3 + 1] + world[2] * axes[k * 3 + 2];
}

// The angle in degrees between two unit vectors.
inline float degreesApart(const float a[3], const float b[3])
{
    const float d = std::clamp(a[0] * b[0] + a[1] * b[1] + a[2] * b[2], -1.0f, 1.0f);
    return std::acos(d) * 57.2957795f;
}


// The game's fog (plan step 3). It drew c = f * surface + (1 - f) * fog, f from 0 (all fog) to 1
// (none). The surface again, each channel 0..1; f below 1/255 is taken as 1/255.
inline float unfogged(float c, float fog, float f)
{
    const float k = f < 1.0f / 255.0f ? 1.0f / 255.0f : f;
    const float s = (c - fog * (1.0f - k)) / k;
    return s < 0.0f ? 0.0f : s > 1.0f ? 1.0f : s;
}

// An effect worked out on the surface, under the same fog again: only the surface's share changes.
inline float refogged(float c, float surface, float withEffect, float f)
{
    return c + f * (withEffect - surface);
}

// A darkening by k (the occlusion) of the surface alone, the fog's share left as it was.
inline float darkenedUnderFog(float c, float fog, float f, float k)
{
    return c * k + (1.0f - f) * fog * (1.0f - k);
}

// The frame's fog colour, from the fogged draws: known only when they all agree (within 1/255).
struct FogColour
{
    bool known = false, mixed = false;
    float rgb[3] = {0.0f, 0.0f, 0.0f};
    void see(const float c[3])
    {
        if (!known)
        {
            known = true;
            rgb[0] = c[0], rgb[1] = c[1], rgb[2] = c[2];
            return;
        }
        for (int i = 0; i < 3; ++i)
            if (c[i] - rgb[i] > 1.5f / 255.0f || rgb[i] - c[i] > 1.5f / 255.0f)
                mixed = true;
    }
    bool usable() const { return known && !mixed; }
};

} // namespace dq8::gfx::native::logic
