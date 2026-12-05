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
// The stick's way in the world (x, z), turned by the camera, during this frame's
// player control (false when the stick gave none this frame).
bool stickWorld(float out[2]);
} // namespace rg::smoothmove
