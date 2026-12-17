#pragma once

#include <cstdint>
#include <string>
#include <vector>

class PS2Runtime;
struct R5900Context;

// Insectors that are easy to raise (the menu's "Easy Insector Care").
//
// Feeding fills an Insector's satiety to the limit, and it will not eat again
// ("doesn't look particularly hungry") until that has fallen below a share of it
// (InsectItemSatietyUnderCap, 0x3D1510), which players put at about five minutes.
// Feeding and combining
// also take from its life (the byte at +0x1A of its record, the game's own debug
// text shows it as LIFE:%d/%d, changed through InsectItemAddGrowthLeft, 0x3D1C50);
// with none left it gains nothing more. With this on it always counts as hungry,
// and its life never falls. The menu's hungry marker therefore always shows.
//
// Insector Traps go wherever the placing cursor is allowed: not on water, on the
// Dorgenark or by an event's object (InsectCageMgrUpdate, 0x39A620), which refuses
// with a sound alone. A trap's visitors come by time (CageRecTick, 0x3D0630) and
// are reported only when the Items menu opens. With this on, the field's message
// window says why a spot was refused and when a trap has caught an Insector
// (rg::battlehints::say).
namespace rg::insectcare
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);

// Where a trap's record (its +0x18) was set, as noted when it was set ("Juraika: Path to the
// Ruins"), or "" when that was before the place was noted (game thread).
// Where a trap stands now (the party's spot), from the game's own catch rules: on Setup, how
// many kinds live here and this trap can catch, and how its food suits them; with foodPage,
// the foods they like. Empty when record is no trap.
std::string trapHint(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t record, bool foodPage);

// RG_TRAP_HINT_LOG: what can come to a trap where the party stands.
void logVisitors(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime);
// An Insector that can come to a trap set where the party stands.
struct Visitor
{
    uint16_t id = 0;
    int chance = 0;         // in a hundred, with this trap
    uint16_t foods[3] = {}; // the favourite, which makes it sure, and two liked ones
};
// Those of this spot, by a trap's definition (0 the first kind) and the food in it; false when
// none can come. `listed`: the area's list is there at all.
bool visitorsHere(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t trapDef, uint16_t food,
                  std::vector<Visitor> &out, bool *listed = nullptr);
// From the menu, where the area's name is at hand: for the trap about to be set.
void rememberPlace(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime);
std::string trapPlace(const uint8_t *rdram, uint32_t record);

} // namespace rg::insectcare
