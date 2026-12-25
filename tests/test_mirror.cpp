#include "check.h"

#include "../thirdparty/dq8-gfx/src/gfx/native/mirror_logic.h"

using namespace dq8::gfx::native::logic;

namespace
{
// 100 over the world's middle, level, looking along +z: right is +x, down is -y.
MirrorEye level()
{
    MirrorEye eye;
    const float axes[9] = {1, 0, 0, 0, -1, 0, 0, 0, 1};
    std::copy_n(axes, 9, eye.axes);
    eye.at[1] = 100.0f;
    eye.focal[0] = eye.focal[1] = 256.0f;
    eye.centre[0] = 256.0f;
    eye.centre[1] = 224.0f;
    eye.size[0] = 512.0f;
    eye.size[1] = 448.0f;
    return eye;
}
}

TEST(mirror_sea_all_round_fills_the_lower_half)
{
    const float sea[4] = {-100000.0f, -100000.0f, 100000.0f, 100000.0f};
    float box[4];
    const float share = waterSeen(level(), sea, 0.0f, box);
    CHECK(share > 0.48f && share < 0.51f);
    CHECK(box[1] > 223.0f && box[1] < 226.0f); // its horizon
    CHECK(box[3] > 447.0f && box[3] < 449.0f);
}

TEST(mirror_none_behind_or_from_below)
{
    float box[4];
    const float behind[4] = {-50.0f, -500.0f, 50.0f, -100.0f}, ahead[4] = {-50.0f, 300.0f, 50.0f, 400.0f};
    CHECK_EQ(waterSeen(level(), behind, 0.0f, box), 0.0f);
    CHECK(waterSeen(level(), ahead, 0.0f, box) > 0.0f);
    CHECK_EQ(waterSeen(level(), ahead, 150.0f, box), 0.0f);
}

TEST(mirror_turns_heights_over)
{
    // Turned a quarter about z and moved: the point (10, 0, 0) stands at height 30.
    const float model[16] = {0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 5, 20, 7, 1};
    float under[16];
    mirrored(model, 12.0f, under);
    CHECK_EQ(10.0f * under[1] + under[13], -6.0f); // 2 * 12 - 30
    CHECK_EQ(10.0f * under[0] + under[12], 5.0f);
    CHECK_EQ(10.0f * under[2] + under[14], 7.0f);
}

TEST(mirror_leaves_out_what_cannot_show)
{
    const float view[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const float projection[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0};
    const float ahead[3] = {0, 0, 100}, aside[3] = {300, 0, 100}, behind[3] = {0, 0, -100};
    const float all[4] = {-1, -1, 1, 1}, right[4] = {0.5f, -1, 1, 1};
    CHECK(ballMeets(view, projection, ahead, 10.0f, 0.01f, all));
    CHECK(!ballMeets(view, projection, ahead, 10.0f, 0.01f, right)); // the water is elsewhere
    CHECK(ballMeets(view, projection, ahead, 95.0f, 0.01f, right));
    CHECK(!ballMeets(view, projection, aside, 10.0f, 0.01f, all));
    CHECK(ballMeets(view, projection, aside, 200.0f, 0.01f, all)); // wide enough to reach in
    CHECK(!ballMeets(view, projection, behind, 10.0f, 0.01f, all));
    CHECK(!ballMeets(view, projection, ahead, 0.2f, 0.01f, all)); // a speck
}

// The waves over a reflection were told from everything near on the picture: a person's clothes and
// the pier's sand left their outlines on the water.
TEST(mirror_waves_are_told_from_water_alone)
{
    CHECK(isWater(-40.0f, -40.0f, 200.0f));
    CHECK(isWater(-39.0f, -40.0f, 200.0f)); // a wave
    CHECK(isWater(-90.0f, -40.0f, 200.0f)); // its bed, where the water wrote no depth
    CHECK(!isWater(0.0f, -40.0f, 100.0f));  // the pier
    CHECK(!isWater(25.0f, -40.0f, 100.0f)); // who stands on it
    CHECK(!isWater(-30.0f, -40.0f, 600.0f)); // a wall's foot far off
    CHECK(!isWater(-400.0f, -40.0f, 200.0f));
}
