#pragma once

#include "ps2_runtime.h"

// The Factory (game mode 16) at 60 frames a second.
//
// Everything in it counts frames: the machines, the parts' drops, the floor
// cursor, the camera and the menus. So those steps still run 30 times a
// second, on the logic frames (rg::timing::logicFrame), as whole steps: a
// production takes as long as it always did. What they moved (the camera, the
// cursor, the models, the menus' widgets) is shown on its way between one
// step and the next, and put back where the game left it before its next
// step reads it. RG_FACTORY_30=1: the console's 30 frames, as before.
namespace rg::factory60
{

// After rg::timing::install().
void install(PS2Runtime &runtime);

// The "factory_sixty" setting (on unless told otherwise); Classic turns it off.
void setEnabled(bool on);

// At each update of the scene, on the game's thread: whether this frame's Factory runs at
// 60, so that its flip need not wait two vblanks.
bool beginFrame();

} // namespace rg::factory60
