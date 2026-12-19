#pragma once

#include <cstdint>
#include <string>
#include <vector>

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

// Which Factory plans an item goes into, for the bubble under its cell (Dah 2026-12-19: on the
// line of the item's name it ran over long names; he asked for a box of its own, as the Settings
// screen's help line): the first two by name, then how many more.
inline std::string planCaption(const std::vector<std::string> &plans)
{
    if (plans.empty())
        return {};
    std::string text = (plans.size() > 1u ? "Plans: " : "Plan: ") + plans[0];
    if (plans.size() > 1u)
        text += ", " + plans[1];
    if (plans.size() > 2u)
        text += " +" + std::to_string(plans.size() - 2u);
    return text;
}

// The item grids (Items and Item Storage), in the game's 512 by 448 units: the first cell's
// top left, the cells' size, and how many rows show. The bubble goes under the cell, or over
// it on the last row, where the box of the item's name stands below.
constexpr float kGridLeft = 128.0f, kGridTop = 98.0f, kCellWidth = 42.0f, kCellHeight = 50.0f;
constexpr int kGridRows = 5;

struct CaptionPlace
{
    float x = 0.0f; // its middle
    float y = 0.0f; // its top, or its bottom when above
    bool above = false;
};

inline CaptionPlace captionPlace(int column, int row)
{
    CaptionPlace place;
    place.x = kGridLeft + (float(column) + 0.5f) * kCellWidth;
    place.above = row >= kGridRows - 1;
    place.y = kGridTop + float(place.above ? row : row + 1) * kCellHeight;
    return place;
}

} // namespace rg::menuequip::logic
