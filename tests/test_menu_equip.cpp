// The item menu's move job: which stack has room (src/menu_equip_logic.h).

#include "check.h"

#include "menu_equip_logic.h"

#include <string>
#include <vector>

using namespace rg::menuequip::logic;

TEST(menu_equip_full_small_stack_has_no_room)
{
    // 20 potions where potions stop at 20: the move must go to a free place.
    CHECK(!stackHasRoom(20, stackLimit(20)));
    CHECK(stackHasRoom(19, stackLimit(20)));
}

TEST(menu_equip_big_stacks_still_join)
{
    CHECK(stackHasRoom(50, stackLimit(99)));
    CHECK(!stackHasRoom(99, stackLimit(99)));
    CHECK(!stackHasRoom(0, stackLimit(99)));
}

TEST(menu_equip_odd_game_limit_falls_back_to_99)
{
    CHECK_EQ(stackLimit(0), 99);
    CHECK_EQ(stackLimit(-1), 99);
    CHECK_EQ(stackLimit(500), 99);
    CHECK_EQ(stackLimit(30), 30);
}

TEST(menu_equip_plan_caption_names_them)
{
    CHECK_EQ(planCaption({}), std::string());
    CHECK_EQ(planCaption({"Star-blasting cannon"}), std::string("Plan: Star-blasting cannon"));
    CHECK_EQ(planCaption({"Star-blasting cannon", "Hide from beasts"}),
             std::string("Plans: Star-blasting cannon, Hide from beasts"));
    CHECK_EQ(planCaption({"A", "B", "C", "D"}), std::string("Plans: A, B +2"));
}

TEST(menu_equip_plan_caption_under_the_cell_or_over_the_last_row)
{
    // Dah's picture: the circuit on the fourth row, fifth column; the first cell's middle at 147, 121.
    const CaptionPlace first = captionPlace(0, 0);
    CHECK_EQ(static_cast<int>(first.x), 149);
    CHECK_EQ(static_cast<int>(first.y), 148);
    CHECK(!first.above);
    const CaptionPlace fourth = captionPlace(4, 3);
    CHECK(!fourth.above);
    CHECK_EQ(static_cast<int>(fourth.y), 298);
    // The last row: over the cell, not over the name's box.
    const CaptionPlace last = captionPlace(4, 4);
    CHECK(last.above);
    CHECK_EQ(static_cast<int>(last.y), 298);
}
