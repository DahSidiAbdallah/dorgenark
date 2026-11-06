#pragma once

class PS2Runtime;

// The maps' depth of field: the game blurs what is far from the camera by drawing a
// half-size copy of the frame over it. Off unless the menu's Distance Blur (or RG_DEPTH_BLUR=1).
namespace rg::sceneblur
{

// After loadELF().
void install(PS2Runtime &runtime);

void setDepthBlur(bool on);

} // namespace rg::sceneblur
