// How deep the sun's shadow is from the game's own light (plan step 4,
// thirdparty/dq8-gfx/src/gfx/native/shade_logic.h), which scene_finish.frag's gameShade repeats.

#include "check.h"

#include "../thirdparty/dq8-gfx/src/gfx/native/shade_logic.h"

#include <cmath>

using namespace dq8::gfx::native::logic;

TEST(shade_takes_the_suns_part_only)
{
    // Ambient 0.4 and sun 0.6 on a surface facing the sun: 0.4 of the light is left.
    CHECK(std::fabs(shadeRatio(0.4f, 0.6f, 1.0f) - 0.4f) < 1.0e-6f);
    // Half turned away: less of the sun to lose, a lighter shadow.
    CHECK(shadeRatio(0.4f, 0.6f, 0.5f) > shadeRatio(0.4f, 0.6f, 1.0f));
    // A strong sun gives a deeper shadow than a weak one, as far as the floor.
    CHECK(shadeRatio(0.4f, 2.0f, 1.0f) < shadeRatio(0.4f, 0.3f, 1.0f));
}

TEST(shade_with_no_sun_or_turned_away_takes_nothing)
{
    CHECK(shadeRatio(0.5f, 0.0f, 1.0f) == 1.0f);
    CHECK(shadeRatio(0.5f, 0.8f, 0.0f) == 1.0f);
    CHECK(shadeRatio(0.5f, 0.8f, -0.7f) == 1.0f);
}

TEST(shade_with_no_ambient_stops_at_the_floor)
{
    CHECK(shadeRatio(0.0f, 1.0f, 1.0f) == kShadeFloor);
    CHECK(shadeRatio(-0.2f, 1.0f, 1.0f) == kShadeFloor);
}

TEST(shade_sun_is_the_brightest_light)
{
    const float lights[4][3] = {{0.1f, 0.1f, 0.1f}, {0.9f, 0.8f, 0.6f}, {0.2f, 0.3f, 0.5f}, {0.0f, 0.0f, 0.0f}};
    CHECK_EQ(brightestLight(lights), 1);
    const float dark[4][3] = {};
    CHECK_EQ(brightestLight(dark), -1);
}

TEST(shade_light_eases_in)
{
    float light = 0.0f;
    for (int frame = 0; frame < 30; ++frame)
        light = eased(light, 1.0f, 0.1f);
    CHECK(light > 0.9f && light < 1.0f);
    CHECK(eased(0.5f, 0.5f, 0.1f) == 0.5f);
}
