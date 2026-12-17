#pragma once

#include <cstdint>

class PS2Runtime;

// The party's tactics, made clearer.
//
// The Tactics menu's four modes (options +0x24: 0 Fight Separately, 1 Pick Same
// Target, 2 Go All-Out, 3 Step Back) say what they do. The game does that for Go
// All-Out alone, in a notice after it is picked (MenuTacticsModeCloseState,
// 0x354A80, state 0x98 before 0x9A); the others now go through the same notice with
// a line of their own.
//
// "Allies Keep Distance": allies are run by scripts, whose AiCmdMoveToTarget
// (0x2C8C90) takes how near to come as a float. In a battle, for a party member
// other than the leader heading for someone outside the party, that distance is
// lengthened. Off by default: an ally with a sword may swing short of its target.
namespace rg::partytactics
{

// After loadELF().
void install(PS2Runtime &runtime);

void setKeepDistance(bool on);

// Orders from the battlefield: whether there is an ally to give them to, whether Guard is
// held for one now, the tactic in force (the Tactics menu's number, -1 for not known), and
// whether the allies are healing up.
bool canOrder();
// Orders on Guard and the arrows at all.
void setOrders(bool on);
bool ordering();
int order(const uint8_t *rdram);
bool healingUp();

} // namespace rg::partytactics
