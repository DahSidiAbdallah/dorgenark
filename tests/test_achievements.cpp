// RetroAchievements pacing (src/achievements_logic.h).

#include "check.h"
#include "achievements_logic.h"

namespace logic = rg::achievements::logic;

// Many redraws in one vsync: the checks run once.
TEST(achievements_checks_once_per_vsync)
{
    uint64_t last = logic::kNoFrameYet;
    int runs = 0;
    for (int redraw = 0; redraw < 16; ++redraw)
    {
        runs += logic::takeNewFrame(last, 100u) ? 1 : 0;
    }
    CHECK_EQ(runs, 1);
    CHECK(logic::takeNewFrame(last, 101u));
    CHECK(!logic::takeNewFrame(last, 101u));
}

// Paused: the vsync count stands still, so nothing runs.
TEST(achievements_paused_game_runs_nothing)
{
    uint64_t last = 7u;
    CHECK(!logic::takeNewFrame(last, 7u));
    CHECK(!logic::takeNewFrame(last, 7u));
}

// The very first frame, and a count that starts again lower after a reset, both count.
TEST(achievements_first_and_reset_frames_count)
{
    uint64_t last = logic::kNoFrameYet;
    CHECK(logic::takeNewFrame(last, 0u));
    CHECK(logic::takeNewFrame(last, 500u));
    CHECK(logic::takeNewFrame(last, 3u));
}

// The page closed: the list is never copied, however long the game runs.
TEST(achievements_list_is_left_alone_with_its_page_closed)
{
    logic::ListRefresh refresh;
    for (int frame = 0; frame < 600; ++frame)
    {
        refresh.newFrame();
        CHECK(!refresh.due(false));
    }
}

// The page open: at once, then every 60th frame; paused, no further copies.
TEST(achievements_list_follows_its_open_page)
{
    logic::ListRefresh refresh;
    CHECK(refresh.due(true));
    CHECK(!refresh.due(true));
    int copies = 0;
    for (int frame = 0; frame < 120; ++frame)
    {
        refresh.newFrame();
        copies += refresh.due(true) ? 1 : 0;
    }
    CHECK_EQ(copies, 2);
}
