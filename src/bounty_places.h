#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

class PS2Runtime;
struct R5900Context;

// The hunter bounties ("defeat 20 of these") and the rooms they are to be had in, for
// the full map: which of the monsters met in each room the player still has kills to
// make of.
//
// The way there is the game's own. A room (a numbered box of the map) belongs to rows of the planet's named areas; an encounter record goes with one of those rows and
// a story condition (PartyFindEncounterForKeyMaybe picks it); its groups name the
// monsters; and the bounties (Hunter menu) name a monster and a count. A bounty is told
// as the Hunter menu tells it: only once one of the monster has been defeated (until
// then the menu shows "?"), and nothing without the Hunter's License.
namespace rg::bountyplaces
{

struct Bounty
{
    int32_t monster = 0;
    int have = 0;
    int need = 0;
    std::string name;
    int where = 0; // told with the way to it: 1 on a floor above, -1 below
};

// A room with unfinished bounties, nearest done first: its middle, and its map block.
struct Spot
{
    std::array<float, 3> place{};
    int32_t block = 0; // -1 not known
    bool special = false; // a special target's own circle, not a room
    std::vector<Bounty> bounties;
};
// Those of the area the party is in, every floor of it. The game thread's. Only reads.
std::vector<Spot> spots(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime);

// Which area the party is in and its map, to know when to ask again.
uint32_t place(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime);

// Several rooms' bounties as one list, each once.
void merge(std::vector<Bounty> &into, const std::vector<Bounty> &from);

// One line of them no longer than `letters`: "Viper 12/20, Skull 3/25, +2".
std::string line(const std::vector<Bounty> &bounties, size_t letters);

} // namespace rg::bountyplaces
