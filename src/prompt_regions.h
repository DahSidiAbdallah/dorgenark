#pragma once

#include <cstdint>
#include <vector>

#include "gfx/backends/sdlgpu/sdlgpu_regions.h"

namespace dq8::gfx
{
class SdlGpuBackend;
}

// The PlayStation's buttons in the game's own pictures, outside the special characters
// (button_glyphs.h): the pause's "START button" and Square, the battle's. Each is known
// by its region's content, as the renderer hashes it, and drawn again as the prompt the
// player's keyboard or controller calls it (button_art.h's drawPrompt). Above 1x only:
// these are the larger versions of the regions the renderer asks the host for.
//
// RG_PROMPT_LOG=1 prints each region it answers. With RG_PROMPT_SAMPLES=1 only, the
// small regions drawn (up to 160x48) are kept as pictures in build/prompt-samples, and
// wider ones (up to 512x128, a whole line of text drawn as one picture) in its wide/
// folder: a few hundred at most, each once, for finding a screen's buttons among them.
namespace rg::prompts
{

// The renderer's question about a region, before Sharp letters'.
int regionLookup(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height,
                 std::vector<uint8_t> &rgba);
// The buttons' pictures alone, asked before the texture packs: a pack that
// redraws the game's words "START button" would keep them beside the player's
// own buttons. Shown as the PlayStation's, they are the pack's.
int buttonLookup(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height,
                 std::vector<uint8_t> &rgba);
bool wantsPalette(uint64_t clut);

// The game's memory, for knowing when a battle is on.
void setMemory(const uint8_t *rdram);
// The maps' icons redrawn, or the game's own.
void setMapIcons(bool on);

// Twice a second, after the prompts' looks are set: the regions drawn are let go when
// what they show changed.
void update(dq8::gfx::SdlGpuBackend &backend);

} // namespace rg::prompts
