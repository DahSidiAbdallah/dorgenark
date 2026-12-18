#pragma once

#include <cstdint>

struct R5900Context;
class PS2Runtime;

// The maps' depth of field: the game blurs what is far from the camera by drawing a
// half-size copy of the frame over it. On, as the game has it, unless the menu's Distance Blur is off (or RG_DEPTH_BLUR=0).
namespace rg::sceneblur
{

// After loadELF().
void install(PS2Runtime &runtime);

void setDepthBlur(bool on);

// Before the status task draws: the 3D scene is whole, and its finish (smooth edges,
// reflections) must not take in the names, the compass or the button guide.
void beforeStatus(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime);

} // namespace rg::sceneblur
