// Orders to the allies in battle (src/ally_orders_logic.h).

#include "ally_orders_logic.h"
#include "check.h"

namespace logic = rg::allyorders::logic;

TEST(orders_each_direction_has_its_own)
{
    CHECK(logic::orderFor(logic::kLeft) == logic::kSeparately);
    CHECK(logic::orderFor(logic::kRight) == logic::kSameTarget);
    CHECK(logic::orderFor(logic::kUp) == logic::kAllOut);
    CHECK(logic::orderFor(logic::kDown) == logic::kStepBack);
    CHECK(logic::orderFor(0u) == -1);
}

TEST(orders_one_a_press_and_hidden_till_released)
{
    logic::Chord chord;
    logic::Answer a = logic::press(chord, true, true, logic::kDown);
    CHECK(a.order == logic::kStepBack && a.hide == logic::kDown);
    a = logic::press(chord, true, true, logic::kDown);
    CHECK(a.order == -1 && a.hide == logic::kDown);
    a = logic::press(chord, true, false, logic::kDown); // Guard let go first
    CHECK(a.order == -1 && a.hide == logic::kDown);
    a = logic::press(chord, true, false, 0u);
    CHECK(a.order == -1 && a.hide == 0u);
}

// Lock-on, changing targets and sprinting work as ever without Guard.
TEST(orders_leave_the_plain_buttons_alone)
{
    logic::Chord chord;
    logic::Answer a = logic::press(chord, true, false, logic::kUp | logic::kHeal);
    CHECK(a.order == -1 && a.hide == 0u);
    a = logic::press(chord, true, true, logic::kUp | logic::kHeal); // Guard joins later
    CHECK(a.order == -1 && a.hide == 0u);
    logic::Chord alone;
    a = logic::press(alone, false, true, logic::kUp); // nobody to order
    CHECK(a.order == -1 && a.hide == 0u);
}

TEST(orders_heal_up_skips_the_healthy)
{
    CHECK(logic::toldHp(950, 1000, true) == 950);
    CHECK(logic::toldHp(800, 1000, true) < 400);
    CHECK(logic::toldHp(800, 1000, false) == 600);
    CHECK(logic::toldHp(0, 1000, true) == 0);
    CHECK(logic::toldHp(1, 1000, false) == 1);
}
