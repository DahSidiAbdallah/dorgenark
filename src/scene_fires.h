#pragma once

class PS2Runtime;
namespace dq8::gfx { struct SdlGpuSceneView; }

// The fires of the place, for the light they throw on who stands by them ("fire_light";
// fire_logic.h): asked of the game's own list as it draws their glow.
namespace rg::fires
{
void install(PS2Runtime &runtime);
// Which give light now, into the view the renderer gets. Once a frame, from the game's thread.
void describe(dq8::gfx::SdlGpuSceneView &view);
} // namespace rg::fires
