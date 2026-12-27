#include "check.h"

#include "../thirdparty/dq8-gfx/src/gfx/native/standing_logic.h"

using namespace dq8::gfx::native::logic;

namespace
{
// A camera at the origin looking down +z, row vectors: the view is the identity, and the
// projection gives w = z with x and y at 45 degrees each way.
const float kView[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
const float kProjection[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0};
} // namespace

TEST(standing_sphere_in_view)
{
    const float ahead[3] = {0.0f, 0.0f, 100.0f}, behind[3] = {0.0f, 0.0f, -100.0f}, edge[3] = {95.0f, 0.0f, 100.0f};
    CHECK(sphereInView(kView, kProjection, ahead, 0.0f, false));
    CHECK(sphereInView(kView, kProjection, ahead, 10.0f, true));
    CHECK(!sphereInView(kView, kProjection, behind, 0.0f, false));
    CHECK(!sphereInView(kView, kProjection, behind, 10.0f, true));
    // Its centre in view at the side, but not all of it.
    CHECK(sphereInView(kView, kProjection, edge, 0.0f, false));
    CHECK(!sphereInView(kView, kProjection, edge, 10.0f, true));
    // As big as the distance to it: never all in view.
    CHECK(!sphereInView(kView, kProjection, ahead, 100.0f, true));
}

TEST(standing_same_pose)
{
    float a[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 10, 20, 30, 1}, b[16];
    for (int i = 0; i < 16; ++i)
        b[i] = a[i];
    CHECK(samePose(a, b));
    b[14] += 0.4f;
    CHECK(samePose(a, b));
    b[0] = 0.0f; // turned: a door that opened, its hinge where it was
    b[2] = 1.0f;
    CHECK(!samePose(a, b));
}

// Behind the camera or above it, hidden by the game's culling: kept however long.
TEST(standing_kept_out_of_sight)
{
    KeptCount count;
    KeptSight sight; // not drawn, nothing in view
    for (int frame = 0; frame < 1000; ++frame)
        CHECK(!letGo(count, sight));
    CHECK_EQ(count.moved, 0u);
    CHECK_EQ(count.gone, 0u);
}

// A door that opened: its old pose is let go two frames after the camera sees the new one.
TEST(standing_moved_is_let_go)
{
    KeptCount count;
    KeptSight sight;
    sight.centreInView = true;
    sight.movedNear = true;
    CHECK(!letGo(count, sight));
    CHECK(letGo(count, sight));
}

// The same shape near by in another pose, but this one drawn too (two crates side by side): kept.
TEST(standing_drawn_is_never_let_go)
{
    KeptCount count;
    KeptSight sight;
    sight.drawnNow = true;
    sight.centreInView = sight.wholeInView = sight.movedNear = true;
    sight.distance = 10.0f;
    for (int frame = 0; frame < 200; ++frame)
        CHECK(!letGo(count, sight));
}

// Gone: in full view and near, not drawn, for a second and a half on end.
TEST(standing_gone_after_a_second_and_a_half)
{
    KeptCount count;
    KeptSight sight;
    sight.centreInView = sight.wholeInView = true;
    sight.distance = 200.0f;
    for (uint32_t frame = 1; frame < kGoneFrames; ++frame)
        CHECK(!letGo(count, sight));
    CHECK(letGo(count, sight));
}

// A frame drawn in between starts the count again; so does a frame out of view, or far off.
TEST(standing_gone_count_starts_again)
{
    KeptCount count;
    KeptSight missing;
    missing.centreInView = missing.wholeInView = true;
    missing.distance = 200.0f;
    for (uint32_t frame = 1; frame < kGoneFrames; ++frame)
        CHECK(!letGo(count, missing));
    KeptSight drawn = missing;
    drawn.drawnNow = true;
    CHECK(!letGo(count, drawn));
    CHECK_EQ(count.gone, 0u);
    KeptSight far = missing;
    far.distance = kNear + 1.0f;
    for (uint32_t frame = 0; frame < 2u * kGoneFrames; ++frame)
        CHECK(!letGo(count, far));
    KeptSight partly = missing;
    partly.wholeInView = false;
    for (uint32_t frame = 0; frame < 2u * kGoneFrames; ++frame)
        CHECK(!letGo(count, partly));
}

// What the camera does not see still throws a shadow: the drawn and the left out together are
// every triangle, once.
TEST(standing_left_out_is_all_that_is_not_drawn)
{
    std::vector<uint32_t> out;
    const uint32_t drawn[] = {1, 2, 3, 3, 4, 5}; // of a strip of 6: triangles 0..3, 1 and 3 drawn
    leftOut(6u, false, drawn, 6u, out);
    CHECK((out == std::vector<uint32_t>{0, 1, 2, 2, 3, 4}));
    leftOut(6u, false, drawn, 0u, out); // none drawn
    CHECK(out.size() == 12u);
    leftOut(6u, true, drawn + 3, 3u, out); // a list: 0-2 left out, 3-5 drawn
    CHECK((out == std::vector<uint32_t>{0, 1, 2}));
    const uint32_t whole[] = {0, 1, 2};
    leftOut(3u, false, whole, 3u, out);
    CHECK(out.empty());
    leftOut(2u, false, whole, 0u, out); // too few corners for a triangle
    CHECK(out.empty());
}
