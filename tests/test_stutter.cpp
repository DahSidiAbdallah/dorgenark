// The stutter catcher's rules (src/stutter_logic.h).

#include "check.h"
#include "stutter_logic.h"

namespace logic = rg::stutter::logic;

TEST(stutter_is_a_frame_well_past_the_usual)
{
    CHECK(logic::isStutter(33.4, 16.7));
    CHECK(logic::isStutter(73.0, 33.4));
    CHECK(!logic::isStutter(20.0, 16.7));
    CHECK(!logic::isStutter(35.4, 33.4));
    CHECK(!logic::isStutter(6.0, 2.5)); // hundreds of FPS in the first seconds
    CHECK(!logic::isStutter(73.0, 0.0)); // nothing to compare with yet
}

TEST(stutter_usual_is_the_middle_frame)
{
    logic::Usual usual;
    for (int i = 0; i < 14; ++i)
    {
        usual.push(33.4);
    }
    CHECK(usual.value() == 0.0);
    usual.push(33.4);
    usual.push(300.0);
    CHECK(usual.value() == 33.4);
}

TEST(stutter_cause_is_the_part_that_held_it)
{
    // Waiting for the game is what a calm frame does: 30 ms of it with 40 ms of another part.
    CHECK_EQ(logic::cause({30.0, 0.1, 40.0, 1.0}, 2.0, 40.0), 2);
    CHECK_EQ(logic::cause({50.0, 0.1, 22.0, 1.0}, 2.0, 40.0), 2);
    // Nothing but waiting for the game: its own frame was late.
    CHECK_EQ(logic::cause({70.0, 0.1, 1.0, 1.0}, 2.0, 40.0), 0);
    // Gone in no part at all: the PC.
    CHECK_EQ(logic::cause({70.0, 0.1, 1.0, 1.0}, 41.0, 40.0), -1);
}

TEST(stutter_rhythm_wants_four_gaps_alike)
{
    logic::Rhythm rhythm;
    double at = 1.0;
    for (int i = 0; i < 4; ++i, at += 2.03)
    {
        rhythm.push(at);
        rhythm.push(at + 0.05);
    }
    CHECK(!rhythm.steady());
    rhythm.push(at);
    CHECK(rhythm.steady());
    CHECK(rhythm.beat() > 2.0 && rhythm.beat() < 2.06);
    rhythm.push(at + 7.0);
    CHECK(!rhythm.steady());
}

TEST(stutter_leaves_ordinary_frames_between_quick_ones)
{
    CHECK(!rg::stutter::logic::isStutter(16.9, 2.0)); // loading: 2 ms frames, then one of the usual pace
    CHECK(rg::stutter::logic::isStutter(33.4, 16.7));
    CHECK(rg::stutter::logic::isStutter(73.0, 33.4)); // the player's (#53)
}
