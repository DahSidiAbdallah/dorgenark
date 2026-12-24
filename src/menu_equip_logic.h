#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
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

// The Factory's plans as the disc has them (factory_2_en.pac): what each makes and its
// materials, and the hints that give them: the flag the save sets once the player has it, the
// plan it is for, and which materials it names (the others stay a riddle). The game has them in
// memory only while its Factory is open.
struct DiscPlan
{
    int id = 0, product = 0;
    std::vector<int> materials;
};

struct DiscHint
{
    int flag = 0, plan = 0;
    std::vector<bool> named; // in the order of the plan's materials
};

// The rows of one of a pack's tables: its kind and its values. The table's file starts with the
// count of rows; a row is its kind (2 bytes), how many values (1), 2 bits a value for its type,
// padded to 4, and 4 bytes a value. In a pack, each file has a head: its name (0x40 bytes),
// the head's size, the file's, and how far the next one is.
struct DiscRow
{
    int kind = 0;
    std::vector<int32_t> values;
};

inline std::vector<DiscRow> discRows(const std::vector<uint8_t> &pack, const char *name)
{
    std::vector<DiscRow> out;
    const auto word = [&](size_t at) {
        uint32_t value = 0u;
        if (at + 4u <= pack.size())
            std::memcpy(&value, pack.data() + at, 4u);
        return value;
    };
    for (size_t head = 0u; head + 0x50u <= pack.size();)
    {
        const uint32_t headSize = word(head + 0x40u), size = word(head + 0x44u), next = word(head + 0x48u);
        if (std::strncmp(reinterpret_cast<const char *>(pack.data() + head), name, std::strlen(name)) == 0)
        {
            const size_t file = head + headSize, end = std::min<size_t>(pack.size(), file + size);
            const uint32_t count = word(file);
            size_t at = file + 0x10u;
            for (uint32_t i = 0u; i < count && at + 4u <= end; ++i)
            {
                DiscRow row;
                row.kind = pack[at] | pack[at + 1u] << 8;
                const size_t values = pack[at + 2u];
                const size_t first = file + ((at - file + 3u + (values + 3u) / 4u + 3u) & ~size_t{3});
                if (first + values * 4u > end)
                    break;
                for (size_t v = 0u; v < values; ++v)
                    row.values.push_back(static_cast<int32_t>(word(first + v * 4u)));
                out.push_back(std::move(row));
                at = first + values * 4u;
            }
            break;
        }
        if (next == 0u || next == 0xFFFFFFFFu)
            break;
        head += next;
    }
    return out;
}

constexpr int kDiscHead = 4, kDiscMaterial = 100;

inline std::vector<DiscPlan> discPlans(const std::vector<DiscRow> &rows)
{
    std::vector<DiscPlan> out;
    for (const DiscRow &row : rows)
        if (row.kind == kDiscHead && row.values.size() >= 2u)
            out.push_back({row.values[0], row.values[1], {}});
        else if (row.kind == kDiscMaterial && !row.values.empty() && !out.empty())
            out.back().materials.push_back(row.values[0]);
    return out;
}

inline std::vector<DiscHint> discHints(const std::vector<DiscRow> &rows)
{
    std::vector<DiscHint> out;
    for (const DiscRow &row : rows)
        if (row.kind == kDiscHead && row.values.size() >= 3u)
            out.push_back({row.values[2], row.values[1], {}});
        else if (row.kind == kDiscMaterial && row.values.size() >= 2u && !out.empty())
            out.back().named.push_back((row.values[1] & 1) != 0);
    return out;
}

// Which plans still to make name each item, as the game's Factory works it out when it opens
// (0x3E7AE0): a plan is the player's by any of its hints, and each hint adds the materials it
// names. `has`: a flag of the save; `finished`: a product; `name`: the plan's own name.
template <typename Has, typename Finished, typename Name>
std::map<int, std::vector<std::string>> plansByItem(const std::vector<DiscPlan> &plans, const std::vector<DiscHint> &hints,
                                                    Has has, Finished finished, Name name)
{
    std::map<int, std::vector<std::string>> use;
    for (const DiscPlan &plan : plans)
    {
        std::vector<bool> named(plan.materials.size(), false);
        for (const DiscHint &hint : hints)
            if (hint.plan == plan.product && has(hint.flag))
                for (size_t i = 0u; i < named.size() && i < hint.named.size(); ++i)
                    named[i] = named[i] || hint.named[i];
        if (std::find(named.begin(), named.end(), true) == named.end() || finished(plan.product))
            continue;
        const std::string called = name(plan.product);
        for (size_t i = 0u; i < named.size() && !called.empty(); ++i)
            if (named[i])
                use[plan.materials[i]].push_back(called);
    }
    return use;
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
