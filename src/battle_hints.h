#pragma once

class PS2Runtime;

// Why a hit did nothing. Off unless asked for (battle_hints=1 in the settings file): nothing
// should come up over a battle; the Help sheets say it. say() is for the Insectors' messages.
//
// When the leader's attack lands for no damage (BattleUnitOnHit, 0x3B2210: no
// damage and the hit's flag 0x4 at +0x41, which it reports as a no-damage hit),
// the battle's own message window says what to try, in the words of the game's
// help sheets (Charge Attacks, Jump Attacks), on every blocked hit.
//
// The window is the one the game's own battle tips use (MesSlot0ShowText,
// 0x278E90). It is called from the object task's step, each frame in battle, as
// the game's tips are: that step's return goes to the function, which returns
// into the step's entry, so the step still runs in full on the same frame.
//
// RG_BATTLE_HINTS_LOG=1 logs each of the leader's hits that did no damage.
namespace rg::battlehints
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);

// A line for the same window, for anything else that wants to tell the player
// something (game thread). It waits for the field or a battle; with `anyMode` it
// goes up in whatever mode the next step runs, and is dropped if none does soon.
void say(const char *text, bool anyMode = false);

} // namespace rg::battlehints
