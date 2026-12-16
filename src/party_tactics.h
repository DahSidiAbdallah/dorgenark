#pragma once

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

// Whether Guard and Down give the allies a new order now: in battle, with an ally there.
bool canOrder();

} // namespace rg::partytactics
