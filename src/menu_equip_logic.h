#pragma once

#include <cstdint>

// The parts of the item menu's "move marked items" job that need no game.
namespace rg::menuequip::logic
{

// The most a stack ever holds.
constexpr int16_t kStackMost = 99;

// The limit to go by for a stack: the game's own answer when it is a sensible
// one (1..99), otherwise 99, as before.
inline int16_t stackLimit(int32_t gameLimit)
{
    return gameLimit >= 1 && gameLimit <= kStackMost ? static_cast<int16_t>(gameLimit) : kStackMost;
}

// Whether a stack of the same kind can take more: it holds some, and less
// than its limit. A full stack of 20 potions has no room, though 20 is under 99.
inline bool stackHasRoom(int16_t count, int16_t limit)
{
    return count > 0 && count < limit;
}

// The Factory's plan flags (plan +0x14): bit 0 = the player owns the plan, bit 1 = it is
// solved, its item made (the game's own name screen shows the real item name only then).
constexpr uint8_t kPlanOwned = 1u;
constexpr uint8_t kPlanFinished = 2u;

// Whether a plan goes on the items' plan line: owned and not yet finished.
inline bool planStillToMake(uint8_t flags)
{
    return (flags & kPlanOwned) != 0u && (flags & kPlanFinished) == 0u;
}

// Whether a list of plans read from the Factory's table replaces the one kept. Only a table
// that could be read counts. On the Factory's plans screen the table is surely the game's,
// so its list counts even empty (every plan finished). Elsewhere (Items, Item Storage) an
// empty list could mean the table is not filled yet, so the kept list stays.
inline bool takePlanList(bool tableRead, bool onPlansScreen, bool empty)
{
    return tableRead && (onPlansScreen || !empty);
}

} // namespace rg::menuequip::logic
