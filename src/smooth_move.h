#pragma once

class PS2Runtime;

// Smoother movement for the party's leader while exploring: turning, starting and
// stopping, and jumping (src/smooth_move.cpp).
namespace rg::smoothmove
{
// After loadELF().
void install(PS2Runtime &runtime);
// The leader turns smoothly toward the stick instead of snapping round (on by default).
void setSmoothTurning(bool on);
} // namespace rg::smoothmove
