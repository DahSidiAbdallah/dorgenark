#pragma once

// The sun map's depth window (plan step 5): how far along the sun's way it reaches, each way
// from a centre. The map stores depth = along . p + along[3], 0.5 at the centre and 0 and 1
// at kSunDepth towards and away from the sun. Centred on the party's leader, and not on the
// camera's eye, a caster near the leader stays inside the window whatever the camera does.

namespace dq8::gfx::native::logic
{

constexpr float kSunDepth = 4000.0f; // 200 m each way

// `sun`: the way to the sun (unit). `centre`: the leader, or the eye without one.
inline void sunDepthWindow(const float sun[3], const float centre[3], float along[4])
{
    along[3] = 0.5f;
    for (int i = 0; i < 3; ++i)
    {
        along[i] = -sun[i] / (2.0f * kSunDepth);
        along[3] += sun[i] * centre[i] / (2.0f * kSunDepth);
    }
}

// The map depth of a point, as the sun pass writes it.
inline float sunDepthOf(const float along[4], const float p[3])
{
    return along[0] * p[0] + along[1] * p[1] + along[2] * p[2] + along[3];
}

} // namespace dq8::gfx::native::logic
