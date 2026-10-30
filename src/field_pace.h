#pragma once

class PS2Runtime;

// Walking in the field, for the party's leader.
//
// The game walks when the stick is tilted a little and runs past that;
// PlayerControlUpdate (0x1FC4A0) reads the stick with PadGetAnalogLXNorm and
// LYNorm (the calls returning to 0x1FC85C and 0x1FC868). Walking scales what
// they give it down to a light tilt, so the keyboard and a stick pushed all
// the way walk too: while L2 is held, or from one press of it to the next.
// Nothing changes in battle (the flag at 0x4821B8, IsInBattle).
namespace rg::fieldpace
{

// After loadELF().
void install(PS2Runtime &runtime);

void setWalk(bool on);
void setWalkToggles(bool on);

} // namespace rg::fieldpace
