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

// The line naming the Factory plans an item goes into, on the line of the item's name, at
// the box's right end and never over the name: from a fixed place it ran over long names
// ("Plasma Burst Circuit" under "Plan: Star-blasting ca", Dah 2026-12-19). Widths are the
// menu's letters estimated, a little wide (measured on that picture: 154 for "Plan: Star-blasting
// ca", the name 147), in the screen's units of 640 wide where the name starts at 121 and the
// box's text ends at 436, before the item's kind icon.
constexpr int kPlanNameX = 121, kPlanLineEnd = 436, kPlanGap = 12;

inline float letterWidth(char c)
{
    switch (c)
    {
    case 'i': case 'l': case '.': case ',': case '\'': case ':': case '!': case '|':
        return 4.0f;
    case ' ':
        return 6.0f;
    case 'm': case 'w': case 'M': case 'W':
        return 11.0f;
    default:
        return 8.0f;
    }
}

inline float textWidth(const std::string &text)
{
    float width = 0.0f;
    for (const char c : text)
        width += letterWidth(c);
    return width;
}

struct PlanLine
{
    std::string text; // empty: no room at all
    int x = 0;
};

// The longest that fits after a name of `nameWidth`: "Plan: <first>" (and " +n" for the
// others), its first name cut short with ".." when it must be, then "In a plan" (or
// "Plans: n"), else nothing.
inline PlanLine planLine(float nameWidth, const std::vector<std::string> &plans)
{
    PlanLine line;
    if (plans.empty())
        return line;
    const float room = float(kPlanLineEnd) - (float(kPlanNameX) + nameWidth + float(kPlanGap));
    const std::string more = plans.size() > 1u ? " +" + std::to_string(plans.size() - 1u) : std::string();
    const std::string &first = plans.front();
    std::string text = "Plan: " + first + more;
    for (size_t keep = first.size(); textWidth(text) > room && keep > 4u;)
        text = "Plan: " + first.substr(0, --keep) + ".." + more;
    if (textWidth(text) > room)
        text = plans.size() > 1u ? "Plans: " + std::to_string(plans.size()) : std::string("In a plan");
    if (textWidth(text) > room)
        return line;
    line.text = text;
    line.x = kPlanLineEnd - static_cast<int>(textWidth(text) + 0.5f);
    return line;
}

} // namespace rg::menuequip::logic
