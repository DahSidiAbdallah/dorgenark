// Toady's page: how near a fusion is, and which only make one of their two again
// (src/toady_logic.h).

#include "check.h"
#include "toady_logic.h"

namespace toady = rg::toady::logic;

TEST(toady_remakes_one_of_its_two)
{
    // Innocent Fairies (1) + Snow Queens (2) = Snow Queens: the game's recipe, nothing gained.
    CHECK(toady::remakes(1, 2, 2));
    CHECK(toady::remakes(2, 1, 2));
    // Matriarch's Roses + Lovely Taps = Matriarch's Roses.
    CHECK(toady::remakes(5, 6, 5));
    // A new weapon is no remake, whatever its attack.
    CHECK(!toady::remakes(1, 2, 3));
}

TEST(toady_ready_comes_first)
{
    toady::Fusion ready;
    ready.ready = true;
    toady::Fusion both;
    both.a.owned = both.b.owned = true;
    toady::Fusion one;
    one.a.owned = true;
    CHECK(toady::nearness(ready) == toady::kReadyNow);
    CHECK(toady::nearness(both) >= toady::kOwnBoth);
    CHECK(toady::nearness(one) >= toady::kMissingOne && toady::nearness(one) < toady::kOwnBoth);
    CHECK_EQ(toady::nearness(toady::Fusion{}), 0);
}
