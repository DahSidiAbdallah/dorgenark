#pragma once

// How deep the sun's shadow is, from the game's own light (plan step 4). The game lights its
// characters with an ambient colour and four directional lights (vu1_native.cpp Lights); the
// brightest of those is taken as the sun. A shadow takes away the sun's part only:
// shaded = c * ambient / (ambient + sun * max(n . l, 0)), per colour channel.

namespace dq8::gfx::native::logic
{

// Never darker than this in a shadow, whatever the light says.
constexpr float kShadeFloor = 0.40f;

// What a shadow leaves of one channel: 1 nothing taken, kShadeFloor at most taken.
inline float shadeRatio(float ambient, float sun, float facing)
{
    const float lit = sun * (facing > 0.0f ? facing : 0.0f);
    if (lit <= 1.0e-6f)
        return 1.0f; // turned away from the sun, or no sun: nothing to take
    const float r = (ambient > 0.0f ? ambient : 0.0f) / ((ambient > 0.0f ? ambient : 0.0f) + lit);
    return r < kShadeFloor ? kShadeFloor : r;
}

// Which of the four directional lights (r, g, b each) is the sun: the brightest; -1 when none
// gives any light.
inline int brightestLight(const float colours[4][3])
{
    int best = -1;
    float most = 1.0e-4f;
    for (int i = 0; i < 4; ++i)
    {
        const float luma = 0.299f * colours[i][0] + 0.587f * colours[i][1] + 0.114f * colours[i][2];
        if (luma > most)
        {
            most = luma;
            best = i;
        }
    }
    return best;
}

// The light eased from one frame to the next, so a new place's light comes in over a few
// frames and one odd draw does not flicker the shadows: `rate` of the way there each frame.
inline float eased(float was, float now, float rate)
{
    return was + (now - was) * rate;
}

} // namespace dq8::gfx::native::logic
