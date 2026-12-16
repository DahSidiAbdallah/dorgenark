// Orders to the allies in battle, and the first battles' tips (src/ally_orders_logic.h).

#include "ally_orders_logic.h"
#include "check.h"

namespace logic = rg::allyorders::logic;

TEST(orders_go_round)
{
    CHECK(logic::nextOrder(0) == 1);
    CHECK(logic::nextOrder(3) == 0);
    CHECK(logic::nextOrder(-1) == 0);
    CHECK(logic::nextOrder(9) == 0);
}

TEST(orders_one_a_press_and_hidden_till_released)
{
    logic::Chord chord;
    logic::Answer a = logic::press(chord, true, true, true);
    CHECK(a.order && a.hideDown);
    a = logic::press(chord, true, true, true);
    CHECK(!a.order && a.hideDown);
    a = logic::press(chord, true, false, true); // Guard let go first
    CHECK(!a.order && a.hideDown);
    a = logic::press(chord, true, false, false);
    CHECK(!a.order && !a.hideDown);
}

// Down on its own lets go of the lock-on, as ever.
TEST(orders_leave_plain_down_alone)
{
    logic::Chord chord;
    logic::Answer a = logic::press(chord, true, false, true);
    CHECK(!a.order && !a.hideDown);
    a = logic::press(chord, true, true, true); // Guard joins later
    CHECK(!a.order && !a.hideDown);
    logic::Chord alone;
    a = logic::press(alone, false, true, true); // nobody to order
    CHECK(!a.order && !a.hideDown);
}

TEST(tips_once_each_and_only_what_is_there)
{
    CHECK(logic::nextTip(0u, true, true) == 0);
    CHECK(logic::nextTip(1u, true, true) == 1);
    CHECK(logic::nextTip(0u, false, true) == logic::kOrderTip);
    CHECK(logic::nextTip(0xFu, true, false) == -1);
    CHECK(logic::nextTip(0x1Fu, true, true) == -1);
}
