#pragma once

#include <cstdint>
#include <vector>

class PS2Runtime;

// The Alchemax Almanac (Toady's combine screen): every fusion the game's table knows, shown
// as the game's own icons, in full when you own both weapons and as a silhouette otherwise,
// with filters, and fused from the page through the game's own confirm.
namespace rg::alchemaxalmanac
{

// A recipe: two weapons' definitions, the one they make, and their owner.
struct Fusion
{
    uint32_t a;
    uint32_t b;
    uint32_t result;
    uint16_t owner;
};

// After loadELF().
void install(PS2Runtime &runtime);

// The recipes, once the combine screen has been opened (game thread).
const std::vector<Fusion> &fusions();

} // namespace rg::alchemaxalmanac
