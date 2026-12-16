#include "items_menu.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <algorithm>

#include "game_call.h"
#include "insect_care.h"
#include "return_hook.h"
#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::itemsmenu
{
namespace
{

// The item description box's name line. MenuItemInfoPopupShow (0x2A33E0) has the item
// (its s2) write its name into the buffer at 0x4DB390 (its virtual +0x4C), then shows it
// with UiSetTextString(list, widget, text, 0), returning to 0x2A3590. There the name gains
// how many the bag and the storage hold: InvCountById(party, item, kind, 0), kind 0 the bag
// and 10 the bag then the storage.
constexpr uint32_t kSetTextString = 0x0028F510u;
constexpr uint32_t kNameShownReturn = 0x002A3590u;
constexpr uint32_t kNameBuffer = 0x004DB390u;
constexpr uint32_t kInvCountById = 0x003C78D0u;
constexpr uint32_t kGameData = 0x004B8B30u;
constexpr uint32_t kGameDataParty = 0x18u;
constexpr uint32_t kStackItem = 0x10u;
constexpr int32_t kKindBag = 0, kKindBagThenStorage = 10;
constexpr uint32_t kNameBytes = 96u;
// "Binding Frost  x1  +1 stored" (13 letters) already reached the owner's mark.
constexpr size_t kLongName = 10u;

PS2Runtime::RecompiledFunction g_setTextString = nullptr;
// A set Insector Trap's description: MenuItemInfoPopupShow writes "set at" with the area's
// name when the trap is in the current area (its UiSetTextString returning to 0x2A36E0), or
// only the planet when it is elsewhere (0x2A377C), into its menu's +0x72. To it are added
// whether the trap holds a catch (the record's +4) and, from elsewhere, the area noted when it
// was set. The item is a trap through InvObjCastToItem4B0 (kind 5), its record at +0x18.
constexpr uint32_t kTrapHereReturn = 0x002A36E0u;
constexpr uint32_t kTrapElsewhereReturn = 0x002A377Cu;
constexpr uint32_t kCastToTrap = 0x003D3CD0u;
constexpr uint32_t kTrapRecord = 0x18u;
constexpr uint32_t kRecordCaught = 0x4u;
constexpr uint32_t kDescriptionBytes = 160u;
std::atomic<bool> g_enabled{true};

uint32_t readWord(const uint8_t *rdram, uint32_t address)
{
    uint32_t value = 0u;
    address &= 0x1FFFFFFFu;
    if (address != 0u && address + 4u <= PS2_RAM_SIZE)
    {
        std::memcpy(&value, rdram + address, sizeof(value));
    }
    return value;
}

void trapDescription(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, bool here)
{
    const uint32_t text = getRegU32(ctx, 6) & 0x1FFFFFFFu;
    const uint32_t trap = callGame(rdram, ctx, runtime, kCastToTrap, {getRegU32(ctx, 18)});
    const uint32_t record = trap ? readWord(rdram, trap + kTrapRecord) : 0u;
    if (!text || !record || text + kDescriptionBytes > PS2_RAM_SIZE)
    {
        return;
    }
    const bool caught = static_cast<int16_t>(readWord(rdram, record + kRecordCaught) & 0xFFFFu) > 0;
    const std::string place = here ? std::string() : rg::insectcare::trapPlace(rdram, record);
    char *buffer = reinterpret_cast<char *>(rdram + text);
    char line[kDescriptionBytes] = {};
    if (!place.empty())
    {
        std::snprintf(line, sizeof(line), "Set at %s.", place.c_str());
    }
    else
    {
        std::snprintf(line, sizeof(line), "%s", buffer);
    }
    const size_t length = strnlen(line, sizeof(line) - 1u);
    std::snprintf(line + length, sizeof(line) - length, "\n%s",
                  caught ? "An Insector is inside!" : "Nothing caught yet.");
    std::memcpy(buffer, line, std::strlen(line) + 1u);
}

// The trap's commands explained. MenuItemCmdLabelsSet (0x2A6060..0x2A65EC) looks each row's
// label up (MsgTableLookup 0x28AA30), row by row; MenuItemCmdSetRowHighlight (0x2A1800, a3 the
// row) moves the highlight. While a trap command is highlighted, the description box (the
// widget MenuItemInfoPopupShow writes from 0x2A3794 or 0x2A37B0) says what it does; the item's
// own text comes back when the grid runs again (MenuItemGridState 0x2B1E10). Facts from the
// game's own lines ("Choose the food to place in the...", "This is a forcible recovery that
// will abandon the Insector you've caught and the food...").
constexpr uint32_t kMsgLookup = 0x0028AA30u;
constexpr uint32_t kLabelsFirst = 0x002A6060u, kLabelsEnd = 0x002A65ECu;
constexpr uint32_t kRowHighlight = 0x002A1800u;
constexpr uint32_t kGridState = 0x002B1E10u;
constexpr uint32_t kDescriptionReturns[] = {0x002A379Cu, 0x002A37B8u};
PS2Runtime::RecompiledFunction g_msgLookup = nullptr, g_rowHighlight = nullptr, g_gridState = nullptr;
std::vector<std::string> g_labels;
uint32_t g_descList = 0u, g_descWidget = 0u, g_descLine = 0u, g_descBuffer = 0u;
std::string g_descOriginal, g_nameShown;
uint32_t g_descStack = 0u; // the stack the box describes
uint32_t g_nameLine = 0u, g_nameBuffer = 0u;
bool g_explaining = false;

// setInfoOverride's, and how far the box's lines stand from where the game has them (its
// UiSetTextX(list, widget, x, line), the line's x first in what UiGetWidgetText answers).
constexpr uint32_t kSetTextX = 0x0028F590u, kGetWidgetText = 0x0028F620u;
bool g_override = false;
std::string g_overrideName, g_overrideText;
int g_overrideIndent = 0;
std::map<uint32_t, int> g_indented; // a line of the box, and its x as the game has it

void placeLine(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t list, uint32_t widget, uint32_t line)
{
    const auto moved = g_indented.find(line);
    if (!g_override && moved == g_indented.end())
        return;
    const uint32_t text = callGame(rdram, ctx, runtime, kGetWidgetText, {list, widget, line}) & 0x1FFFFFFFu;
    if (!text || text + 2u > PS2_RAM_SIZE)
        return;
    int16_t x = 0;
    std::memcpy(&x, rdram + text, sizeof(x));
    const int own = moved != g_indented.end() ? moved->second : x;
    if (g_override)
        g_indented[line] = own;
    else
        g_indented.erase(line);
    callGame(rdram, ctx, runtime, kSetTextX, {list, widget, static_cast<uint32_t>(own + (g_override ? g_overrideIndent : 0)), line});
}

// The text the game was about to write, ours in its place.
void putInstead(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, const std::string &text, uint32_t &buffer, uint32_t bytes)
{
    if (!buffer)
        buffer = runtime->guestMalloc(bytes, 16u);
    if (!buffer)
        return;
    const size_t length = std::min<size_t>(text.size(), bytes - 1u);
    std::memcpy(rdram + (buffer & 0x1FFFFFFFu), text.data(), length);
    rdram[(buffer & 0x1FFFFFFFu) + length] = 0u;
    ctx->r[6] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(buffer)));
}

const char *explainCommand(const std::string &label)
{
    if (label == "Setup")
        return "Set the trap down where you stand. The food\ninside draws Insectors in a few minutes.";
    if (label == "Place Food")
        return "Choose the food to put in the trap: it is\nwhat draws the Insectors to it.";
    if (label == "Discard Food")
        return "Throw away the food in this trap.";
    // RG_ITEMS_EXPLAIN_TEST: Move explained as Setup, to see the box on a save with no trap.
    static const bool testMove = std::getenv("RG_ITEMS_EXPLAIN_TEST") != nullptr;
    if (testMove && label == "Move")
        return explainCommand("Setup");
    if (label == "Recover")
        return "Pick the trap up again. A forced recovery (it\nasks first) loses the food and any Insector.";
    return nullptr;
}

void showDescription(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, const std::string &text)
{
    if (!g_descList || !g_descWidget)
        return;
    if (!g_descBuffer)
        g_descBuffer = runtime->guestMalloc(kDescriptionBytes, 16u);
    if (!g_descBuffer)
        return;
    // The name first, as the game writes the box: a write of the description alone left
    // the name line empty.
    if (!g_nameBuffer)
        g_nameBuffer = runtime->guestMalloc(kNameBytes, 16u);
    if (g_nameBuffer && !g_nameShown.empty())
    {
        const size_t n = std::min<size_t>(g_nameShown.size(), kNameBytes - 1u);
        std::memcpy(rdram + (g_nameBuffer & 0x1FFFFFFFu), g_nameShown.data(), n);
        rdram[(g_nameBuffer & 0x1FFFFFFFu) + n] = 0u;
        callGame(rdram, ctx, runtime, kSetTextString, {g_descList, g_descWidget, g_nameBuffer, g_nameLine});
    }
    const size_t length = std::min<size_t>(text.size(), kDescriptionBytes - 1u);
    std::memcpy(rdram + (g_descBuffer & 0x1FFFFFFFu), text.data(), length);
    rdram[(g_descBuffer & 0x1FFFFFFFu) + length] = 0u;
    callGame(rdram, ctx, runtime, kSetTextString, {g_descList, g_descWidget, g_descBuffer, g_descLine});
}

void afterLookup(uint8_t *rdram, R5900Context *ctx, PS2Runtime *, uint32_t)
{
    const uint32_t text = getRegU32(ctx, 2) & 0x1FFFFFFFu;
    if (text && text + 1u < PS2_RAM_SIZE)
        g_labels.emplace_back(reinterpret_cast<const char *>(rdram + text), strnlen(reinterpret_cast<const char *>(rdram + text), 40u));
}

void msgLookup(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t from = getRegU32(ctx, 31);
    if (g_enabled.load(std::memory_order_relaxed) && from >= kLabelsFirst && from < kLabelsEnd)
    {
        rg::hooks::callThen(g_msgLookup, rdram, ctx, runtime, &afterLookup, 0u);
        return;
    }
    g_msgLookup(rdram, ctx, runtime);
}

void rowHighlight(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const int row = static_cast<int16_t>(getRegU32(ctx, 7) & 0xFFFFu);
    g_rowHighlight(rdram, ctx, runtime);
    static const bool log = std::getenv("RG_ITEMS_LOG") != nullptr;
    if (log)
    {
        std::string all;
        for (const std::string &label : g_labels)
            all += label + "|";
        std::fprintf(stderr, "[items] row %d of %zu: %s\n", row, g_labels.size(), all.c_str());
    }
    if (!g_enabled.load(std::memory_order_relaxed) || row < 0 || static_cast<size_t>(row) >= g_labels.size())
        return;
    R5900Context call = *ctx;
    const std::string &label = g_labels[static_cast<size_t>(row)];
    // Setup and Place Food: the game's catch rules for where the party stands now.
    std::string hint;
    if ((label == "Setup" || label == "Place Food") && g_descStack)
    {
        const uint32_t trap = callGame(rdram, &call, runtime, kCastToTrap, {g_descStack});
        const uint32_t record = trap ? readWord(rdram, trap + kTrapRecord) : 0u;
        hint = record ? rg::insectcare::trapHint(rdram, &call, runtime, record, label == "Place Food") : std::string();
    }
    if (!hint.empty())
    {
        showDescription(rdram, &call, runtime, hint);
        g_explaining = true;
    }
    else if (const char *text = explainCommand(label))
    {
        showDescription(rdram, &call, runtime, text);
        g_explaining = true;
    }
    else if (g_explaining)
    {
        showDescription(rdram, &call, runtime, g_descOriginal);
        g_explaining = false;
    }
}

void gridState(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    // Back on the grid: the labels of the next popup start afresh, the item's text returns.
    g_labels.clear();
    if (g_explaining)
    {
        g_explaining = false;
        R5900Context call = *ctx;
        showDescription(rdram, &call, runtime, g_descOriginal);
    }
    g_gridState(rdram, ctx, runtime);
}

void setTextString(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    // RG_TRAP_HINT_LOG: at the first menu text, what can come to a trap where the party stands.
    static const bool trapLog = std::getenv("RG_TRAP_HINT_LOG") != nullptr;
    static uint32_t loggedArea = 0xFFFFFFFFu;
    const uint32_t partyNow = readWord(rdram, kGameData + kGameDataParty);
    const uint32_t areaNow = partyNow ? readWord(rdram, partyNow + 4u) & 0xFFFFu : 0u;
    if (trapLog && areaNow != loggedArea)
    {
        loggedArea = areaNow;
        R5900Context call = *ctx;
        rg::insectcare::logVisitors(rdram, &call, runtime);
    }
    const uint32_t returnPc = getRegU32(ctx, 31);
    static const bool textLog = std::getenv("RG_ITEMS_LOG") != nullptr;
    if (textLog && returnPc >= 0x002A33E0u && returnPc < 0x002A3900u)
    {
        const uint32_t t = getRegU32(ctx, 6) & 0x1FFFFFFFu;
        std::fprintf(stderr, "[items] text ra %08X list %08X widget %u: %.60s\n", returnPc, getRegU32(ctx, 4), getRegU32(ctx, 5),
                     t && t < PS2_RAM_SIZE ? reinterpret_cast<const char *>(rdram + t) : "-");
    }
    for (const uint32_t at : kDescriptionReturns)
    {
        const uint32_t text = getRegU32(ctx, 6) & 0x1FFFFFFFu;
        if (returnPc == at && text && text + 1u < PS2_RAM_SIZE)
        {
            g_descList = getRegU32(ctx, 4);
            g_descWidget = getRegU32(ctx, 5);
            g_descLine = getRegU32(ctx, 7);
            g_descStack = getRegU32(ctx, 18);
            g_descOriginal.assign(reinterpret_cast<const char *>(rdram + text),
                                  strnlen(reinterpret_cast<const char *>(rdram + text), kDescriptionBytes - 1u));
        }
    }
    const bool nameLine = returnPc == kNameShownReturn && (getRegU32(ctx, 6) & 0x1FFFFFFFu) == kNameBuffer;
    if (nameLine || returnPc == kDescriptionReturns[0] || returnPc == kDescriptionReturns[1])
    {
        placeLine(rdram, ctx, runtime, getRegU32(ctx, 4), getRegU32(ctx, 5), getRegU32(ctx, 7));
        if (g_override)
        {
            putInstead(rdram, ctx, runtime, nameLine ? g_overrideName : g_overrideText, nameLine ? g_nameBuffer : g_descBuffer,
                       nameLine ? kNameBytes : kDescriptionBytes);
            g_setTextString(rdram, ctx, runtime);
            return;
        }
    }
    if (g_enabled.load(std::memory_order_relaxed) && (returnPc == kTrapHereReturn || returnPc == kTrapElsewhereReturn))
    {
        trapDescription(rdram, ctx, runtime, returnPc == kTrapHereReturn);
    }
    if (g_enabled.load(std::memory_order_relaxed) && getRegU32(ctx, 31) == kNameShownReturn &&
        (getRegU32(ctx, 6) & 0x1FFFFFFFu) == kNameBuffer)
    {
        const uint32_t stack = getRegU32(ctx, 18);
        const uint32_t item = readWord(rdram, stack + kStackItem);
        const uint32_t party = readWord(rdram, kGameData + kGameDataParty);
        int16_t id = -1;
        if (item && party && (item & 0x1FFFFFFFu) + 2u <= PS2_RAM_SIZE)
        {
            std::memcpy(&id, rdram + (item & 0x1FFFFFFFu), sizeof(id));
        }
        if (id >= 0)
        {
            const auto count = [&](int32_t kind) {
                return static_cast<int32_t>(callGame(rdram, ctx, runtime, kInvCountById,
                                                     {party, static_cast<uint32_t>(id),
                                                      static_cast<uint32_t>(kind), 0u}));
            };
            const int32_t bag = count(kKindBag);
            const int32_t stored = count(kKindBagThenStorage) - bag;
            char *name = reinterpret_cast<char *>(rdram + kNameBuffer);
            const size_t length = strnlen(name, kNameBytes - 1u);
            // Short, so it clears the owner's mark and name on the right of an equipment's line:
            // a long name keeps only the numbers ("x1 (+1)").
            if (stored > 0 && length > kLongName)
            {
                std::snprintf(name + length, kNameBytes - length, "  x%d (+%d)", bag, stored);
            }
            else if (stored > 0)
            {
                std::snprintf(name + length, kNameBytes - length, "  x%d  +%d stored", bag, stored);
            }
            else if (bag > 0)
            {
                std::snprintf(name + length, kNameBytes - length, "  x%d", bag);
            }
        }
    }
    if (returnPc == kNameShownReturn)
    {
        const uint32_t t = getRegU32(ctx, 6) & 0x1FFFFFFFu;
        if (t && t + 1u < PS2_RAM_SIZE)
        {
            g_nameShown.assign(reinterpret_cast<const char *>(rdram + t), strnlen(reinterpret_cast<const char *>(rdram + t), kNameBytes - 1u));
            g_nameLine = getRegU32(ctx, 7);
        }
    }
    g_setTextString(rdram, ctx, runtime);
}

// Arrange by category. The Items menu's Arrange (MenuItemCmdPopupSelectState) has the game
// organize the bag, InvOrganize(party, 0, -1, mode): stacks merged and packed. Then the bag's
// stacks are laid out in category order, their places (+6) rewritten as the game's own moves
// do it (InvMoveItem swaps two stacks' +6): Recovery, Battle, Weapons, Sub-weapons, Clothes,
// Shields, Materials, Relics, Foods and bait, Insectron, the rest; within a kind by item, the
// bigger stack first. An item's kind is its +2.
constexpr uint32_t kInvOrganize = 0x003C50C0u;
constexpr uint32_t kBagFirst = 0x00465A08u, kBagLast = 0x00465A10u;
constexpr uint32_t kStackPlace = 0x6u, kStackCount = 0x14u;
PS2Runtime::RecompiledFunction g_organize = nullptr;
// The Arrange popup's choices: 1 Display items first (mode 0x23), 2 Display equipment first (0x13).
constexpr uint32_t kModeEquipmentFirst = 0x13u;

int kindRank(int8_t kind)
{
    switch (kind)
    {
    case 4: return 0;           // recovery
    case 5: case 7: return 1;   // battle items, crystals
    case 0: return 2;           // weapons
    case 1: return 3;           // sub-weapons
    case 2: return 4;           // clothes
    case 3: return 5;           // shields
    case 11: return 6;          // materials
    case 10: return 7;          // relics
    case 21: return 8;          // foods and bait
    case 12: case 13: return 9; // traps, cages, feed
    default: return 10;
    }
}

void arrangeByCategory(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t data)
{
    // data: the organize's kind (0 the bag) and mode (0x23 items first, 0x13 equipment first).
    const uint32_t kind = data >> 8u;
    const bool equipmentFirst = (data & 0xFFu) == kModeEquipmentFirst;
    if (!g_enabled.load(std::memory_order_relaxed) || kind != 0u)
    {
        return;
    }
    const uint32_t party = readWord(rdram, kGameData + kGameDataParty);
    const uint32_t pool = readWord(rdram, party + 0x168u);
    const uint32_t elements = readWord(rdram, pool + 0x8u), stride = readWord(rdram, pool + 0x10u);
    const uint32_t size = readWord(rdram, pool + 0x14u), used = readWord(rdram, pool + 0x20u);
    const int32_t first = static_cast<int32_t>(readWord(rdram, kBagFirst));
    const int32_t last = static_cast<int32_t>(readWord(rdram, kBagLast));
    struct Entry
    {
        uint32_t stack;
        int rank;
        int16_t id, count, place;
    };
    std::vector<Entry> bag;
    for (uint32_t index = 0u; pool && index < size && index < 4096u; ++index)
    {
        if (!(readWord(rdram, used + (index >> 5u) * 4u) & (1u << (index & 31u))))
        {
            continue;
        }
        const uint32_t stack = (elements + stride * index) & 0x1FFFFFFFu;
        const int16_t place = static_cast<int16_t>(readWord(rdram, stack + kStackPlace) & 0xFFFFu);
        const uint32_t item = readWord(rdram, stack + kStackItem) & 0x1FFFFFFFu;
        if (place < first || place > last || !item)
        {
            continue;
        }
        int rank = kindRank(static_cast<int8_t>(rdram[item + 2u]));
        if (equipmentFirst)
        {
            // Weapons, sub-weapons, clothes and shields (ranks 2 to 5) first, the rest after.
            rank = (rank >= 2 && rank <= 5) ? rank - 2 : rank + 4;
        }
        bag.push_back({stack, rank,
                       static_cast<int16_t>(readWord(rdram, item) & 0xFFFFu),
                       static_cast<int16_t>(readWord(rdram, stack + kStackCount) & 0xFFFFu), place});
    }
    std::stable_sort(bag.begin(), bag.end(), [](const Entry &a, const Entry &b) {
        if (a.rank != b.rank) return a.rank < b.rank;
        if (a.id != b.id) return a.id < b.id;
        if (a.count != b.count) return a.count > b.count;
        return a.place < b.place;
    });
    int16_t place = static_cast<int16_t>(first);
    for (const Entry &entry : bag)
    {
        std::memcpy(rdram + entry.stack + kStackPlace, &place, sizeof(place));
        ++place;
    }
}

void organize(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    rg::hooks::callThen(g_organize, rdram, ctx, runtime, &arrangeByCategory,
                        (getRegU32(ctx, 5) << 8u) | (getRegU32(ctx, 7) & 0xFFu));
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (!rg::timing::hookFunction(runtime, kInvOrganize, &organize, g_organize))
    {
        std::fprintf(stderr, "[rg] Items menu: Arrange by category is missing, see above\n");
    }
    if (const char *value = std::getenv("RG_ITEMS_MENU"))
    {
        g_enabled.store(*value != '0', std::memory_order_relaxed);
    }
    if (!rg::timing::hookFunction(runtime, kSetTextString, &setTextString, g_setTextString) ||
        !rg::timing::hookFunction(runtime, kMsgLookup, &msgLookup, g_msgLookup) ||
        !rg::timing::hookFunction(runtime, kRowHighlight, &rowHighlight, g_rowHighlight) ||
        !rg::timing::hookFunction(runtime, kGridState, &gridState, g_gridState))
    {
        std::fprintf(stderr, "[rg] Items menu: a hook is missing, see above\n");
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

void setInfoOverride(const std::string &name, const std::string &text, int indent)
{
    g_override = true;
    g_overrideName = name;
    g_overrideText = text;
    g_overrideIndent = indent;
}

void clearInfoOverride()
{
    g_override = false;
}

} // namespace rg::itemsmenu
