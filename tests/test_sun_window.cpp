// The sun map's depth window centred on the leader (plan step 5,
// thirdparty/dq8-gfx/src/gfx/native/sun_window_logic.h).

#include "check.h"

#include "../thirdparty/dq8-gfx/src/gfx/native/sun_window_logic.h"

#include <cmath>

using namespace dq8::gfx::native::logic;

TEST(sun_window_puts_its_centre_at_half)
{
    const float sun[3] = {0.0f, 0.8f, 0.6f}, leader[3] = {12000.0f, -300.0f, 5400.0f};
    float along[4];
    sunDepthWindow(sun, leader, along);
    CHECK(std::fabs(sunDepthOf(along, leader) - 0.5f) < 1.0e-5f);
}

TEST(sun_window_reaches_its_depth_each_way)
{
    const float sun[3] = {0.0f, 0.8f, 0.6f}, leader[3] = {100.0f, 200.0f, 300.0f};
    float along[4];
    sunDepthWindow(sun, leader, along);
    const float toSun[3] = {leader[0] + sun[0] * kSunDepth, leader[1] + sun[1] * kSunDepth, leader[2] + sun[2] * kSunDepth};
    const float away[3] = {leader[0] - sun[0] * kSunDepth, leader[1] - sun[1] * kSunDepth, leader[2] - sun[2] * kSunDepth};
    CHECK(std::fabs(sunDepthOf(along, toSun)) < 1.0e-5f);
    CHECK(std::fabs(sunDepthOf(along, away) - 1.0f) < 1.0e-5f);
}

TEST(sun_window_on_the_eye_is_as_before)
{
    // The old code: along = -sun/(2D), along[3] = 0.5 + sun.eye/(2D).
    const float sun[3] = {0.36f, 0.48f, 0.8f}, eye[3] = {-700.0f, 900.0f, 2500.0f};
    float along[4];
    sunDepthWindow(sun, eye, along);
    float old3 = 0.0f;
    for (int i = 0; i < 3; ++i)
    {
        CHECK(along[i] == -sun[i] / (2.0f * 4000.0f));
        old3 += sun[i] * eye[i] / (2.0f * 4000.0f);
    }
    old3 += 0.5f;
    CHECK(std::fabs(along[3] - old3) < 1.0e-6f);
}
