#pragma once

class PS2Runtime;

// Where to find a bounty's monsters, on the Battle Recorder's Hunting Record: a box by the
// selected row, like the Settings pages', lists the areas where the monster turns up in
// random battles now, for a bounty still to be done.
//
// All of it is the game's own data, read from the player's disc: each planet's encounter
// records (XX_encount_param: a room, its story conditions, its groups) and the groups'
// monsters (encount_group_param). Of the records of a room the game takes the first whose
// conditions hold (PartyFindEncounterForKeyMaybe, 0x3C99E0); so does this, by the game's
// own evaluator, so that no area is named where the monster no longer appears.
//
// No spoilers: an area is named only once one of its transporters has been found; until
// then "undiscovered place".
namespace rg::bountyhints
{

// After loadELF().
void install(PS2Runtime &runtime);

} // namespace rg::bountyhints
