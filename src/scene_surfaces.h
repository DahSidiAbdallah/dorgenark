#pragma once

#include <cstdint>

class PS2Runtime;
struct R5900Context;
namespace dq8::gfx
{
struct SdlGpuSceneView;
}

// What the scene's finishing passes need to know of the place besides its depth: where its
// water lies, from the game's own collision, and which way the sun stands.
namespace rg::surfaces
{

// Adds both to `view`, whose axes and eye are set. Once a frame, on the game's thread.
void describe(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, dq8::gfx::SdlGpuSceneView &view);

} // namespace rg::surfaces
