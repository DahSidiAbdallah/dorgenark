// The run carried into a blow (src/attack_momentum_logic.h).

#include "attack_momentum_logic.h"
#include "check.h"

namespace logic = rg::momentum::logic;

namespace
{
float whole(logic::Carry carry, float gap)
{
    float way = 0.0f;
    for (int frame = 0; frame < 120; ++frame)
    {
        way += logic::step(carry, 1.0f / 60.0f, gap < 0.0f ? gap : gap - way);
    }
    return way;
}
} // namespace

TEST(momentum_sprint_carries_about_a_metre)
{
    logic::Carry carry;
    logic::begin(carry, 190.0f, true, true);
    const float way = whole(carry, -1.0f);
    CHECK(way > 15.0f && way < 30.0f);
}

TEST(momentum_standing_blow_stays_put)
{
    logic::Carry carry;
    logic::begin(carry, 0.0f, true, true);
    CHECK(whole(carry, -1.0f) <= 0.0f);
    logic::begin(carry, 100.0f, false, false); // mid-string, the stick let go
    CHECK(whole(carry, -1.0f) <= 0.0f);
}

TEST(momentum_never_runs_through_the_target)
{
    logic::Carry carry;
    logic::begin(carry, 500.0f, true, true);
    CHECK(whole(carry, 40.0f) <= 40.0f - logic::kReach + 0.01f);
    CHECK(whole(carry, 10.0f) <= 0.0f);
}

TEST(momentum_quicker_only_when_running)
{
    CHECK(logic::swing(0.0f) <= 1.0f);
    CHECK(logic::swing(190.0f) > 1.25f);
    CHECK(logic::swing(900.0f) <= 1.0f + logic::kQuickest + 0.001f);
}
