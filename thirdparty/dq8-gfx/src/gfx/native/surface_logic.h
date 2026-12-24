#pragma once

// The surface pass (Rogue Galaxy: added; native_meshes.cpp drawSurface, effects plan step 2):
// the scene's solid model draws drawn once more, with the same vertex shader and the same
// uniforms, at an EQUAL depth test, into a picture of what each pixel's own triangle is:
//   rg: the triangle's normal in the world, packed octahedrally (octEncode);
//   b:  the game's fog factor there (1 no fog, 0 all fog);
//   a:  flags (kSurfaceValid, kSurfaceShiny, kSurfaceCaster, kSurfaceFaint) over 255.
// A pixel no replayed draw made stays 0: the finishing passes keep their normal from the
// depth there, as before. The shaders (native_mesh.frag DQ8_SURFACE, scene_ao.frag,
// scene_light.frag, scene_finish.frag) do the same sums as the functions here, which the
// tests check (tests/test_surface.cpp).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>

namespace dq8::gfx::native::logic
{

constexpr uint32_t kSurfaceValid = 1u, kSurfaceShiny = 2u, kSurfaceCaster = 4u, kSurfaceFaint = 8u;

// A draw hardly to be seen that leaves its depth all the same: a leaf the game fades out before
// the camera, drawn over the scene with next to no alpha. What is worked out from the depth would
// lie on the picture in its shape, over what is seen through it. `mostAlpha`: the largest of its
// corners' (0x80 is all of it); under half, as the sun's map leaves it out too.
inline bool faint(bool blendsByAlpha, uint32_t mostAlpha)
{
    return blendsByAlpha && mostAlpha < 64u;
}

// The other way the game fades someone: drawn solid into a picture of their own, against the
// scene's depth, which is then laid over the scene with little alpha. A frame's draws are told
// last to first; for each, how much of it the picture it went into was laid with (0x80 all of
// it). A picture may be laid several times (the most counts) and drawn anew for the next one.
// One a copy of itself is laid back into is not drawn anew: a glow over the whole scene, as when a
// transporter's beam goes out, is a faint copy of the scene, and the scene is no less there (Dah
// 2026-12-24: every shadow gone for a moment).
class LaidOver
{
  public:
    // `target`: what it draws into; `source`: the target it reads, 0 none; `alpha`: how much of
    // it, 0x80 when it does not blend by alpha.
    uint32_t before(uint32_t target, uint32_t source, uint32_t alpha)
    {
        uint32_t mine = 0x80u;
        if (const auto it = m_laid.find(target); it != m_laid.end())
        {
            mine = it->second.most;
            it->second.drawn = true;
        }
        if (source != 0u && source != target)
        {
            Laid &l = m_laid[source];
            // One laid into a picture itself laid faintly is no stronger than that.
            alpha = std::min(alpha, mine);
            if (reaches(target, source, 0))
                l.most = l.laid ? std::max(l.most, alpha) : 0x80u;
            else
                l.most = l.drawn ? alpha : std::max(l.most, alpha);
            l.laid = true;
            m_into[source].insert(target);
            l.drawn = false;
        }
        return mine;
    }

  private:
    // Whether what is in the picture `from` ends up in `to`.
    bool reaches(uint32_t from, uint32_t to, int deep) const
    {
        const auto it = m_into.find(from);
        if (it == m_into.end() || deep > 8)
            return false;
        for (const uint32_t next : it->second)
            if (next == to || reaches(next, to, deep + 1))
                return true;
        return false;
    }
    struct Laid
    {
        uint32_t most = 0u;
        bool laid = false;  // read at all, so `most` is known
        bool drawn = false; // drawn into since: an earlier laying is of another picture
    };
    std::unordered_map<uint32_t, Laid> m_laid;
    std::unordered_map<uint32_t, std::unordered_set<uint32_t>> m_into; // what each was laid into
};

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
