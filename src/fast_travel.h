#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "bounty_places.h"

class PS2Runtime;
struct R5900Context;

// Fast travel from the full map (Select in the field).
//
// With the full map open (FieldExploreModeUpdate's phase 0x190, which asks
// PadIsTriggered(Select) every frame at 0x283DDC to close it), the d-pad
// moves a selection over the transporters the player has already activated
// in the area the party is in (every floor of it), and the map glides to the
// one chosen; Cross travels there. The map is then closed the game's own way
// (the Select answer is turned into a yes) and the warp is queued with the
// requests the transporter menu's Teleport pushes (mode 5 between the two
// warp fades, 0x320 and 0x321) after filling the same warp record at
// 0x4D7E00. Nothing is written to the save.
//
// With the menu's game option `fast_travel` ("Fast travel from the map"), or
// RG_FAST_TRAVEL=1. Off by default.
namespace rg::fasttravel
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);
bool enabled();

// What the menu draws over the map while it is open: the area's name, its
// activated transporters' names, in order, and the one chosen (-1 none yet;
// no names: none found in this area). Any thread.
struct List
{
    bool open = false;
    int selected = 0;
    std::string area;
    std::vector<std::string> names;
    // The quarries (bounty_places.h) of the area, a line under the full map.
    std::string bounties;
    // The full map is open, with the picker or (away from a transporter) without it.
    bool mapOpen = false;
};
List list();

// Whether the full map is open with the picker (the game thread's; the minimap asks).
bool pickerOpen();
// The line under the full map (square_minimap.cpp tells which targets it drew).
void setBountyLine(const std::vector<rg::bountyplaces::Bounty> &shown);
bool bountyLineShown();
// The quarries of the area the party is in (the game thread's),
// and the block the map is turned to: the chosen transporter's, -1 the party's own.
const std::vector<rg::bountyplaces::Spot> &bountySpots();
// The area they were found in (the party's location row, +0: the Factory 450), -1 none.
int bountyArea();
int viewedBlock();
// The block of the area's transporter nearest a place (the picker's list, or one built
// for the Teleport page), -1 if none; known says whether there are any.
int nearestTransporterBlock(uint8_t *rdram, const R5900Context *ctx, float x, float y, float z, bool &known);

} // namespace rg::fasttravel
