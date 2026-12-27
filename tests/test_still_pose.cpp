// What stands still with its bones, a sign or a closed door, keeps its shadow in the sun's memory.
#include "check.h"

#include "../src/still_pose.h"

using rg::pieces::StillPoses;

TEST(still_pose_waits_and_then_stays)
{
    StillPoses poses;
    for (uint64_t list = 10; list < 10 + StillPoses::kStill - 1u; ++list)
        CHECK(!poses.still(7u, list));
    CHECK(poses.still(7u, 10u + StillPoses::kStill - 1u));
    CHECK(poses.still(7u, 11u + StillPoses::kStill));
}

// Every pass of a model in one list is moved on one side.
TEST(still_pose_answers_alike_all_through_a_list)
{
    StillPoses poses;
    for (uint64_t list = 0; list < 12u; ++list)
    {
        const bool first = poses.still(7u, list);
        for (int pass = 0; pass < 4; ++pass)
            CHECK(poses.still(7u, list) == first);
    }
}

// A figure steps 30 times a second and is drawn 60.
TEST(still_pose_is_never_a_figure_that_moves)
{
    StillPoses poses;
    for (uint64_t list = 0; list < 200u; ++list)
        CHECK(!poses.still(100u + list / 2u, list));
}

TEST(still_pose_knows_a_model_in_several_places)
{
    StillPoses poses;
    bool both = false;
    for (uint64_t list = 0; list < 20u; ++list)
    {
        const bool a = poses.still(1u, list), b = poses.still(2u, list), moves = poses.still(50u + list, list);
        CHECK(!moves);
        both = a && b;
    }
    CHECK(both);
}

// Out of sight for a while, it is looked at anew.
TEST(still_pose_starts_again_after_a_gap)
{
    StillPoses poses;
    for (uint64_t list = 0; list < 20u; ++list)
        poses.still(7u, list);
    CHECK(!poses.still(7u, 100u));
}

TEST(still_pose_mix_sees_any_change)
{
    uint8_t rows[64] = {};
    const uint64_t before = StillPoses::mix(1u, rows, sizeof(rows));
    rows[63] = 1u;
    CHECK(StillPoses::mix(1u, rows, sizeof(rows)) != before);
}
