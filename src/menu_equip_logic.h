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

// Item Storage's plan box, in the bounty hint's style: a copy of the frame of the box with the
// item's name, under the selected row of the grid, or over it where it would reach that box.
constexpr int kStorageCellTop = 99;     // the first row's top on the screen
constexpr int kStorageCellStep = 50;    // from one row to the next
constexpr int kStorageCellHeight = 45;
constexpr int kStorageItemBoxTop = 350; // the box with the item's name
constexpr int kPlanBoxGap = 2;
constexpr int kPlanLineHeight = 22, kPlanLetterHeight = 16, kPlanBoxPad = 10;
constexpr int kPlanBoxMostLines = 3;

inline int planBoxHeight(int lines)
{
    return 2 * kPlanBoxPad + kPlanLetterHeight + (lines - 1) * kPlanLineHeight + 2 * 6;
}

inline int planBoxTop(int row, int height)
{
    const int cellTop = kStorageCellTop + row * kStorageCellStep;
    const int under = cellTop + kStorageCellHeight + kPlanBoxGap;
    return under + height <= kStorageItemBoxTop ? under : cellTop - kPlanBoxGap - height;
}

// The text's top in the box: the lines in its middle.
inline int planTextY(int height, int lines)
{
    return (height - (lines - 1) * kPlanLineHeight - kPlanLetterHeight) / 2;
}

// One piece of the frame, x, y, width and height, made `wider` and `taller`: the right and
// bottom pieces move, the middle ones stretch, as the bounty hint does with its bar.
inline void stretchPiece(int16_t at[4], int frameWidth, int frameHeight, int wider, int taller)
{
    const int x = at[0], y = at[1], w = at[2], h = at[3];
    at[0] = static_cast<int16_t>(x + (x > frameWidth / 2 ? wider : 0));
    at[2] = static_cast<int16_t>(w + (w > frameWidth / 2 ? wider : 0));
    at[1] = static_cast<int16_t>(y + (y >= frameHeight - 16 ? taller : 0));
    at[3] = static_cast<int16_t>(h + (h > 16 && y < frameHeight - 16 ? taller : 0));
}

// "Plan: A" or "Plans: A, B, C" in lines no wider than `room`, at most kPlanBoxMostLines; the
// names that don't fit become "+n" at the end of the last line.
template <typename Width>
std::string planText(const std::vector<std::string> &names, Width width, int room)
{
    if (names.empty())
        return "";
    std::vector<std::string> lines{names.size() == 1u ? "Plan:" : "Plans:"};
    size_t shown = 0u;
    for (; shown < names.size(); ++shown)
    {
        const std::string word = names[shown] + (shown + 1u < names.size() ? "," : "");
        const std::string joined = lines.back() + " " + word;
        if (width(joined) <= room)
        {
            lines.back() = joined;
            continue;
        }
        if (static_cast<int>(lines.size()) == kPlanBoxMostLines)
            break;
        lines.push_back(word);
    }
    if (shown < names.size())
    {
        // Room for "+n": names come off the last line until it fits.
        std::string &last = lines.back();
        const std::string more = " +" + std::to_string(names.size() - shown);
        while (width(last + more) > room && last.find(' ') != std::string::npos)
        {
            last.erase(last.rfind(' '));
            --shown;
        }
        if (!last.empty() && last.back() == ',')
            last.pop_back();
        last += " +" + std::to_string(names.size() - shown);
    }
    std::string text;
    for (size_t i = 0u; i < lines.size(); ++i)
        text += (i ? "\n" : "") + lines[i];
    return text;
}

} // namespace rg::menuequip::logic
