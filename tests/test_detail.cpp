// Surface Detail's sums (thirdparty/dq8-gfx/src/gfx/native/detail_logic.h), which the shaders
// native_mesh.frag (DQ8_DETAIL) and scene_finish.frag repeat.

#include "check.h"

#include "../thirdparty/dq8-gfx/src/gfx/native/detail_logic.h"

#include <cmath>

using namespace dq8::gfx::native::logic;

namespace
{
bool near(float a, float b, float by = 1.0e-4f) { return std::fabs(a - b) <= by; }
} // namespace

TEST(detail_nothing_changed_is_stored_exactly)
{
    // As the picture of it holds it: 8 bits. Any less exact and every wall would be a shade off.
    const float held = std::round(detailStored(1.0f) * 255.0f) / 255.0f;
    CHECK(detailRead(held) == 1.0f);
    // The strongest grain and bump together still fit.
    CHECK(near(detailRead(detailStored(1.14f * 1.55f)), 1.14f * 1.55f));
    CHECK(near(detailRead(detailStored(0.86f * 0.45f)), 0.86f * 0.45f));
}

TEST(detail_leaves_the_fog_alone)
{
    CHECK(near(detailed(0.6f, 0.8f, 0.5f, 1.0f), 0.6f));
    // All fog: whatever the surface has, nothing shows.
    CHECK(near(detailed(0.8f, 0.8f, 0.0f, 1.3f), 0.8f));
    // No fog: the surface times the factor.
    CHECK(near(detailed(0.5f, 0.8f, 1.0f, 1.2f), 0.6f));
    // Half: a surface of 0.4 under fog of 0.8 is 0.6; made 0.48 it is 0.64.
    CHECK(near(detailed(0.6f, 0.8f, 0.5f, 1.2f), 0.64f));
}

TEST(detail_grain_is_even_and_bounded)
{
    double sum = 0.0;
    int count = 0;
    for (int y = -40; y < 40; ++y)
        for (int x = -40; x < 40; ++x)
        {
            const float v = valueNoise(float(x) * 0.37f, float(y) * 0.37f);
            CHECK(v >= -1.0f && v <= 1.0f);
            sum += v;
            ++count;
        }
    // Neither lighter nor darker on the whole.
    CHECK(std::fabs(sum / count) < 0.1);
    // At the lattice's own places it is the lattice's number, so it is the same on both sides.
    CHECK(near(valueNoise(3.0f, -7.0f), latticeNoise(3, -7)));
    CHECK(near(valueNoise(2.9999f, -7.0f), valueNoise(3.0001f, -7.0f), 1.0e-3f));
}

TEST(detail_goes_where_it_would_shimmer)
{
    CHECK(grainLeft(0.2f) == 1.0f);
    CHECK(grainLeft(0.7f) == 0.0f);
    CHECK(bumpsLeft(0.5f, 0.015f) == 1.0f);
    CHECK(bumpsLeft(4.0f, 0.015f) == 0.0f);
    CHECK(bumpsLeft(0.01f, 0.015f) == 0.0f);
}

TEST(detail_bumps_lean_to_and_from_the_light)
{
    const float flat[3] = {0.0f, 1.0f, 0.0f}, light[3] = {0.6f, 0.8f, 0.0f}, eye[3] = {0.0f, 0.6f, 0.8f};
    const float toward[3] = {0.28735f, 0.95783f, 0.0f}, away[3] = {-0.28735f, 0.95783f, 0.0f};
    CHECK(near(bumpFactor(flat, flat, light, eye), 1.0f));
    CHECK(bumpFactor(toward, flat, light, eye) > 1.0f);
    CHECK(bumpFactor(away, flat, light, eye) < 1.0f);
    const float over[3] = {0.0f, -1.0f, 0.0f};
    CHECK(near(bumpFactor(over, flat, light, eye), 1.0f - kBumpsMost));
}

TEST(detail_a_wall_in_the_shade_has_depth_too)
{
    // The sun behind it: a stone leaning up is still lighter than one leaning down, enough to see.
    const float wall[3] = {0.0f, 0.0f, 1.0f}, light[3] = {0.0f, 0.8f, -0.6f}, eye[3] = {0.0f, 0.0f, 1.0f};
    const float up[3] = {0.0f, 0.28735f, 0.95783f}, down[3] = {0.0f, -0.28735f, 0.95783f};
    CHECK(bumpFactor(up, wall, light, eye) - bumpFactor(down, wall, light, eye) > 0.1f);
    // A groove is darker, a plain wall as it was, a stone's face no lighter than the groove is dark.
    CHECK(grooveFactor(0.4f, 0.4f, 1.0f) == 1.0f);
    CHECK(near(grooveFactor(0.3f, 0.4f, 1.0f), 0.7636f, 1.0e-3f) && near(grooveFactor(0.5f, 0.4f, 1.0f), 1.0945f, 1.0e-3f));
}

TEST(detail_a_textures_noise_is_no_bump)
{
    // Stripes stood along the walls of the desert town: rows a shade apart, made into ridges.
    CHECK(slopeKept(0.0f) == 0.0f);
    CHECK(slopeKept(0.01f) < 0.001f && slopeKept(-0.01f) > -0.001f);
    CHECK(slopeKept(0.2f) > 0.19f && near(slopeKept(-0.2f), -slopeKept(0.2f)));
}

TEST(detail_light_turns_slowly)
{
    float now[3] = {0.0f, 1.0f, 0.0f};
    const float to[3] = {1.0f, 0.0f, 0.0f};
    easeWay(now, to, true, 0.05f);
    CHECK(now[1] > 0.99f && now[0] > 0.0f);
    CHECK(near(now[0] * now[0] + now[1] * now[1] + now[2] * now[2], 1.0f));
    for (int i = 0; i < 300; ++i)
        easeWay(now, to, true, 0.05f);
    CHECK(near(now[0], 1.0f, 1.0e-2f));
    // The first time, and from the very opposite way, it does not get stuck.
    float first[3] = {0.0f, 0.0f, 0.0f};
    easeWay(first, to, false, 0.05f);
    CHECK(first[0] == 1.0f);
    float opposite[3] = {-1.0f, 0.0f, 0.0f};
    easeWay(opposite, to, true, 0.5f);
    CHECK(opposite[0] == 1.0f);
}

TEST(detail_older_settings_keep_their_look)
{
    CHECK(detailForOlder(2u, 0, false, false) == kDetailOff);    // Low, Classic
    CHECK(detailForOlder(2u, 1, true, true) == kDetailGrain);    // Medium
    CHECK(detailForOlder(4u, 1, true, true) == kDetailBumps);    // High
    CHECK(detailForOlder(6u, 2, true, true) == kDetailBumps);    // Ultra
}

TEST(each_effects_level_for_an_older_file)
{
    CHECK(levelForOlder(2u, 0, false, false) == 0); // Low, Classic
    CHECK(levelForOlder(2u, 1, true, true) == 2);
    CHECK(levelForOlder(4u, 1, true, true) == 3);
    CHECK(levelForOlder(6u, 2, true, true) == 4);
}
