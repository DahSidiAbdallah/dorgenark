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

// It lets go and stops softly: no frame loses more than a fifth of the run's pace.
TEST(momentum_speed_never_drops_at_once)
{
    logic::Carry carry;
    logic::begin(carry, 190.0f, true, true);
    float before = 190.0f / 60.0f;
    for (int frame = 0; frame < 30; ++frame)
    {
        const float way = logic::step(carry, 1.0f / 60.0f, -1.0f);
        CHECK(before - way < 0.2f * 190.0f / 60.0f);
        before = way;
    }
    CHECK(before <= 0.0f);
}

TEST(momentum_goes_as_far_at_30_as_at_60)
{
    logic::Carry a, b;
    logic::begin(a, 190.0f, true, true);
    logic::begin(b, 190.0f, true, true);
    float at60 = 0.0f, at30 = 0.0f;
    for (int frame = 0; frame < 60; ++frame)
        at60 += logic::step(a, 1.0f / 60.0f, -1.0f);
    for (int frame = 0; frame < 30; ++frame)
        at30 += logic::step(b, 1.0f / 30.0f, -1.0f);
    CHECK(std::abs(at60 - at30) < 1.0f);
}

TEST(momentum_turns_from_the_run_to_the_blow)
{
    const logic::Way run{1.0f, 0.0f}, blow{0.0f, 1.0f}, ahead{0.8f, 0.6f};
    CHECK(logic::turned(run, ahead, 0.0f).x > 0.99f);
    CHECK(std::abs(logic::turned(run, ahead, 1.0f).z - 0.6f) < 0.01f);
    // Struck to the side, back, or from standing: the blow's own way.
    CHECK(logic::turned(run, blow, 0.0f).z > 0.99f);
    CHECK(logic::turned({}, blow, 0.0f).z > 0.99f);
}

TEST(momentum_quicker_only_when_running)
{
    CHECK(logic::swing(0.0f) <= 1.0f);
    CHECK(logic::swing(190.0f) > 1.25f);
    CHECK(logic::swing(900.0f) <= 1.0f + logic::kQuickest + 0.001f);
}
