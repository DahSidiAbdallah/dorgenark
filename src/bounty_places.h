#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

class PS2Runtime;
struct R5900Context;

// The red circles with a "?" (the game's Thinking Circles) there now, for the maps: a
// quarry's still to be hunted, which is there once the party holds its sheet,
// bought at the Galaxy Corporation, and comes out when that sheet is used in the circle,
// or one the story puts up for a while, where a key item opens the way.
//
// Only these have a place. The Hunter menu's other bounties (defeat 25 of a monster) are
// counted over random battles and are to be found nowhere in particular: they were marked
// too at first, in the middle of each room they can turn up in, and Dah went to the marks
// and found nothing there (2026-12-12). He wants no marks for random battles.
namespace rg::bountyplaces
{

struct Bounty
{
    int32_t monster = 0;
    int have = 0;
    int need = 0;
    std::string name;
    std::string area; // where, in its sheet's words: "Factory/3A Hall"
    int where = 0;    // told once near it: 1 well above the party, -1 well below
};

// A quarry whose beast is beaten (its kills counted): its circle is taken off the maps,
// though the game keeps it up for a while after the kill (Dah, 2026-12-12: the "?" stayed).
inline bool beaten(const Bounty &bounty)
{
    return bounty.have >= bounty.need;
}

// A circle, its map block, and its quarry (none for the story's).
struct Spot
{
    std::array<float, 3> place{};
    int32_t block = 0; // -1 not known
    int32_t nearBlock = -1; // its floor, or the floor of the room nearest to it when it lies off every floor
    std::vector<Bounty> bounties;
};
// Those of the area the party is in, every floor of it. The game thread's. Only reads.
std::vector<Spot> spots(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime);

// Which area the party is in and its map, to know when to ask again.
uint32_t place(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime);

// Several places' quarries as one list, each once.
void merge(std::vector<Bounty> &into, const std::vector<Bounty> &from);

// One line of them no longer than `letters`: "Strike Ogre: Factory/3A Hall, +1".
std::string line(const std::vector<Bounty> &bounties, size_t letters);

} // namespace rg::bountyplaces
