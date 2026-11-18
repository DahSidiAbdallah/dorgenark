#pragma once

class PS2Runtime;

// How battles feel (src/battle_feel.cpp).
namespace rg::battlefeel
{
// After loadELF().
void install(PS2Runtime &runtime);
// The controller rumbles when the game vibrates the pad (on by default).
void setRumble(bool on);
// The gun cuts into a sword swing at any point (on by default).
void setChaining(bool on);
// R2 tapped in battle hops the leader aside (on by default).
void setDodge(bool on);
// A short freeze when a blow lands (on by default).
void setHitStop(bool on);
} // namespace rg::battlefeel
