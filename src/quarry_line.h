#pragma once

#include <cstdint>
#include <string>

class PS2Runtime;
struct R5900Context;

// The quarries' line at the top of the full map, in the game's own letters.
namespace rg::quarryline
{

// From a draw task, the game thread, each frame the map is open.
void draw(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, const std::string &bounties);

void install(PS2Runtime &runtime);

} // namespace rg::quarryline
