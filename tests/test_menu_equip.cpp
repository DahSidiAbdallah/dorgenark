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

TEST(menu_equip_plan_line_never_over_the_name)
{
    const std::vector<std::string> plans = {"Star-blasting cannon"};
    // Dah's picture: the long name with the plan over its end.
    const float name = textWidth("Plasma Burst Circuit");
    const PlanLine line = planLine(name, plans);
    CHECK(!line.text.empty());
    CHECK(line.x >= kPlanNameX + static_cast<int>(name) + kPlanGap);
    CHECK(line.x + static_cast<int>(textWidth(line.text)) <= kPlanLineEnd);
    CHECK_EQ(line.text.rfind("Plan: Star-", 0), size_t(0));
}

TEST(menu_equip_plan_line_whole_when_it_fits)
{
    const PlanLine line = planLine(textWidth("Potion"), {"Star-blasting cannon", "Hide from beasts"});
    CHECK_EQ(line.text, std::string("Plan: Star-blasting cannon +1"));
    CHECK_EQ(line.x + static_cast<int>(textWidth(line.text) + 0.5f), kPlanLineEnd);
}

TEST(menu_equip_plan_line_short_or_none)
{
    // Room for little: the short word; for nothing: no line.
    const float room = float(kPlanLineEnd - kPlanNameX - kPlanGap);
    CHECK_EQ(planLine(room - textWidth("In a plan") - 1.0f, {"Star-blasting cannon"}).text, std::string("In a plan"));
    CHECK(planLine(room, {"Star-blasting cannon"}).text.empty());
    CHECK(planLine(textWidth("Potion"), {}).text.empty());
}
