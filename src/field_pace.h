#pragma once

class PS2Runtime;

// Walking in the field, for the party's leader.
//
// The game walks when the stick is tilted a little and runs past that;
// PlayerControlUpdate (0x1FC4A0) reads the stick with PadGetAnalogLXNorm and
// LYNorm (the calls returning to 0x1FC85C and 0x1FC868, X kept in f21). In
// the field any tilt is taken as a full push, so a light tilt runs too, and
// L2 walks: the stick scaled down to a light tilt, the keyboard's too, while
// L2 is held or from one press of it to the next (`walk_mode`, Hold or
// Toggle). Nothing changes in battle (the flag at 0x4821B8, IsInBattle).
namespace rg::fieldpace
{

// After loadELF().
void install(PS2Runtime &runtime);

// L2 walks from one press to the next instead of while held.
void setWalkToggles(bool on);

} // namespace rg::fieldpace
