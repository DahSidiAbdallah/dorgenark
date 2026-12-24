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

// The Factory's plans from the disc: without the Factory opened, and each save's own.
TEST(menu_equip_plans_from_the_disc)
{
    // A pack of one table of three rows: a plan (id, product, kind, how many), two materials.
    std::vector<uint8_t> pack(0x50u, 0u);
    std::memcpy(pack.data(), "factory_plan_param_EN.cfg.bin", 29u);
    const auto put = [&](uint32_t v) { for (int i = 0; i < 4; ++i) pack.push_back(uint8_t(v >> (8 * i))); };
    put(3u); put(0u); put(0u); put(0u);
    const auto row = [&](int kind, std::vector<int> values) {
        pack.push_back(uint8_t(kind)); pack.push_back(0u); pack.push_back(uint8_t(values.size())); pack.push_back(0x55u);
        for (const int v : values) put(uint32_t(v));
    };
    row(4, {1, 16043, 4, 2});
    row(100, {16715, 13});
    row(100, {16721, 1});
    const uint32_t headSize = 0x50u, size = uint32_t(pack.size() - 0x50u), last = 0u;
    std::memcpy(pack.data() + 0x40u, &headSize, 4u);
    std::memcpy(pack.data() + 0x44u, &size, 4u);
    std::memcpy(pack.data() + 0x48u, &last, 4u);
    CHECK(discRows(pack, "factory_hint_param").empty());
    const std::vector<DiscPlan> plans = discPlans(discRows(pack, "factory_plan_param"));
    CHECK_EQ(plans.size(), size_t(1));
    CHECK_EQ(plans[0].product, 16043);
    CHECK_EQ(plans[0].materials.size(), size_t(2));
    CHECK_EQ(plans[0].materials[1], 16721);
    // Two hints, each naming one of the materials.
    const std::vector<DiscHint> hints = discHints({{4, {201, 16043, 1102, 2}}, {100, {16715, 1, 0}}, {100, {16721, 0, 5}},
                                                   {4, {202, 16043, 1103, 2}}, {100, {16715, 0, 9}}, {100, {16721, 1, 0}}});
    const auto use = [&](std::vector<int> flags, bool finished) {
        return plansByItem(plans, hints, [&](int f) { return std::find(flags.begin(), flags.end(), f) != flags.end(); },
                           [&](int) { return finished; }, [](int) { return std::string("Bow"); });
    };
    CHECK(use({}, false).empty());                     // not the player's
    CHECK_EQ(use({1102}, false).size(), size_t(1));    // the riddle stays one
    CHECK_EQ(use({1102}, false).count(16715), size_t(1));
    CHECK_EQ(use({1102, 1103}, false).size(), size_t(2));
    CHECK(use({1102, 1103}, true).empty());            // made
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

namespace
{
// 10 pixels a letter, for the tests.
int tenEach(const std::string &text)
{
    return static_cast<int>(text.size()) * 10;
}
} // namespace

TEST(menu_equip_plan_box_text)
{
    CHECK(planText({}, tenEach, 340).empty());
    CHECK(planText({"Star-blasting cannon"}, tenEach, 340) == "Plan: Star-blasting cannon");
    CHECK(planText({"A", "B"}, tenEach, 340) == "Plans: A, B");
    // Too long for one line: the next name starts a line of its own.
    CHECK(planText({"Aaaaaaaaaaaaaaaaaaaaaaaaaa", "Bbbbbbbbbbbbbbbbbbbbbbbbbb"}, tenEach, 340) ==
          "Plans: Aaaaaaaaaaaaaaaaaaaaaaaaaa,\nBbbbbbbbbbbbbbbbbbbbbbbbbb");
}

TEST(menu_equip_plan_box_text_never_passes_three_lines)
{
    const std::vector<std::string> names(8, "Name of twenty-four lett");
    const std::string text = planText(names, tenEach, 340);
    int lines = 1;
    size_t from = 0u;
    for (size_t at = text.find('\n'); at != std::string::npos; at = text.find('\n', at + 1u))
    {
        CHECK(tenEach(text.substr(from, at - from)) <= 340);
        from = at + 1u;
        ++lines;
    }
    CHECK(tenEach(text.substr(from)) <= 340);
    CHECK_EQ(lines, kPlanBoxMostLines);
    // The names left out are counted at the end.
    CHECK(text.find(" +") != std::string::npos);
}

TEST(menu_equip_plan_box_goes_under_the_row_or_over_it)
{
    const int height = planBoxHeight(1);
    // Under the first row, clear of the box with the item's name.
    CHECK_EQ(planBoxTop(0, height), kStorageCellTop + kStorageCellHeight + kPlanBoxGap);
    CHECK(planBoxTop(3, height) + height <= kStorageItemBoxTop);
    // The last row: over it, so the item's name stays in view.
    const int last = planBoxTop(4, height);
    CHECK_EQ(last + height + kPlanBoxGap, kStorageCellTop + 4 * kStorageCellStep);
    CHECK(planBoxHeight(3) > planBoxHeight(1));
    CHECK(planTextY(height, 1) >= 0);
}

TEST(menu_equip_plan_box_frame_stretches_like_the_bounty_box)
{
    // The item box's frame is 377 by 87, its corners 16.
    int16_t corner[4] = {361, 71, 16, 16}, body[4] = {4, 6, 370, 80}, edge[4] = {0, 16, 16, 55}, top[4] = {16, 0, 345, 16};
    stretchPiece(corner, 377, 87, 0, -39);
    stretchPiece(body, 377, 87, 0, -39);
    stretchPiece(edge, 377, 87, 0, -39);
    stretchPiece(top, 377, 87, 0, -39);
    CHECK_EQ(corner[1], 32); // the bottom corner moved up
    CHECK_EQ(corner[3], 16); // and kept its size
    CHECK_EQ(body[3], 41);
    CHECK_EQ(edge[3], 16);
    CHECK_EQ(top[1], 0);
    CHECK_EQ(top[3], 16);
}
