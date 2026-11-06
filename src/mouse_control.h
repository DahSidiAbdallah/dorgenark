#pragma once

#include <cstdint>

class PS2Runtime;
namespace dq8::gfx
{
class SdlGpuBackend;
}

// The mouse ("Mouse Control").
//
// In the field and in battle the mouse is the right stick (the camera), held inside
// the window; left click is Cross (the sword, talking), right click Square (the gun),
// the middle button Circle (the jump). Everywhere else the pointer is free:
// left click is Cross, right click Circle, the wheel L1 and R1, and on a screen whose
// list this knows the cursor walks to the cell under the pointer, by the d-pad presses
// a player would make, so that sounds, dimmed rows and scrolling stay the game's.
namespace rg::mousecontrol
{

// After loadELF().
void install(PS2Runtime &runtime);

// Once a pump, on the window's thread.
void update(dq8::gfx::SdlGpuBackend &backend, bool menuOpen);

void setEnabled(bool on);
// Percent of the usual camera speed.
void setSpeed(int percent);

} // namespace rg::mousecontrol
