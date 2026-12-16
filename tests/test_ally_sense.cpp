// Allies that learn what a shielded enemy needs (src/ally_sense_logic.h).

#include "ally_sense_logic.h"
#include "check.h"

namespace logic = rg::allysense::logic;
using logic::Way;

TEST(sense_plain_enemy_gets_plain_blows)
{
    logic::Enemy enemy;
    logic::hit(enemy, Way::Plain, false, true);
    CHECK(logic::wanted(enemy) == Way::Plain);
    logic::hit(enemy, Way::Plain, false, false); // a miss teaches nothing
    CHECK(logic::wanted(enemy) == Way::Plain);
}

TEST(sense_tries_each_way_then_keeps_what_worked)
{
    logic::Enemy enemy;
    logic::hit(enemy, Way::Plain, true, false);
    CHECK(logic::wanted(enemy) == Way::Charge);
    logic::hit(enemy, Way::Charge, true, false);
    CHECK(logic::wanted(enemy) == Way::Jump);
    logic::hit(enemy, Way::Jump, false, true);
    CHECK(logic::wanted(enemy) == Way::Jump);
}

TEST(sense_learns_from_the_player)
{
    logic::Enemy enemy;
    logic::hit(enemy, Way::Plain, true, false);
    logic::hit(enemy, Way::Shot, false, true); // the player's
    CHECK(logic::wanted(enemy) == Way::Shot);
}

// The shield broken, the string again; the shield back, what broke it at once.
TEST(sense_shield_down_and_up_again)
{
    logic::Enemy enemy;
    logic::hit(enemy, Way::Plain, true, false);
    logic::hit(enemy, Way::Charge, false, true);
    logic::hit(enemy, Way::Plain, false, true);
    CHECK(logic::wanted(enemy) == Way::Plain);
    logic::hit(enemy, Way::Plain, true, false);
    CHECK(logic::wanted(enemy) == Way::Charge);
}

TEST(sense_only_a_strings_first_blow_is_traded)
{
    CHECK(logic::opens("\x8D\x55\x8C\x82" "1"));  // 攻撃1
    CHECK(!logic::opens("\x8D\x55\x8C\x82" "5")); // 攻撃5
    CHECK(logic::opens("\x8D\x55\x8C\x82"));      // ステップ攻撃 ends so
}

TEST(sense_never_gives_up)
{
    logic::Enemy enemy;
    for (const Way way : {Way::Plain, Way::Charge, Way::Jump, Way::Shot})
    {
        logic::hit(enemy, way, true, false);
    }
    CHECK(logic::wanted(enemy) == Way::Charge);
}
