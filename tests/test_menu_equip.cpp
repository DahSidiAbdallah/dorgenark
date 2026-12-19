// The item menu's move job: which stack has room (src/menu_equip_logic.h).

#include "check.h"

#include "menu_equip_logic.h"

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
