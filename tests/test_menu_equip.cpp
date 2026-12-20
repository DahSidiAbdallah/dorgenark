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

TEST(menu_equip_finished_plans_leave_the_plan_line)
{
    // Owned and finished (its item made): not listed.
    CHECK(!planStillToMake(kPlanOwned | kPlanFinished));
    // Owned and not finished, like the Star-blasting cannon: listed.
    CHECK(planStillToMake(kPlanOwned));
    // Not owned: not listed, finished or not.
    CHECK(!planStillToMake(0u));
    CHECK(!planStillToMake(kPlanFinished));
    // Other bits of the byte change nothing.
    CHECK(planStillToMake(static_cast<uint8_t>(kPlanOwned | 0xFCu)));
    CHECK(!planStillToMake(static_cast<uint8_t>(kPlanOwned | kPlanFinished | 0xFCu)));
}

TEST(menu_equip_plan_list_refresh_rules)
{
    // A table that can't be read never replaces the kept list.
    CHECK(!takePlanList(false, true, false));
    CHECK(!takePlanList(false, false, false));
    // On the Factory's plans screen: always, even empty (every plan finished).
    CHECK(takePlanList(true, true, false));
    CHECK(takePlanList(true, true, true));
    // In Items or Item Storage: only a list with plans in it.
    CHECK(takePlanList(true, false, false));
    CHECK(!takePlanList(true, false, true));
}
