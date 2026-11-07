#pragma once

class PS2Runtime;

// The maps' depth of field: the game blurs what is far from the camera by drawing a
// half-size copy of the frame over it. On, as the game has it, unless the menu's Distance Blur is off (or RG_DEPTH_BLUR=0).
namespace rg::sceneblur
{

// After loadELF().
void install(PS2Runtime &runtime);

void setDepthBlur(bool on);

} // namespace rg::sceneblur
