// Items Never Run Out's rule (src/keep_items_logic.h).

#include "check.h"
#include "keep_items_logic.h"

namespace logic = rg::keepitems::logic;

// Using, selling or building with an item: the count stays.
TEST(keep_items_spending_keeps_the_count)
{
    CHECK(!logic::countStands(5, 4, 0));
    CHECK(!logic::countStands(1, 0, 0));
    CHECK(!logic::countStands(99, 0, 0));
}

// Getting more is never blocked.
TEST(keep_items_count_may_rise)
{
    CHECK(logic::countStands(5, 6, 0));
    CHECK(logic::countStands(0, 99, 0));
    CHECK(logic::countStands(5, 5, 0));
}

// Throwing away, moving a stack or the story taking one: the count falls as asked, so a
// moved stack is not in two places at once.
TEST(keep_items_moving_lets_the_count_fall)
{
    CHECK(logic::countStands(5, 0, 1));
    CHECK(logic::countStands(20, 7, 1));
    CHECK(logic::countStands(3, 2, 2));
}
