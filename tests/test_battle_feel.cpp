// When the gun may cut a move short (src/battle_feel_logic.h).

#include "battle_feel_logic.h"
#include "check.h"

TEST(battle_feel_the_gun_cuts_into_swings_only)
{
    CHECK(rg::battlefeel::logic::gunCutsInto('\x83'));   // a character's own swing (Shift-JIS)
    CHECK(rg::battlefeel::logic::gunCutsInto('A'));
    CHECK(!rg::battlefeel::logic::gunCutsInto('#'));     // lifting, carrying, throwing, being hit
    CHECK(!rg::battlefeel::logic::gunCutsInto('\0'));    // no action
}
