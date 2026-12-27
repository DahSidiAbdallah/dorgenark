#pragma once

// When a shadow caster kept for the whole place (native_meshes.cpp keepStanding) is no longer
// there (Rogue Galaxy: added). Kept casters stay through the game's culling: what is behind the
// camera, above it or hidden behind a wall still casts. But a door that opened, a lid that
// lifted or a crate that broke would leave its old shadow behind for the whole place. A kept
// caster is let go only when the camera plainly sees where it was and the game does not draw it
// there:
//   moved: its centre is in view, and the same shape is drawn this frame close by in another
//          pose (a door turned on its hinge), for kMovedFrames frames on end;
//   gone:  all of it is in view, within kNear of the camera, and nothing draws it, for
//          kGoneFrames frames on end (a second and a half: not a frame the game skipped).
// No game data says which object a draw is (MeshDraw::object is never filled), so the shape,
// its vertices and texture without its place, stands in for it.

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace dq8::gfx::native::logic
{

constexpr uint32_t kMovedFrames = 2u;
constexpr uint32_t kGoneFrames = 90u;
constexpr float kNear = 400.0f; // 20 m

// Whether a ball at `middle` of `radius` is in the camera's view: row vectors, the world
// through `view` then `projection` (the game's, -w..w on each axis). With `whole`, all of it;
// otherwise its centre alone, in front of the eye.
inline bool sphereInView(const float view[16], const float projection[16], const float middle[3], float radius,
                         bool whole)
{
    float at[4], on[4];
    for (int j = 0; j < 4; ++j)
        at[j] = middle[0] * view[j] + middle[1] * view[4 + j] + middle[2] * view[8 + j] + view[12 + j];
    for (int j = 0; j < 4; ++j)
        on[j] = at[0] * projection[j] + at[1] * projection[4 + j] + at[2] * projection[8 + j] +
                at[3] * projection[12 + j];
    if (!whole)
        return on[3] > 0.0f && std::fabs(on[0]) < on[3] && std::fabs(on[1]) < on[3];
    // A world length r is at most r * (|p| + 1) on an axis in clip space, and r in w.
    const float x = radius * (std::fabs(projection[0]) + std::fabs(projection[4]) + std::fabs(projection[8]) + 1.0f);
    const float y = radius * (std::fabs(projection[1]) + std::fabs(projection[5]) + std::fabs(projection[9]) + 1.0f);
    return on[3] - radius > 0.0f && std::fabs(on[0]) + x < on[3] - radius && std::fabs(on[1]) + y < on[3] - radius;
}

// Two poses alike to half a unit in every entry: the same place.
inline bool samePose(const float a[16], const float b[16])
{
    for (int i = 0; i < 16; ++i)
        if (!(std::fabs(a[i] - b[i]) <= 0.5f))
            return false;
    return true;
}

// What the frame showed of one kept caster.
struct KeptSight
{
    bool drawnNow = false;      // its own shape and pose drawn this frame
    bool centreInView = false;
    bool wholeInView = false;
    float distance = 0.0f;      // its centre from the camera
    bool movedNear = false;     // the same shape drawn close by in another pose, and none in its own
};

struct KeptCount
{
    uint32_t moved = 0u, gone = 0u; // frames on end
};

// The counts after this frame, and whether to let the caster go.
inline bool letGo(KeptCount &count, const KeptSight &s)
{
    count.moved = !s.drawnNow && s.centreInView && s.movedNear ? count.moved + 1u : 0u;
    count.gone = !s.drawnNow && s.wholeInView && s.distance < kNear ? count.gone + 1u : 0u;
    return count.moved >= kMovedFrames || count.gone >= kGoneFrames;
}

// The triangles of a strip (or a list) of `corners` that are not among those drawn, `drawn` of
// `kept` indices: in order, three each, the last corner's number growing, as they were chosen.
inline void leftOut(uint32_t corners, bool list, const uint32_t *drawn, size_t kept, std::vector<uint32_t> &out)
{
    out.clear();
    const size_t all = corners < 3u ? 0u : list ? corners / 3u : corners - 2u;
    if (all * 3u <= kept)
        return;
    out.reserve(all * 3u - kept);
    size_t next = 0u;
    for (uint32_t k = 2u; k < corners; k += list ? 3u : 1u)
    {
        if (next + 3u <= kept && drawn[next + 2u] == k)
        {
            next += 3u;
            continue;
        }
        for (uint32_t i = k - 2u; i <= k; ++i)
            out.push_back(i);
    }
}

} // namespace dq8::gfx::native::logic
