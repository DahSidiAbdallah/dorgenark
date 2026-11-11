#pragma once

class PS2Runtime;

// Alchemax preview, on Toady's weapon combine screen's message line, from the game's own
// combine table (WeaponCombineLookup, 0x3C4280):
// - the cursor on a weapon, none picked yet: what it makes with each of your other weapons
//   of the same character ("+ Partner = Result", three lines, then how many more);
// - a weapon picked: what the cursor's weapon makes with it ("Makes: Result").
// Asked whether or not the weapons are maxed yet, so a fusion can be planned.
namespace rg::alchemaxpreview
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);

} // namespace rg::alchemaxpreview
