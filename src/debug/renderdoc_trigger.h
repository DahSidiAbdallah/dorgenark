#pragma once

namespace rg::debug
{
// Once a presented frame, from the presenter's loop: triggers the RenderDoc
// captures RG_RENDERDOC_AT asks for (renderdoc_trigger.cpp).
void renderdocTick();
// The next frame captured now, if the game runs under RenderDoc; false if not.
bool renderdocCaptureNow();
} // namespace rg::debug
