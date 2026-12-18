#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "bounty_places.h"

class PS2Runtime;
struct R5900Context;

// The full map (FieldExploreModeUpdate's phase 0x190): whether it is open, and the area's
// quarries, told in a line over it. The map itself is the game's own.
namespace rg::fullmap
{

// After loadELF().
void install(PS2Runtime &runtime);

struct List
{
    bool mapOpen = false;
    // The quarries (bounty_places.h) of the area.
    std::string bounties;
};
// Any thread.
List list();

// The line over the full map (square_minimap.cpp tells which targets it drew).
void setBountyLine(const std::vector<rg::bountyplaces::Bounty> &shown);
bool bountyLineShown();
// The quarries of the area the party is in (the game thread's).
const std::vector<rg::bountyplaces::Spot> &bountySpots();
// The area they were found in (the party's location row, +0: the Factory 450), -1 none.
int bountyArea();
// The block of the area's transporter nearest a place (the Teleport page's map), -1 if
// none; known says whether there are any.
int nearestTransporterBlock(uint8_t *rdram, const R5900Context *ctx, float x, float y, float z, bool &known);

} // namespace rg::fullmap
