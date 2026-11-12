#include "alchemax_preview.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "alchemax_almanac.h"
#include "game_call.h"
#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::alchemaxpreview
{
namespace
{

// Toady's Alchemax screen. MenuWeaponCombineUpdate(menu, input) runs it each frame; its step
// is the menu's +0x95, 1 and 2 while weapons are picked from the grid (the weapon picked
// first carries bit 0x1 of its +0xA, and WeaponCombineCheck pairs the cursor's with it).
constexpr uint32_t kCombineUpdate = 0x00362920u;
constexpr uint32_t kMenuStep = 0x95u;
constexpr uint32_t kMenuEntries = 0x88u;
constexpr uint8_t kStepPickFirst = 1u, kStepPickSecond = 2u;
// MenuWeaponCombineShowMsg(menu, text, 0): the screen's message line.
constexpr uint32_t kShowMessage = 0x00362490u;
// The cursor: the entry list's tag 3 (UiEntryListFindByTag), its column at +0x14 and row at
// +0x16, on the item grid's page (the grid object at 0x482374, its page at +0x11); the stack
// there, InvFindByCategoryIndex(party, 0, page, column, row, 0).
constexpr uint32_t kFindEntryByTag = 0x0028EA40u;
constexpr uint32_t kFindByCategoryIndex = 0x003C86E0u;
constexpr uint32_t kMenuItemGrid = 0x00482374u;
constexpr uint32_t kGridPage = 0x11u;
constexpr uint32_t kItemIsWeapon = 0x003D46C0u;
// WeaponCombineLookup(party, weapon A's item, A's byte, B's item, B's byte, &int, &byte,
// &byte, then on the stack &int, 0, 0, 0): the item the pair makes, or 0, as
// WeaponCombineCheck asks it. A stack's byte is its virtual +0xA8.
constexpr uint32_t kCombineLookup = 0x003C4280u;
constexpr uint32_t kStackByteMethod = 0xA8u;

constexpr uint32_t kGameData = 0x004B8B30u;
constexpr uint32_t kGameDataParty = 0x18u;
constexpr uint32_t kPartyPool = 0x168u;
constexpr uint32_t kPoolElements = 0x8u;
constexpr uint32_t kPoolStride = 0x10u;
constexpr uint32_t kPoolSize = 0x14u;
constexpr uint32_t kPoolUsed = 0x20u;
constexpr uint32_t kBagFirst = 0x00465A08u;
constexpr uint32_t kBagLast = 0x00465A10u;
constexpr uint32_t kStackPlace = 0x6u;
constexpr uint32_t kStackFlags = 0xAu;
constexpr uint8_t kStackPicked = 0x1u;
constexpr uint32_t kStackItem = 0x10u;
// An item: its name, and (a weapon's) whose it is.
constexpr uint32_t kItemName = 0xCu;
constexpr uint32_t kItemOwner = 0x8u;

constexpr int kMostLines = 2;
constexpr uint32_t kTextBytes = 256u;

PS2Runtime::RecompiledFunction g_update = nullptr;
std::atomic<bool> g_enabled{true};
PS2Runtime *g_runtime = nullptr;
uint32_t g_text = 0u;
// Whether the line on show is ours (a preview) rather than Toady's own.
bool g_shownOurs = false;
// The game thread's: what the line was last made for.
uint32_t g_lastCursor = 0u, g_lastPicked = 0u, g_lastMenu = 0u;
uint8_t g_lastStep = 0u;

template <typename T>
bool read(const uint8_t *rdram, uint32_t address, T &out)
{
    address &= 0x1FFFFFFFu;
    if (address == 0u || address + sizeof(T) > PS2_RAM_SIZE)
    {
        return false;
    }
    std::memcpy(&out, rdram + address, sizeof(T));
    return true;
}

uint32_t readU32(const uint8_t *rdram, uint32_t address)
{
    uint32_t value = 0u;
    read(rdram, address, value);
    return value;
}

std::string itemName(const uint8_t *rdram, uint32_t item)
{
    const uint32_t text = readU32(rdram, item + kItemName) & 0x1FFFFFFFu;
    if (text == 0u || text + 64u > PS2_RAM_SIZE)
    {
        return "?";
    }
    return std::string(reinterpret_cast<const char *>(rdram + text), strnlen(reinterpret_cast<const char *>(rdram + text), 48));
}

// The stacks in the bag.
std::vector<uint32_t> bagStacks(const uint8_t *rdram)
{
    std::vector<uint32_t> stacks;
    const uint32_t party = readU32(rdram, kGameData + kGameDataParty);
    const uint32_t pool = readU32(rdram, party + kPartyPool);
    const uint32_t elements = readU32(rdram, pool + kPoolElements), stride = readU32(rdram, pool + kPoolStride);
    const uint32_t size = readU32(rdram, pool + kPoolSize), used = readU32(rdram, pool + kPoolUsed);
    int32_t first = 0, last = -1;
    if (!pool || !read(rdram, kBagFirst, first) || !read(rdram, kBagLast, last))
    {
        return stacks;
    }
    for (uint32_t index = 0u; index < size && index < 4096u; ++index)
    {
        uint32_t bits = 0u;
        int16_t place = 0;
        const uint32_t stack = elements + stride * index;
        if (read(rdram, used + (index >> 5u) * 4u, bits) && (bits & (1u << (index & 31u))) &&
            read(rdram, stack + kStackPlace, place) && place >= first && place <= last)
        {
            stacks.push_back(stack);
        }
    }
    return stacks;
}

uint32_t stackByte(uint8_t *rdram, const R5900Context *ctx, uint32_t stack)
{
    const uint32_t method = readU32(rdram, readU32(rdram, stack) + kStackByteMethod);
    return method ? callGame(rdram, ctx, g_runtime, method, {stack}) & 0xFFu : 0u;
}

// What two weapons make, as the game's own table says (0 for nothing).
uint32_t makes(uint8_t *rdram, const R5900Context *ctx, uint32_t party, uint32_t a, uint32_t b)
{
    const uint32_t itemA = readU32(rdram, a + kStackItem), itemB = readU32(rdram, b + kStackItem);
    if (!itemA || !itemB)
    {
        return 0u;
    }
    const uint32_t byteA = stackByte(rdram, ctx, a), byteB = stackByte(rdram, ctx, b);
    const uint32_t out = callScratch(ctx);
    std::memset(rdram + (out & 0x1FFFFFFFu), 0, 16);
    return callGame(rdram, ctx, g_runtime, kCombineLookup, {party, itemA, byteA, itemB, byteB, out, out + 4u, out + 8u},
                    {out + 12u, 0u, 0u, 0u});
}

void show(uint8_t *rdram, const R5900Context *ctx, uint32_t menu, const std::string &line)
{
    if (!g_text)
    {
        g_text = g_runtime->guestMalloc(kTextBytes, 16u);
        if (!g_text)
        {
            return;
        }
    }
    char buffer[kTextBytes] = {};
    std::snprintf(buffer, sizeof(buffer), "%s", line.c_str());
    std::memcpy(rdram + (g_text & 0x1FFFFFFFu), buffer, sizeof(buffer));
    callGame(rdram, ctx, g_runtime, kShowMessage, {menu, g_text, 0u});
    g_shownOurs = true;
}

// Toady's own line on the screen, as the update shows it (message 0x400 of the table at
// [gp-0x2D98]): put back when a weapon is picked, so the bubble doesn't cover the game's
// Stats / Back popup, and kept until the cursor moves to another weapon.
constexpr uint32_t kMsgTableLookup = 0x0028AA30u;
constexpr uint32_t kMessageTable = 0x2D98u; // below gp
constexpr uint32_t kToadyLine = 0x400u;
constexpr uint32_t kPad = 0x004B2570u, kPadButtons = 0x4u;
// The game's own button word at +4 (as menu_equip.cpp reads it): Cross 0x40.
constexpr uint32_t kButtonCross = 0x40u;
uint32_t g_quietCursor = 0u;
uint32_t g_padBefore = 0u;

void showToadyLine(uint8_t *rdram, const R5900Context *ctx, uint32_t menu)
{
    const uint32_t table = readU32(rdram, getRegU32(ctx, 28) - kMessageTable);
    const uint32_t text = table ? callGame(rdram, ctx, g_runtime, kMsgTableLookup, {table, kToadyLine}) : 0u;
    if (text)
    {
        callGame(rdram, ctx, g_runtime, kShowMessage, {menu, text, 0u});
    }
    g_shownOurs = false;
}

void preview(uint8_t *rdram, const R5900Context *ctx, uint32_t menu)
{
    uint8_t step = 0u;
    const uint32_t pad = readU32(rdram, kPad + kPadButtons);
    const bool crossPressed = (pad & kButtonCross) && !(g_padBefore & kButtonCross);
    g_padBefore = pad;
    if (!read(rdram, menu + kMenuStep, step) || (step != kStepPickFirst && step != kStepPickSecond))
    {
        if (g_shownOurs)
        {
            showToadyLine(rdram, ctx, menu);
        }
        g_lastCursor = 0u;
        return;
    }
    if (crossPressed)
    {
        // A weapon picked: the game's popup opens; the bubble steps aside until the cursor
        // moves on.
        if (g_shownOurs)
        {
            showToadyLine(rdram, ctx, menu);
        }
        g_quietCursor = g_lastCursor;
        return;
    }
    const uint32_t party = readU32(rdram, kGameData + kGameDataParty);
    const uint32_t grid = readU32(rdram, kMenuItemGrid);
    int8_t page = 0;
    if (!party || !grid || !read(rdram, grid + kGridPage, page))
    {
        return;
    }
    const uint32_t entry = callGame(rdram, ctx, g_runtime, kFindEntryByTag, {readU32(rdram, menu + kMenuEntries), 3u});
    int16_t column = 0, row = 0;
    if (!entry || !read(rdram, entry + 0x14u, column) || !read(rdram, entry + 0x16u, row))
    {
        return;
    }
    const uint32_t cursor = callGame(rdram, ctx, g_runtime, kFindByCategoryIndex,
                                     {party, 0u, static_cast<uint32_t>(static_cast<int32_t>(page)),
                                      static_cast<uint32_t>(static_cast<int32_t>(column)),
                                      static_cast<uint32_t>(static_cast<int32_t>(row)), 0u});
    const std::vector<uint32_t> stacks = bagStacks(rdram);
    uint32_t picked = 0u;
    for (const uint32_t stack : stacks)
    {
        uint8_t flags = 0u;
        if (read(rdram, stack + kStackFlags, flags) && (flags & kStackPicked))
        {
            picked = stack;
            break;
        }
    }
    if (cursor == g_lastCursor && picked == g_lastPicked && menu == g_lastMenu && step == g_lastStep)
    {
        return;
    }
    g_lastCursor = cursor;
    g_lastPicked = picked;
    g_lastMenu = menu;
    g_lastStep = step;
    if (cursor != 0u && cursor == g_quietCursor)
    {
        return;
    }
    g_quietCursor = 0u;
    if (!cursor || !callGame(rdram, ctx, g_runtime, kItemIsWeapon, {cursor}))
    {
        return;
    }
    const uint32_t cursorItem = readU32(rdram, cursor + kStackItem);
    if (picked && picked != cursor)
    {
        // The pair: what it makes.
        const uint32_t result = makes(rdram, ctx, party, picked, cursor);
        show(rdram, ctx, menu,
             result ? "Makes: " + itemName(rdram, result) : itemName(rdram, cursorItem) + ": makes nothing with it");
        return;
    }
    // One weapon: what it makes with each of the others of the same character.
    int16_t owner = -1;
    read(rdram, cursorItem + kItemOwner, owner);
    std::vector<std::string> lines;
    int more = 0;
    for (const uint32_t other : stacks)
    {
        if (other == cursor || !callGame(rdram, ctx, g_runtime, kItemIsWeapon, {other}))
        {
            continue;
        }
        const uint32_t otherItem = readU32(rdram, other + kStackItem);
        int16_t otherOwner = -2;
        if (!read(rdram, otherItem + kItemOwner, otherOwner) || otherOwner != owner)
        {
            continue;
        }
        const uint32_t result = makes(rdram, ctx, party, cursor, other);
        if (!result)
        {
            continue;
        }
        if (static_cast<int>(lines.size()) < kMostLines)
        {
            lines.push_back("+ " + itemName(rdram, otherItem) + " = " + itemName(rdram, result));
        }
        else
        {
            ++more;
        }
    }
    std::string text;
    if (lines.empty())
    {
        text = itemName(rdram, cursorItem) + ": no fusion with your weapons";
    }
    else
    {
        for (const std::string &line : lines)
        {
            text += (text.empty() ? "" : "\n") + line;
        }
        if (more > 0)
        {
            text += "\n(" + std::to_string(more) + " more)  Almanac (A)  Guide (#)";
        }
    }
    if (more == 0)
    {
        text += "\nAlmanac (A)  Guide (#)";
    }
    show(rdram, ctx, menu, text);
}

void update(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t menu = getRegU32(ctx, 4);
    g_update(rdram, ctx, runtime);
    if (g_enabled.load(std::memory_order_relaxed) && menu && !rg::alchemaxalmanac::isOpen())
    {
        // On the context as the update left it: its own registers are not needed past here.
        R5900Context after = *ctx;
        preview(rdram, &after, menu);
    }
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_runtime = &runtime;
    if (const char *value = std::getenv("RG_ALCHEMAX_PREVIEW"))
    {
        g_enabled.store(*value != '0', std::memory_order_relaxed);
    }
    if (!runtime.hasFunction(kCombineLookup) || !runtime.hasFunction(kShowMessage) ||
        !rg::timing::hookFunction(runtime, kCombineUpdate, &update, g_update))
    {
        std::fprintf(stderr, "[rg] Alchemax preview: a function is missing, see above\n");
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::alchemaxpreview
