#pragma once

#include <cstdint>

class PS2Runtime;

// Smoother movement for the party's leader while exploring: turning, starting and
// stopping, and jumping (src/smooth_move.cpp).
namespace rg::smoothmove
{
// After loadELF().
void install(PS2Runtime &runtime);
// The leader turns smoothly toward the stick instead of snapping round (on by default).
void setSmoothTurning(bool on);
// Shorter blends between standing, walking and running: less floaty (on by default).
void setSnappy(bool on);
// The party's leader as PlayerControlUpdate last found it (exploring and in battle); 0 none.
uint32_t leader();
// How much quicker the leader's blow swings for being struck on the run, 1 as a rule.
float attackRush();
} // namespace rg::smoothmove
