#include "alchemax_almanac.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "game_call.h"
#include "items_menu.h"
#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::alchemaxalmanac
{
namespace
{

// RG_TEST_ALCHEMAX=1: once the Items grid runs (MenuItemGridState), the main menu's state
// machine ([gp-0x2E14]) is sent to 0x92, Toady's combine screen, as the Toady item's command
// does (MenuItemCommandState): for the scripted test runs, which reach Items but not Toady.
constexpr uint32_t kItemGridState = 0x002B1E10u;
constexpr uint32_t kStateMachineSetState = 0x0028EDE0u;
constexpr uint32_t kMenuStateMachine = 0x2E14u; // below gp
constexpr uint32_t kCombineState = 0x92u;
// The main menu's Toady page (toady_page.cpp) goes the same way: Items, then his screen, where
// the two weapons it chose, if any, are fed to him.
int g_visitFrames = -1;
bool g_visiting = false;
bool g_visitFuses = false, g_visitModel = false;
uint16_t g_visitA = 0u, g_visitB = 0u;
PS2Runtime::RecompiledFunction g_itemGrid = nullptr;
int g_testFrames = -1;

// Toady's combine screen, MenuWeaponCombineUpdate(menu, input), each frame. Its step (+0x95) is
// 1 or 2 while weapons are picked from the grid; its widget list at +0x84, its entries at +0x88
// (the cursor: tag 3, column +0x14, row +0x16).
constexpr uint32_t kCombineUpdate = 0x00362920u;
constexpr uint32_t kMenuStep = 0x95u;
constexpr uint32_t kMenuWidgets = 0x84u;
constexpr uint32_t kMenuEntries = 0x88u;
constexpr uint32_t kFindEntryByTag = 0x0028EA40u;
constexpr uint32_t kShowMessage = 0x00362490u;
constexpr uint32_t kBubbleTimer = 0x5Cu;
constexpr uint32_t kBubbleFrames = 600u;

// The item grid ([gp-0x2DFC] = 0x482374 holds it): MenuItemGridDrawCell(grid, 0x76, stack, cell)
// puts the icon of the stack's item (its +0x10, the item's +0x2C) in a cell, and
// MenuItemGridCellSetEmpty(grid, 0x76, cell) clears one. UiSetSpriteFlags(list, widget, flags,
// 1 set / -1 clear, cell, 0): UiDrawSprite reads the sprite's +0x1C: 0x200 draws it faint (its
// alpha held to 0x26), the game's look for what can't be had, used here as the silhouette;
// 0x10 is Toady's blink and 0x8 full colour (MenuWeaponCombineGridHighlightMatching's). MenuItemPageRefresh(grid,
// 0x67, 0x76, 0x74, 0x77, 0x31, 0x30) draws the page again from the bag (menu_equip.cpp's).
constexpr uint32_t kMenuItemGrid = 0x00482374u;
constexpr uint32_t kDrawCell = 0x002A4D30u;
constexpr uint32_t kCellEmpty = 0x002A4C80u;
constexpr uint32_t kSetSpriteFlags = 0x00290BD0u;
constexpr uint32_t kSetSubItemFlags = 0x0028EF30u;
constexpr uint32_t kPageRefresh = 0x002A03D0u;
// The grid's counts: UiGetWidgetSubItem([grid], 0x77, 0), as MenuFillItemCounts finds them.
constexpr uint32_t kGetSubItem = 0x0028F2B0u;
constexpr uint32_t kGetSprite = 0x0028FE10u; // UiGetWidgetSprite(list, widget, 0)
// The marks layer (0x74): the glow Toady puts behind a weapon that matches, and what is worn.
constexpr uint32_t kMarks = 0x74u;
constexpr uint32_t kSetWidgetVisible = 0x00290010u; // (list, widget, on, 1)
// An icon's flag 8: drawn in full colour, whatever the widget's own colour.
constexpr uint32_t kFlagBright = 0x8u;
// Toady's picking look, as he gives it: MenuWeaponCombineGridRefresh(menu, 1) for the first
// weapon, MenuWeaponCombineGridHighlightMatching(menu, 1) for the second.
constexpr uint32_t kGridFirst = 0x003619D0u, kGridSecond = 0x00361640u;
// His bubble: the group (0x1E7) holds the frame and the words (0x1E8; its sprite 9 the tail).
constexpr uint32_t kBubble = 0x1E7u, kBubbleFrame = 0x1E8u, kBubbleTail = 9u;
constexpr uint32_t kSetWidgetPos = 0x00290F60u;
// While the Almanac is up it is a line over the bag's tabs, clear of the weapons.
constexpr int kStripX = 83, kStripY = -199;
constexpr uint32_t kIcons = 0x76u, kCounts = 0x77u;
constexpr uint32_t kFlagsAll = 0x238u, kFlagDim = 0x200u, kFlagCountDim = 0x20u;
constexpr int kCells = 40, kColumns = 8;

// The game's buttons (+4 this frame, +0x5C the frame before, +0x24C a lock), as menu_equip.cpp.
constexpr uint32_t kPad = 0x004B2570u, kPadButtons = 0x4u, kPadLock = 0x24Cu;
[[maybe_unused]] constexpr uint32_t kPadPrevious = 0x5Cu;
constexpr uint32_t kTriangle = 0x10u, kCircle = 0x20u, kCross = 0x40u, kSquare = 0x80u, kL1 = 0x4u, kR1 = 0x8u;

// Every item's definition: the item table ([[[gp-0x1884] + 0x40] + 8], as InsectApplyItem
// hands it to ItemDefFindByKeys) keeps them in a list at its +0x88, whose virtual +8 counts them
// and +0xC gives the one at an index. A definition: id (+0), kind (+2: 0 a weapon, 1 a
// sub-weapon), owner (+8), name (+0xC).
constexpr uint32_t kItemTableHolder = 0x1884u; // below gp
constexpr uint32_t kItemTable = 0x40u;
constexpr uint32_t kItemList = 0x88u;
constexpr uint32_t kListCount = 0x8u, kListAt = 0xCu;
constexpr uint32_t kDefKind = 0x2u, kDefOwner = 0x8u, kDefName = 0xCu;

// WeaponCombineLookup(party, A, A's byte, B, B's byte, &int, &byte, &byte, then on the stack
// &int, 0, 0, 0): what A and B make, or 0 (as WeaponCombineCheck asks it). Its table
// ([[gp-0x18DC] + 0x90] + 0xC, records at +0x7C) loads with the area's data, so it can be
// missing; the recipes are kept beside the memory card (almanac-recipes.txt) once worked out.
constexpr uint32_t kCombineLookup = 0x003C4280u;
constexpr uint32_t kFusionTable = 0x18DCu; // below gp
constexpr uint32_t kInvCountById = 0x003C78D0u;
constexpr int32_t kKindBag = 0, kKindBagThenStorage = 10;
constexpr uint32_t kGameData = 0x004B8B30u;
constexpr uint32_t kGameDataParty = 0x18u;

PS2Runtime::RecompiledFunction g_combineUpdate = nullptr;
PS2Runtime *g_runtime = nullptr;
bool g_log = false;

// The recipes, as item ids: kept across the session and in the file.
struct Recipe
{
    uint16_t a, b, result;
};
std::vector<Recipe> g_recipes;
bool g_recipesKnown = false;

// The Almanac on show: one entry a result, its best recipe, and how near it is.
enum Status : int
{
    kNone = 0,
    kMissingOne = 1,
    kReady = 2,
};
struct Entry
{
    uint32_t result = 0u, a = 0u, b = 0u; // definitions
    Status status = kNone;
    bool haveA = false, haveB = false;
    bool fusable = false; // both in the bag, and he takes them as they are
};
enum Filter : int
{
    kAll = 0,
    kReadyNow,  // Cross fuses it: both in the bag, used enough, and Toady takes them
    kOwnBoth,   // both are yours, but not used enough, or in storage
    kMissingOneFilter,
    kFilterCount,
};
constexpr const char *kFilterNames[] = {"Almanac", "Ready now", "Own both", "Missing one"};

bool g_open = false;
std::vector<Entry> g_entries;  // every result
std::vector<size_t> g_shown;   // the filter's, indexes into g_entries
int g_page = 0;
Filter g_filter = kAll;
uint32_t g_fakeStack = 0u, g_text = 0u;
// The result under the cursor, and whether it is within reach (named), for the description box.
uint32_t g_cursorResult = 0u;
bool g_cursorKnown = false;
// Toady's combine menu, for the description box's hook.
uint32_t g_menu = 0u;
// The game's last call of the description box (a0 to t3 and f12), to show it again when the
// page changes under a still cursor.
uint32_t g_infoArgs[8] = {};
float g_infoF12 = 0.0f;
bool g_infoSeen = false;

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

int16_t readHalf(const uint8_t *rdram, uint32_t address)
{
    return static_cast<int16_t>(readWord(rdram, address) & 0xFFFFu);
}

// A widget of the menu's layout by its id (the list from [0x482360], as menu_equip.cpp walks it).
constexpr uint32_t kMenuLayout = 0x00482360u;
[[maybe_unused]] constexpr uint32_t kWidgetSubItems = 0x24u;
constexpr uint32_t kWidgetNext = 0x8u, kWidgetRed = 0x30u;
uint32_t readWordFree(const uint8_t *rdram, uint32_t address);
[[maybe_unused]] uint32_t findWidget(const uint8_t *rdram, uint16_t id)
{
    uint32_t node = readWordFree(rdram, readWordFree(rdram, kMenuLayout));
    for (int guard = 0; node != 0u && guard < 4096; ++guard)
    {
        const uint32_t widget = readWordFree(rdram, node);
        if (widget == 0u)
        {
            return 0u;
        }
        if ((readWordFree(rdram, widget) & 0xFFFFu) == id)
        {
            return widget;
        }
        node = readWordFree(rdram, node + 8u);
    }
    return 0u;
}

uint32_t readWordFree(const uint8_t *rdram, uint32_t address)
{
    return readWord(rdram, address);
}

void writeWord(uint8_t *rdram, uint32_t address, uint32_t value)
{
    address &= 0x1FFFFFFFu;
    if (address != 0u && address + 4u <= PS2_RAM_SIZE)
    {
        std::memcpy(rdram + address, &value, sizeof(value));
    }
}

std::string nameOf(const uint8_t *rdram, uint32_t def)
{
    const uint32_t text = readWord(rdram, def + kDefName) & 0x1FFFFFFFu;
    if (!text || text + 64u >= PS2_RAM_SIZE)
    {
        return "?";
    }
    return std::string(reinterpret_cast<const char *>(rdram + text), strnlen(reinterpret_cast<const char *>(rdram + text), 48));
}

uint16_t idOf(const uint8_t *rdram, uint32_t def)
{
    return static_cast<uint16_t>(readWord(rdram, def) & 0xFFFFu);
}

std::filesystem::path recipesFile()
{
    return PS2Runtime::getIoPaths().mcRoot / "almanac-recipes.txt";
}

void loadRecipes()
{
    std::ifstream in(recipesFile());
    unsigned a = 0u, b = 0u, result = 0u;
    while (in >> std::hex >> a >> b >> result)
    {
        g_recipes.push_back({static_cast<uint16_t>(a), static_cast<uint16_t>(b), static_cast<uint16_t>(result)});
    }
    g_recipesKnown = !g_recipes.empty();
}

void saveRecipes()
{
    std::ofstream out(recipesFile(), std::ios::trunc);
    for (const Recipe &recipe : g_recipes)
    {
        out << std::hex << recipe.a << ' ' << recipe.b << ' ' << recipe.result << '\n';
    }
}

// Every item definition by id, from the item table's list.
std::map<uint16_t, uint32_t> itemDefinitions(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    std::map<uint16_t, uint32_t> defs;
    const uint32_t table =
        readWord(rdram, readWord(rdram, readWord(rdram, getRegU32(ctx, 28) - kItemTableHolder) + kItemTable) + 8u);
    const uint32_t list = table ? table + kItemList : 0u;
    const uint32_t vtable = list ? readWord(rdram, list) : 0u;
    const uint32_t countMethod = vtable ? readWord(rdram, vtable + kListCount) : 0u;
    const uint32_t atMethod = vtable ? readWord(rdram, vtable + kListAt) : 0u;
    if (!countMethod || !atMethod)
    {
        return defs;
    }
    const int32_t count = static_cast<int32_t>(callGame(rdram, ctx, runtime, countMethod, {list}));
    for (int32_t index = 0; index < count && index < 8192; ++index)
    {
        const uint32_t def = callGame(rdram, ctx, runtime, atMethod, {list, static_cast<uint32_t>(index)}) & 0x1FFFFFFFu;
        if (def && def + 0x30u <= PS2_RAM_SIZE)
        {
            defs[idOf(rdram, def)] = def;
        }
    }
    return defs;
}

// The recipes, from the game's table when it has its records: each pair of weapons of the same
// owner and kind, asked of WeaponCombineLookup.
void workOutRecipes(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, const std::map<uint16_t, uint32_t> &defs)
{
    const uint32_t fusionTable =
        readWord(rdram, readWord(rdram, readWord(rdram, getRegU32(ctx, 28) - kFusionTable) + 0x90u) + 0xCu);
    if (!fusionTable || readHalf(rdram, fusionTable + 0x7Cu) <= 0)
    {
        return;
    }
    std::map<uint32_t, std::vector<uint32_t>> groups;
    for (const auto &[id, def] : defs)
    {
        const int8_t kind = static_cast<int8_t>(rdram[def + kDefKind]);
        if (kind == 0 || kind == 1)
        {
            groups[(static_cast<uint32_t>(static_cast<uint16_t>(readHalf(rdram, def + kDefOwner))) << 8u) |
                   static_cast<uint8_t>(kind)]
                .push_back(def);
        }
    }
    const uint32_t party = readWord(rdram, kGameData + kGameDataParty);
    const uint32_t out = callScratch(ctx);
    std::vector<Recipe> found;
    const auto lookup = [&](uint32_t a, uint32_t b) {
        std::memset(rdram + (out & 0x1FFFFFFFu), 0, 16);
        return callGame(rdram, ctx, runtime, kCombineLookup, {party, a, 0u, b, 0u, out, out + 4u, out + 8u},
                        {out + 12u, 0u, 0u, 0u}) &
               0x1FFFFFFFu;
    };
    for (const auto &[key, members] : groups)
    {
        for (size_t i = 0; i < members.size(); ++i)
        {
            for (size_t j = i + 1; j < members.size(); ++j)
            {
                uint32_t result = lookup(members[i], members[j]);
                if (!result)
                {
                    result = lookup(members[j], members[i]);
                }
                if (result)
                {
                    found.push_back({idOf(rdram, members[i]), idOf(rdram, members[j]), idOf(rdram, result)});
                }
            }
        }
    }
    if (!found.empty())
    {
        g_recipes = std::move(found);
        g_recipesKnown = true;
        saveRecipes();
        std::fprintf(stderr, "[rg] Alchemax almanac: %zu recipes worked out and kept\n", g_recipes.size());
    }
}

int32_t owned(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint16_t id)
{
    const uint32_t party = readWord(rdram, kGameData + kGameDataParty);
    return static_cast<int32_t>(callGame(rdram, ctx, runtime, kInvCountById,
                                         {party, id, static_cast<uint32_t>(kKindBagThenStorage), 0u}));
}

std::set<uint32_t> weaponsTaken(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime);

// One entry a result, with its nearest recipe.
void buildEntries(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    const std::map<uint16_t, uint32_t> defs = itemDefinitions(rdram, ctx, runtime);
    if (!g_recipesKnown)
    {
        workOutRecipes(rdram, ctx, runtime, defs);
    }
    std::map<uint16_t, int32_t> have;
    const auto has = [&](uint16_t id) {
        auto it = have.find(id);
        if (it == have.end())
        {
            it = have.emplace(id, owned(rdram, ctx, runtime, id)).first;
        }
        return it->second > 0;
    };
    // Toady takes weapons only from the bag: among recipes as near, the one with more of its
    // weapons in the bag is shown (Cross can fuse it straight away).
    std::map<uint16_t, int32_t> bag;
    const uint32_t party = readWord(rdram, kGameData + kGameDataParty);
    const auto inBag = [&](uint16_t id) {
        auto it = bag.find(id);
        if (it == bag.end())
        {
            it = bag.emplace(id, static_cast<int32_t>(callGame(rdram, ctx, runtime, kInvCountById,
                                                               {party, id, static_cast<uint32_t>(kKindBag), 0u})))
                     .first;
        }
        return it->second > 0;
    };
    const std::set<uint32_t> taken = weaponsTaken(rdram, ctx, runtime);
    std::map<uint16_t, Entry> byResult;
    std::map<uint16_t, int> rankOf;
    for (const Recipe &recipe : g_recipes)
    {
        const auto a = defs.find(recipe.a), b = defs.find(recipe.b), result = defs.find(recipe.result);
        if (a == defs.end() || b == defs.end() || result == defs.end())
        {
            continue;
        }
        const Status status = static_cast<Status>(static_cast<int>(has(recipe.a)) + static_cast<int>(has(recipe.b)));
        // One Cross can fuse at once comes before all.
        const bool fusable = taken.count(a->second) != 0u && taken.count(b->second) != 0u;
        const int rank = (fusable ? 100 : 0) + static_cast<int>(status) * 3 + (status == kNone ? 0 : static_cast<int>(inBag(recipe.a)) + static_cast<int>(inBag(recipe.b)));
        Entry &entry = byResult[recipe.result];
        if (entry.result == 0u || rank > rankOf[recipe.result])
        {
            entry = {result->second, a->second, b->second, status, has(recipe.a), has(recipe.b), fusable};
            rankOf[recipe.result] = rank;
        }
    }
    g_entries.clear();
    for (const auto &[id, entry] : byResult)
    {
        g_entries.push_back(entry);
    }
    // By owner, then by item: each character's weapons together.
    std::stable_sort(g_entries.begin(), g_entries.end(), [&](const Entry &x, const Entry &y) {
        const int16_t ox = readHalf(rdram, x.result + kDefOwner), oy = readHalf(rdram, y.result + kDefOwner);
        return ox != oy ? ox < oy : idOf(rdram, x.result) < idOf(rdram, y.result);
    });
}

void applyFilter()
{
    g_shown.clear();
    for (size_t i = 0; i < g_entries.size(); ++i)
    {
        const Status status = g_entries[i].status;
        if (g_filter == kAll || (g_filter == kReadyNow && g_entries[i].fusable) || (g_filter == kOwnBoth && status == kReady && !g_entries[i].fusable) ||
            (g_filter == kMissingOneFilter && status == kMissingOne))
        {
            g_shown.push_back(i);
        }
    }
    g_page = 0;
}

int pageCount()
{
    return std::max<int>(1, static_cast<int>((g_shown.size() + kCells - 1) / kCells));
}

// This frame's buttons, and the frame before's as this screen last saw them (the pad's own
// "before" may already be this frame's by the time Toady's update runs).
uint32_t g_buttons = 0u, g_buttonsBefore = 0u;

// A button that closed a page of ours is the game's again only once it is let go: taken for
// one frame, the next one saw it as newly pressed ("Quit weapon synthesis?").
uint32_t g_held = 0u;

void readButtons(const uint8_t *rdram)
{
    g_buttonsBefore = g_buttons;
    g_buttons = readWord(rdram, kPad + kPadLock) == 0u ? readWord(rdram, kPad + kPadButtons) : 0u;
}

bool pressed(const uint8_t *, uint32_t mask)
{
    return (g_buttons & ~g_buttonsBefore & mask) != 0u;
}

// The button, taken from the game for this frame.
void strip(uint8_t *rdram, uint32_t mask)
{
    writeWord(rdram, kPad + kPadButtons, readWord(rdram, kPad + kPadButtons) & ~mask);
}

void say(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t menu, const std::string &line)
{
    if (g_log)
    {
        std::fprintf(stderr, "[almanac] say: %s\n", line.c_str());
    }
    if (!g_text)
    {
        g_text = runtime->guestMalloc(256u, 16u);
    }
    if (!g_text)
    {
        return;
    }
    char buffer[256] = {};
    std::snprintf(buffer, sizeof(buffer), "%s", line.c_str());
    std::memcpy(rdram + (g_text & 0x1FFFFFFFu), buffer, sizeof(buffer));
    callGame(rdram, ctx, runtime, kShowMessage, {menu, g_text, 0u});
}

// The page's cells: each result's icon, dimmed when it can't be made yet; the rest empty.
void drawPage(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t menu)
{
    const uint32_t grid = readWord(rdram, kMenuItemGrid);
    const uint32_t widgets = readWord(rdram, menu + kMenuWidgets);
    if (!grid || !widgets)
    {
        return;
    }
    if (!g_fakeStack)
    {
        g_fakeStack = runtime->guestMalloc(0x40u, 16u);
        if (!g_fakeStack)
        {
            return;
        }
        std::memset(rdram + (g_fakeStack & 0x1FFFFFFFu), 0, 0x40u);
    }
    // The counts (widget 0x77's sub-items, 0x20 apart): blank, as MenuFillItemCounts leaves an
    // empty cell's (+8 the number, +0x1C and +0x1E zero).
    const uint32_t counts = callGame(rdram, ctx, runtime, kGetSubItem, {readWord(rdram, grid), kCounts, 0u}) & 0x1FFFFFFFu;
    // The marks of the bag's own items (what is worn, and the glow behind what Toady can mix)
    // stay out of the Almanac: their layer is put away while it is up.
    callGame(rdram, ctx, runtime, kSetWidgetVisible, {widgets, kMarks, 0u, 1u});
    for (int cell = 0; cell < kCells; ++cell)
    {
        const size_t at = static_cast<size_t>(g_page * kCells + cell);
        callGame(rdram, ctx, runtime, kSetSpriteFlags, {widgets, kIcons, kFlagsAll, 0xFFFFFFFFu, static_cast<uint32_t>(cell), 0u});
        if (counts && counts + (cell + 1) * 0x20u <= PS2_RAM_SIZE)
        {
            std::memset(rdram + counts + cell * 0x20u + 8u, 0, 8u);
            std::memset(rdram + counts + cell * 0x20u + 0x1Cu, 0, 4u);
        }
        if (at >= g_shown.size())
        {
            callGame(rdram, ctx, runtime, kCellEmpty, {grid, kIcons, static_cast<uint32_t>(cell), 0u});
            continue;
        }
        const Entry &entry = g_entries[g_shown[at]];
        writeWord(rdram, g_fakeStack + 0x10u, entry.result);
        callGame(rdram, ctx, runtime, kDrawCell, {grid, kIcons, g_fakeStack, static_cast<uint32_t>(cell), 0u});
        // In full colour when you have both weapons, a faint shape until then: the icons' own
        // colour is the dark one the game gives what can't be picked.
        callGame(rdram, ctx, runtime, kSetSpriteFlags,
                 {widgets, kIcons, entry.status == kReady ? kFlagBright : kFlagDim, 1u, static_cast<uint32_t>(cell), 0u});
    }
    // Toady's "pick one" pulse: while you choose, the game swings the icon widget's red (+0x30,
    // a float, 1.0 to about 1.8) on every icon at once. On the Almanac it reads as every entry
    // blinking, so the colour is held at 1.0 while it is up (the bag's page gets it back).
    uint32_t node = readWord(rdram, readWord(rdram, grid)) & 0x1FFFFFFFu;
    for (int n = 0; node && n < 4096; ++n)
    {
        const uint32_t widget = readWord(rdram, node) & 0x1FFFFFFFu;
        if (!widget)
        {
            break;
        }
        if ((readWord(rdram, widget) & 0xFFFFu) == kIcons)
        {
            writeWord(rdram, widget + kWidgetRed, 0x3F800000u);
            break;
        }
        node = readWord(rdram, node + kWidgetNext) & 0x1FFFFFFFu;
    }
}

// The line over the bag's tabs: the page, what is shown, and the buttons.
void showStrip(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t menu)
{
    char line[128];
    std::snprintf(line, sizeof(line), "%s %d/%d [l1][r1]  (#) List  (O) Back", kFilterNames[g_filter], g_page + 1, pageCount());
    say(rdram, ctx, runtime, menu, line);
}

// The bubble over the tabs without its tail, or back beside Toady.
void placeBubble(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t menu, bool strip)
{
    const uint32_t widgets = readWord(rdram, menu + kMenuWidgets);
    if (!widgets)
    {
        return;
    }
    callGame(rdram, ctx, runtime, kSetWidgetPos,
             {widgets, kBubble, strip ? static_cast<uint32_t>(kStripX) : 0u, strip ? static_cast<uint32_t>(kStripY) : 0u});
    static int16_t tailX = 0;
    static bool tailAway = false;
    const uint32_t tail = callGame(rdram, ctx, runtime, kGetSprite, {widgets, kBubbleFrame, kBubbleTail}) & 0x1FFFFFFFu;
    if (tail && tail + 2u <= PS2_RAM_SIZE && strip != tailAway)
    {
        constexpr int16_t kAway = -2000;
        if (strip)
        {
            std::memcpy(&tailX, rdram + tail, sizeof(tailX));
        }
        std::memcpy(rdram + tail, strip ? &kAway : &tailX, sizeof(tailX));
        tailAway = strip;
    }
}

int cursorCell(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t menu)
{
    const uint32_t entry = callGame(rdram, ctx, runtime, kFindEntryByTag, {readWord(rdram, menu + kMenuEntries), 3u});
    if (!entry)
    {
        return -1;
    }
    return readHalf(rdram, entry + 0x16u) * kColumns + readHalf(rdram, entry + 0x14u);
}

void refreshInfo(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime);

// Toady's guide: Square while you pick a weapon has him explain the fusion in his own bubble,
// a page at a time (Cross on, Circle away). The first time his picking starts, he says it is
// there (kept beside the memory card, toady-guide-seen.txt).
constexpr const char *kToadyHint = "Almanac (A)  Guide (#)";
constexpr const char *kGuidePages[] = {
    "Here's how it works!\nFeed me two weapons and I'll mix 'em\ninto a brand-new one!",
    "Pick one weapon, then a second.\nThe ones I can mix with it stay bright.\nBoth go in my belly, so choose well!",
    "I only eat weapons seasoned by well-use:\nfight with both until they're full.\nToo rich for me? Ask my big brother!",
    "Press (A) for my Almanac: every weapon\nI can make, and what goes in.\nOn one marked (X) Fuse, just press (X)!",
};
constexpr int kGuidePageCount = static_cast<int>(sizeof(kGuidePages) / sizeof(kGuidePages[0]));
int g_guidePage = -1;
bool g_guideSeenChecked = false, g_guideSeen = false;

std::filesystem::path guideSeenFile()
{
    return PS2Runtime::getIoPaths().mcRoot / "toady-guide-seen.txt";
}

void showGuidePage(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t menu)
{
    std::string text = kGuidePages[g_guidePage];
    text += "\n" + std::to_string(g_guidePage + 1) + "/" + std::to_string(kGuidePageCount) +
            (g_guidePage + 1 < kGuidePageCount ? "  (X) Next  (O) Close" : "  (X) Close");
    say(rdram, ctx, runtime, menu, text);
}

// Fusing from the page. Cross on a result you can make picks its two weapons as you would by
// hand: Toady's update (menu, button; 2 the confirm) takes the bag's stack at the cursor,
// InvFindByCategoryIndex(party, 0, tab, column, row, 0) with the tab at the grid's +0x11, so the
// bag is turned to each weapon's tab (MenuItemSelectTab(tab, 0, 0)), the cursor set on its cell,
// and the confirm handed to the update; first A, then B once the game asks for the second.
// Its own confirmation follows.
constexpr uint32_t kInvFindByCategoryIndex = 0x003C86E0u;
constexpr uint32_t kSelectTab = 0x002B3550u;
constexpr uint32_t kGridTabs = 0x10u, kGridTab = 0x11u;
constexpr int kRows = 5;
// Toady's update's button: -1 none, 1 confirm, 6 another face button.
constexpr uint32_t kConfirm = 1u, kNoButton = 0xFFFFFFFFu;

struct Spot
{
    int tab = -1, column = 0, row = 0;
    uint32_t stack = 0u;
};


// "Weapons that ain't seasoned by well-use taste horrible!": WeaponCombineCheck refuses one
// whose use so far (the stack's virtual +0x60) is short of what it takes (+0x64). How far it
// is, in hundredths.
int seasoned(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t stack)
{
    const uint32_t table = readWord(rdram, stack) & 0x1FFFFFFFu;
    const uint32_t use = table ? readWord(rdram, table + 0x60u) : 0u, full = table ? readWord(rdram, table + 0x64u) : 0u;
    if (!use || !full)
    {
        return 100;
    }
    const int64_t now = static_cast<int32_t>(callGame(rdram, ctx, runtime, use, {stack}));
    const int64_t most = static_cast<int32_t>(callGame(rdram, ctx, runtime, full, {stack}));
    return now >= most ? 100 : static_cast<int>(std::clamp<int64_t>(now * 100 / most, 0, 99));
}

// The game's own answer to feeding him a weapon: WeaponCombineCheck(party, stack, &byte, &byte,
// &int), above 0 when he eats it, -4 when it is not used enough, -6 when it is too rich for
// him (his big brother's).
constexpr uint32_t kCombineCheck = 0x003C3E30u;
constexpr int kTooRich = -6;
int feedAnswer(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t stack)
{
    const uint32_t party = readWord(rdram, kGameData + kGameDataParty);
    const uint32_t out = callScratch(ctx);
    std::memset(rdram + (out & 0x1FFFFFFFu), 0, 16);
    return static_cast<int>(callGame(rdram, ctx, runtime, kCombineCheck, {party, stack, out, out + 4u, out + 8u}));
}

// Whether Toady eats it as it is.
bool takes(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t stack)
{
    return feedAnswer(rdram, ctx, runtime, stack) > 0;
}
int g_fuseStage = 0, g_fuseWait = 0;
bool g_fuseLeft = false, g_fuseFromPage = false;
int g_fuseTalk = 0;
constexpr uint8_t kStepTalk = 6u;
constexpr int kFuseTalkFrames = 30, kFuseSettleFrames = 10, kFuseTimeout = 600;
constexpr uint32_t kMenuBusy = 0x60u, kMenuFed = 0x94u; // which weapon he waits for, 1 or 2
constexpr uint8_t kStepAsks = 3u;                      // Feed, Stats, Back
Spot g_spotA, g_spotB;

// The bag's pages; before Items has been opened the grid doesn't know them yet.
int bagTabs(const uint8_t *rdram, uint32_t grid)
{
    const int tabs = rdram[grid + kGridTabs];
    return tabs > 0 ? std::min(tabs, 8) : 8;
}

// Where in the bag a weapon lies (not at avoid), of several the first Toady takes as it is:
// false when it is only in storage.
bool findInBag(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t item, const Spot &avoid, Spot &out)
{
    const uint32_t grid = readWord(rdram, kMenuItemGrid) & 0x1FFFFFFFu;
    const uint32_t party = readWord(rdram, kGameData + kGameDataParty);
    if (!grid || !party)
    {
        return false;
    }
    bool found = false;
    const int tabs = bagTabs(rdram, grid);
    for (int tab = 0; tab < tabs; ++tab)
    {
        for (int row = 0; row < kRows; ++row)
        {
            for (int column = 0; column < kColumns; ++column)
            {
                if (tab == avoid.tab && row == avoid.row && column == avoid.column)
                {
                    continue;
                }
                const uint32_t stack = callGame(rdram, ctx, runtime, kInvFindByCategoryIndex,
                                                {party, 0u, static_cast<uint32_t>(tab), static_cast<uint32_t>(column),
                                                 static_cast<uint32_t>(row), 0u}) & 0x1FFFFFFFu;
                if (stack && (readWord(rdram, stack + 0x10u) & 0x1FFFFFFFu) == (item & 0x1FFFFFFFu))
                {
                    const bool good = takes(rdram, ctx, runtime, stack);
                    if (good || !found)
                    {
                        out = {tab, column, row, stack};
                        found = true;
                    }
                    if (good)
                    {
                        return true;
                    }
                }
            }
        }
    }
    return found;
}

// The weapons in the bag that Toady takes as they are, from one walk through it.
std::set<uint32_t> weaponsTaken(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_log)
    {
        const uint32_t table = readWord(rdram, readWord(rdram, readWord(rdram, getRegU32(ctx, 28) - kFusionTable) + 0x90u) + 0xCu);
        std::fprintf(stderr, "[almanac] the game's table has %d records\n", table ? readHalf(rdram, table + 0x7Cu) : -1);
    }
    const uint32_t grid = readWord(rdram, kMenuItemGrid) & 0x1FFFFFFFu;
    const uint32_t party = readWord(rdram, kGameData + kGameDataParty);
    std::set<uint32_t> taken;
    const int tabs = grid && party ? bagTabs(rdram, grid) : 0;
    for (int at = 0; at < tabs * kCells; ++at)
    {
        const uint32_t stack = callGame(rdram, ctx, runtime, kInvFindByCategoryIndex,
                                        {party, 0u, static_cast<uint32_t>(at / kCells), static_cast<uint32_t>(at % kColumns),
                                         static_cast<uint32_t>(at % kCells / kColumns), 0u}) & 0x1FFFFFFFu;
        const uint32_t item = stack ? readWord(rdram, stack + 0x10u) & 0x1FFFFFFFu : 0u;
        const int kind = item && item + 4u <= PS2_RAM_SIZE ? rdram[item + kDefKind] : -1;
        if (kind != 0 && kind != 1)
        {
            continue;
        }
        if (g_log)
        {
            std::fprintf(stderr, "[almanac] bag %d/%d %s: %d%%, answer %d\n", at / kCells, at % kCells, nameOf(rdram, item).c_str(),
                         seasoned(rdram, ctx, runtime, stack), feedAnswer(rdram, ctx, runtime, stack));
        }
        if (takes(rdram, ctx, runtime, stack))
        {
            taken.insert(item);
        }
    }
    return taken;
}

// The description box: the result's name (not before both weapons are there), the two that
// make it, and what Cross does or what is missing.
constexpr int kToadyWidth = 34; // how far he covers the box's lines
void describe(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, const Entry &entry)
{
    std::string next;
    Spot a, b;
    if (!entry.haveA && !entry.haveB)
    {
        next = "You have neither yet.";
    }
    else if (entry.status != kReady)
    {
        next = "Still needed: " + nameOf(rdram, entry.haveA ? entry.b : entry.a);
    }
    else if (const bool bagA = findInBag(rdram, ctx, runtime, entry.a, Spot{}, a), bagB = findInBag(rdram, ctx, runtime, entry.b, a, b);
             !bagA || !bagB)
    {
        next = !bagA && !bagB ? std::string("Both are in storage: take them out first.")
                              : "In storage: " + nameOf(rdram, bagA ? entry.b : entry.a);
    }
    else if (const int useA = seasoned(rdram, ctx, runtime, a.stack), useB = seasoned(rdram, ctx, runtime, b.stack);
             useA < 100 || useB < 100)
    {
        next = "Use more first: " + (useA < 100 ? nameOf(rdram, entry.a) + " " + std::to_string(useA) + "%" : std::string()) +
               (useA < 100 && useB < 100 ? ", " : "") +
               (useB < 100 ? nameOf(rdram, entry.b) + " " + std::to_string(useB) + "%" : std::string());
    }
    else if (!takes(rdram, ctx, runtime, a.stack) || !takes(rdram, ctx, runtime, b.stack))
    {
        next = "Too rich for Toady: ask his big brother.";
    }
    else
    {
        next = "(X) Fuse them";
    }
    rg::itemsmenu::setInfoOverride(entry.status == kReady ? nameOf(rdram, entry.result) : "???",
                                   nameOf(rdram, entry.a) + " + " + nameOf(rdram, entry.b) + "\n" + next, kToadyWidth);
}

// One pick: the bag on the spot's tab and cell, then Toady's update with the confirm.
void pickSpot(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t menu, const Spot &spot)
{
    const uint32_t grid = readWord(rdram, kMenuItemGrid) & 0x1FFFFFFFu;
    if (grid && static_cast<int>(static_cast<int8_t>(rdram[grid + kGridTab])) != spot.tab)
    {
        callGame(rdram, ctx, runtime, kSelectTab, {static_cast<uint32_t>(spot.tab), 0u, 0u});
    }
    const uint32_t entry = callGame(rdram, ctx, runtime, kFindEntryByTag, {readWord(rdram, menu + kMenuEntries), 3u}) & 0x1FFFFFFFu;
    if (entry)
    {
        const int16_t column = static_cast<int16_t>(spot.column), row = static_cast<int16_t>(spot.row);
        std::memcpy(rdram + entry + 0x14u, &column, 2u);
        std::memcpy(rdram + entry + 0x16u, &row, 2u);
    }
    if (g_log)
    {
        std::fprintf(stderr, "[almanac] fuse pick tab %d cell %d,%d (step %u)\n", spot.tab, spot.column, spot.row,
                     rdram[menu + kMenuStep]);
    }
    strip(rdram, kCross | kCircle | kTriangle | kSquare);
    ctx->r[5] = _mm_set_epi64x(0, kConfirm);
    g_combineUpdate(rdram, ctx, runtime);
    // The cursor was set, not moved: the description box is shown for the picked weapon here
    // (its stack and cell, t3).
    if (g_infoSeen && spot.stack)
    {
        g_infoArgs[1] = spot.stack;
        g_infoArgs[7] = static_cast<uint32_t>(spot.row * kColumns + spot.column);
        R5900Context after = *ctx;
        refreshInfo(rdram, &after, runtime);
    }
}

void closeAlmanac(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t menu)
{
    g_open = false;
    refreshInfo(rdram, ctx, runtime);
    const uint32_t grid = readWord(rdram, kMenuItemGrid);
    const uint32_t widgets = readWord(rdram, menu + kMenuWidgets);
    for (int cell = 0; cell < kCells && widgets; ++cell)
    {
        callGame(rdram, ctx, runtime, kSetSpriteFlags, {widgets, kIcons, kFlagsAll, 0xFFFFFFFFu, static_cast<uint32_t>(cell), 0u});
        callGame(rdram, ctx, runtime, kSetSubItemFlags, {widgets, kCounts, kFlagCountDim, 0xFFFFFFFFu, static_cast<uint32_t>(cell), 0u});
    }
    if (widgets)
    {
        callGame(rdram, ctx, runtime, kSetWidgetVisible, {widgets, kMarks, 1u, 1u});
    }
    if (grid)
    {
        callGame(rdram, ctx, runtime, kPageRefresh, {grid, 0x67u, 0x76u, 0x74u, 0x77u, 0x31u, 0x30u});
    }
    // Then Toady's own look over it, what he can mix bright and the rest dark.
    const uint8_t step = rdram[menu + kMenuStep];
    if (step == 1u || step == 2u)
    {
        callGame(rdram, ctx, runtime, step == 1u ? kGridFirst : kGridSecond, {menu, 1u});
    }
    placeBubble(rdram, ctx, runtime, menu, false);
    say(rdram, ctx, runtime, menu, kToadyHint);
}

void combineUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t menu = getRegU32(ctx, 4) & 0x1FFFFFFFu;
    const uint8_t step = menu && menu + kMenuStep < PS2_RAM_SIZE ? rdram[menu + kMenuStep] : 0u;
    const bool picking = step == 1u || step == 2u;
    g_visiting = false; // he is here
    readButtons(rdram);
    g_held &= g_buttons;
    if (g_held)
    {
        strip(rdram, g_held);
        ctx->r[5] = _mm_set_epi64x(0, static_cast<int32_t>(kNoButton));
    }
    g_menu = menu;
    if (g_log)
    {
        static uint8_t lastStep = 0xFFu;
        if (step != lastStep)
        {
            std::fprintf(stderr, "[almanac] step %u (+0x94 %u, +0x96 %u)\n", step, rdram[menu + 0x94u], rdram[menu + 0x96u]);
            lastStep = step;
        }
    }
    if (g_fuseStage && menu && !g_open)
    {
        // Chosen on the main menu's page: his greeting, read for half a second, then on.
        if (g_fuseStage == 1 && step == kStepTalk && ++g_fuseTalk >= kFuseTalkFrames)
        {
            g_fuseTalk = 0;
            strip(rdram, kCross | kCircle | kTriangle | kSquare);
            ctx->r[5] = _mm_set_epi64x(0, kConfirm);
            g_combineUpdate(rdram, ctx, runtime);
            return;
        }
        // Past the second Feed: done.
        if (g_fuseStage == 3 && step != kStepAsks && g_fuseLeft && ++g_fuseWait > kFuseSettleFrames)
        {
            g_fuseStage = 0;
        }
        if (g_fuseStage == 1 && picking)
        {
            g_fuseLeft = false;
            g_fuseTalk = 0;
            g_fuseStage = 2;
            g_fuseWait = 0;
            pickSpot(rdram, ctx, runtime, menu, g_spotA);
            return;
        }
        // Toady eats the first weapon and talks (steps 3 and 6) before asking for the second.
        if (g_fuseStage == 2 && !picking)
        {
            g_fuseLeft = true;
            // His line waits for the confirm, as at the start: half a second to read it, then on.
            if (step == kStepTalk && ++g_fuseTalk >= kFuseTalkFrames)
            {
                g_fuseTalk = 0;
                strip(rdram, kCross | kCircle | kTriangle | kSquare);
                ctx->r[5] = _mm_set_epi64x(0, kConfirm);
                g_combineUpdate(rdram, ctx, runtime);
                return;
            }
        }
        // Then the second pick, once he listens again (his update skips the buttons while +0x60
        // is set) and a few frames on.
        if (g_fuseStage == 2 && picking && rdram[menu + kMenuFed] == 2u && rdram[menu + kMenuBusy] == 0u && ++g_fuseTalk >= kFuseSettleFrames)
        {
            g_fuseStage = g_fuseFromPage ? 3 : 0;
            g_fuseTalk = 0;
            pickSpot(rdram, ctx, runtime, menu, g_spotB);
            return;
        }
        // Chosen on the main menu's page: Feed is answered there already, for both. The last
        // question, whether to combine them, stays his.
        if (g_fuseFromPage && step == kStepAsks && ++g_fuseTalk >= kFuseSettleFrames)
        {
            g_fuseTalk = 0;
            strip(rdram, kCross | kCircle | kTriangle | kSquare);
            ctx->r[5] = _mm_set_epi64x(0, kConfirm);
            g_combineUpdate(rdram, ctx, runtime);
            return;
        }
        // Back at his Feed question: the first pick was undone.
        if (g_fuseStage == 2 && g_fuseLeft && step == 1u)
        {
            g_fuseStage = 0;
        }
        // The game went elsewhere (a message): leave it be. Not while he asks, though.
        if (step != kStepAsks && ++g_fuseWait > kFuseTimeout)
        {
            g_fuseStage = 0;
        }
    }
    if (!menu || (!picking && !g_open))
    {
        g_combineUpdate(rdram, ctx, runtime);
        return;
    }
    // The guide: his update gets no button while it is up, and his bubble stays.
    if (g_guidePage >= 0 || (!g_open && pressed(rdram, kSquare)))
    {
        R5900Context look = *ctx;
        if (g_guidePage < 0)
        {
            g_guidePage = 0;
            showGuidePage(rdram, &look, runtime, menu);
        }
        else if (pressed(rdram, kCross) && g_guidePage + 1 < kGuidePageCount)
        {
            ++g_guidePage;
            showGuidePage(rdram, &look, runtime, menu);
        }
        else if (pressed(rdram, kCross | kCircle | kSquare | kTriangle))
        {
            g_guidePage = -1;
            g_held = g_buttons;
            say(rdram, &look, runtime, menu, kToadyHint);
        }
        writeWord(rdram, menu + kBubbleTimer, kBubbleFrames);
        strip(rdram, kSquare | kL1 | kR1 | kCross | kTriangle | kCircle);
        ctx->r[5] = _mm_set_epi64x(0, static_cast<int32_t>(kNoButton));
        g_combineUpdate(rdram, ctx, runtime);
        return;
    }
    // The first time he waits for a pick, he says where the guide is.
    if (!g_open && !g_guideSeen)
    {
        if (!g_guideSeenChecked)
        {
            g_guideSeenChecked = true;
            std::error_code missing;
            g_guideSeen = std::filesystem::exists(guideSeenFile(), missing);
        }
        if (!g_guideSeen)
        {
            g_guideSeen = true;
            std::ofstream(guideSeenFile()) << "1\n";
            g_combineUpdate(rdram, ctx, runtime);
            R5900Context look = *ctx;
            writeWord(rdram, menu + kBubbleTimer, kBubbleFrames);
            say(rdram, &look, runtime, menu, std::string("New to this? Press (#)\nand I'll tell you how it works!\n") + kToadyHint);
            return;
        }
    }
    if (!g_open)
    {
        // Triangle opens the Almanac.
        if (pressed(rdram, kTriangle))
        {
            strip(rdram, kTriangle);
            buildEntries(rdram, ctx, runtime);
            g_filter = kAll;
            applyFilter();
            g_open = true;
            ctx->r[5] = _mm_set_epi64x(0, static_cast<int32_t>(kNoButton));
        }
        g_combineUpdate(rdram, ctx, runtime);
        if (g_open)
        {
            R5900Context after = *ctx;
            drawPage(rdram, &after, runtime, menu);
            placeBubble(rdram, &after, runtime, menu, true);
            showStrip(rdram, &after, runtime, menu);
            refreshInfo(rdram, &after, runtime);
        }
        return;
    }
    // Open: the page's own buttons; the arrows move the game's cursor as ever. Toady's bubble
    // stays up (MenuWeaponCombineAutoHideTick fades it out when its timer, +0x5C, runs out).
    writeWord(rdram, menu + kBubbleTimer, kBubbleFrames);
    bool redraw = false;
    if (pressed(rdram, kTriangle | kCircle))
    {
        g_held = g_buttons;
        strip(rdram, kTriangle | kCircle | kCross);
        ctx->r[5] = _mm_set_epi64x(0, static_cast<int32_t>(kNoButton));
        g_combineUpdate(rdram, ctx, runtime);
        R5900Context after = *ctx;
        closeAlmanac(rdram, &after, runtime, menu);
        return;
    }
    if (pressed(rdram, kSquare))
    {
        // The next that has something to show (All always does).
        do
        {
            g_filter = static_cast<Filter>((g_filter + 1) % kFilterCount);
            applyFilter();
        } while (g_shown.empty() && g_filter != kAll);
        redraw = true;
    }
    if (pressed(rdram, kR1))
    {
        g_page = (g_page + 1) % pageCount();
        redraw = true;
    }
    if (pressed(rdram, kL1))
    {
        g_page = (g_page + pageCount() - 1) % pageCount();
        redraw = true;
    }
    // Cross fuses the result under the cursor (it is kept from the game, which would pick the
    // bag's item hidden under the cell).
    if (pressed(rdram, kCross))
    {
        R5900Context look = *ctx;
        const int cell = cursorCell(rdram, &look, runtime, menu);
        const size_t at = static_cast<size_t>(g_page * kCells + cell);
        if (cell >= 0 && at < g_shown.size())
        {
            const Entry &entry = g_entries[g_shown[at]];
            Spot a, b;
            // Otherwise the box already says what is missing.
            if (entry.status == kReady && findInBag(rdram, &look, runtime, entry.a, Spot{}, a) &&
                findInBag(rdram, &look, runtime, entry.b, a, b) && takes(rdram, &look, runtime, a.stack) &&
                takes(rdram, &look, runtime, b.stack))
            {
                g_held = g_buttons;
                g_spotA = a;
                g_spotB = b;
                g_fuseStage = 1;
                g_fuseWait = 0;
                g_fuseFromPage = false;
                strip(rdram, kSquare | kL1 | kR1 | kCross | kTriangle | kCircle);
                ctx->r[5] = _mm_set_epi64x(0, static_cast<int32_t>(kNoButton));
                g_combineUpdate(rdram, ctx, runtime);
                R5900Context after = *ctx;
                closeAlmanac(rdram, &after, runtime, menu);
                return;
            }
        }
    }
    strip(rdram, kSquare | kL1 | kR1 | kCross | kTriangle | kCircle);
    ctx->r[5] = _mm_set_epi64x(0, static_cast<int32_t>(kNoButton));
    g_combineUpdate(rdram, ctx, runtime);
    R5900Context after = *ctx;
    // The game's own frame may have redrawn its grid: ours again over it, every frame.
    drawPage(rdram, &after, runtime, menu);
    if (redraw)
    {
        showStrip(rdram, &after, runtime, menu);
        refreshInfo(rdram, &after, runtime);
    }
}

// The description box: MenuItemInfoPopupShow(menu, stack, ...) shows a stack's item; with the
// Almanac up, the stack is a copy of the bag's one under the cursor (its object as the game
// made it) pointing at the cell's result, so the box describes that, as the game would. A
// result not yet within reach stays unnamed: the box is left empty.
constexpr uint32_t kInfoPopupShow = 0x002A33E0u;
constexpr uint32_t kStackBytes = 0x30u;
constexpr uint32_t kInfoFrameFill = 0x002A65F0u;
PS2Runtime::RecompiledFunction g_infoPopupShow = nullptr;
uint32_t g_infoStack = 0u;
// A real stack to copy, a weapon's when one was seen (the box asks the stack object for its
// name and owner).
uint32_t g_template = 0u;
bool g_templateWeapon = false;

void infoPopupShow(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t stack = getRegU32(ctx, 5) & 0x1FFFFFFFu;
    if (stack != (g_infoStack & 0x1FFFFFFFu))
    {
        for (int i = 0; i < 8; ++i)
        {
            g_infoArgs[i] = getRegU32(ctx, 4 + i);
        }
        g_infoF12 = ctx->f[12];
        g_infoSeen = true;
        if (stack && stack + kStackBytes <= PS2_RAM_SIZE)
        {
            const uint32_t item = readWord(rdram, stack + 0x10u) & 0x1FFFFFFFu;
            const bool weapon = item && item + 4u <= PS2_RAM_SIZE && rdram[item + 2u] == 0u;
            if (weapon || !g_templateWeapon)
            {
                g_template = stack;
                g_templateWeapon = weapon;
            }
        }
    }
    if (g_open)
    {
        if (!g_infoStack)
        {
            g_infoStack = runtime->guestMalloc(kStackBytes, 16u);
        }
        // The game shows the box from inside its update, the cursor already moved: the cell is
        // read here, as describe() reads it after.
        const int cell = g_menu ? cursorCell(rdram, ctx, runtime, g_menu) : -1;
        const size_t at = static_cast<size_t>(g_page * kCells + cell);
        const bool onEntry = cell >= 0 && at < g_shown.size();
        g_cursorResult = onEntry ? g_entries[g_shown[at]].result : 0u;
        g_cursorKnown = onEntry && g_entries[g_shown[at]].status == kReady;
        if (g_infoStack && g_template && g_cursorResult)
        {
            R5900Context look = *ctx;
            describe(rdram, &look, runtime, g_entries[g_shown[at]]);
            if (stack != (g_infoStack & 0x1FFFFFFFu))
            {
                std::memcpy(rdram + (g_infoStack & 0x1FFFFFFFu), rdram + g_template, kStackBytes);
            }
            writeWord(rdram, g_infoStack + 0x10u, g_cursorResult);
            ctx->r[5] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(g_infoStack)));
        }
        else
        {
            // Past the last one: the box is left empty, as for the bag's empty cell.
            ctx->r[5] = _mm_setzero_si128();
        }
    }
    else
    {
        rg::itemsmenu::clearInfoOverride();
    }
    g_infoPopupShow(rdram, ctx, runtime);
}

// L1 / R1 turn the bag's tab through MenuItemTabCycleCb (0x2B14E0), called by the grid's input
// before Toady's update sees the press. With the Almanac up they turn its pages instead: the
// callback answers 1 (handled) and leaves the bag's tab as it was.
constexpr uint32_t kTabCycle = 0x002B14E0u;
PS2Runtime::RecompiledFunction g_tabCycle = nullptr;

void tabCycle(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_open)
    {
        ctx->r[2] = _mm_set_epi64x(0, 1);
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    g_tabCycle(rdram, ctx, runtime);
}

// Shows the box again as the game last asked (the hook above picks what it describes).
void refreshInfo(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_infoSeen)
    {
        return;
    }
    R5900Context call = *ctx;
    call.f[12] = g_infoF12;
    // t0 points at the caller's own frame: a struct 0x2A65F0 fills just before the call, made
    // again here in the scratch memory.
    const uint32_t frame = callScratch(ctx);
    callGame(rdram, ctx, runtime, kInfoFrameFill, {frame});
    callGame(rdram, &call, runtime, kInfoPopupShow,
             {g_infoArgs[0], g_infoArgs[1], g_infoArgs[2], g_infoArgs[3], frame, g_infoArgs[5], g_infoArgs[6], g_infoArgs[7]});
}

// To Toady's screen as soon as Items stands and his data has come: the game's own conditions
// (MenuItemCommandState).
void visit(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    constexpr uint32_t kWorldData = 0x004B8A80u, kModelsReady = 0x00482398u;
    constexpr uint32_t kNonePending = 0x003EEF10u, kRelease = 0x003F08F0u, kRequest = 0x003F0960u;
    constexpr int kFusions = 3, kSettled = 12, kGiveUp = 900;
    if (++g_visitFrames > kGiveUp)
    {
        g_visitFrames = -1;
        g_visitFuses = false;
        g_visiting = false;
        return;
    }
    if (g_visitFrames < kSettled || (callGame(rdram, ctx, runtime, kNonePending, {kWorldData}) & 0xFFu) == 0u)
    {
        return;
    }
    if (readHalf(rdram, readWord(rdram, kWorldData + 0x28u)) != kFusions)
    {
        callGame(rdram, ctx, runtime, kRelease, {kWorldData});
        callGame(rdram, ctx, runtime, kRequest, {kWorldData, static_cast<uint32_t>(kFusions)});
        return;
    }
    if ((readWord(rdram, kModelsReady) & 0xFFu) == 0u)
    {
        return;
    }
    // What shows the new weapon afterwards: asked for once (1), then waited for (0).
    constexpr uint32_t kResultModel = 0x002A87C0u;
    if (!g_visitModel)
    {
        g_visitModel = true;
        callGame(rdram, ctx, runtime, kResultModel, {1u});
        return;
    }
    if (callGame(rdram, ctx, runtime, kResultModel, {0u}) == 0u)
    {
        return;
    }
    g_visitFrames = -1;
    g_fuseStage = 0;
    if (g_visitFuses)
    {
        const std::map<uint16_t, uint32_t> defs = itemDefinitions(rdram, ctx, runtime);
        const auto a = defs.find(g_visitA), b = defs.find(g_visitB);
        if (a != defs.end() && b != defs.end() && findInBag(rdram, ctx, runtime, a->second, Spot{}, g_spotA) &&
            findInBag(rdram, ctx, runtime, b->second, g_spotA, g_spotB))
        {
            g_fuseStage = 1;
            g_fuseWait = 0;
            g_fuseTalk = 0;
            g_fuseFromPage = true;
        }
        g_visitFuses = false;
    }
    const uint32_t machine = readWord(rdram, getRegU32(ctx, 28) - kMenuStateMachine);
    callGame(rdram, ctx, runtime, kStateMachineSetState, {machine, kCombineState, 0u});
    // The rest of what the Toady item's command does.
    constexpr uint32_t kSelectByTag = 0x0028EA90u, kVisibleById = 0x00291110u, kMessages = 0x004823D8u, kLookup = 0x0028AA30u;
    constexpr uint32_t kSetText = 0x0028F510u, kCentreText = 0x0028F300u, kPlate = 0x36u, kEntryList = 0x00482364u;
    const uint32_t layout = readWord(rdram, kMenuLayout), grid = readWord(rdram, kMenuItemGrid);
    callGame(rdram, ctx, runtime, kSelectByTag, {readWord(rdram, kEntryList), 3u, 0u});
    callGame(rdram, ctx, runtime, kVisibleById, {layout, kPlate, 1u, 1u});
    callGame(rdram, ctx, runtime, kSetWidgetPos, {layout, kPlate, 0x50u, static_cast<uint32_t>(-0x26)});
    const uint32_t text = callGame(rdram, ctx, runtime, kLookup, {readWord(rdram, kMessages), 0x3E8u});
    callGame(rdram, ctx, runtime, kSetText, {layout, kPlate, text, 0u});
    callGame(rdram, ctx, runtime, kCentreText, {layout, kPlate, 0xE8u, 0u});
    writeWord(rdram, grid + 0x2Cu, 0xFFFFFFFFu);
    writeWord(rdram, grid + 0x30u, 0xFFFFFFFFu);
}

void itemGrid(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_visitFrames >= 0)
    {
        strip(rdram, 0xFFFFu); // the bag is only on the way to him
    }
    g_itemGrid(rdram, ctx, runtime);
    if (g_visitFrames >= 0)
    {
        const R5900Context look = *ctx;
        visit(rdram, &look, runtime);
    }
    // The fusion data first, the world data's purpose 3: its request record ([+0x28]) with the
    // purpose (+0), asked for (+2) and at its first step (+4). Without it every weapon is "too rich".
    if (g_testFrames == 29)
    {
        constexpr uint32_t kWorldData = 0x004B8A80u;
        const uint32_t request = readWord(rdram, kWorldData + 0x28u);
        writeWord(rdram, request, 0x00010003u);
        writeWord(rdram, request + 4u, 1u);
    }
    if (g_testFrames >= 0 && ++g_testFrames == 150)
    {
        const uint32_t machine = readWord(rdram, getRegU32(ctx, 28) - kMenuStateMachine);
        callGame(rdram, ctx, runtime, kStateMachineSetState, {machine, kCombineState, 0u});
        std::fprintf(stderr, "[rg] test: to Toady's combine screen\n");
    }
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_runtime = &runtime;
    g_log = std::getenv("RG_ALMANAC_LOG") != nullptr;
    loadRecipes();
    if (const char *value = std::getenv("RG_TEST_ALCHEMAX"); value && *value == '1')
    {
        g_testFrames = 0;
    }
    if (!rg::timing::hookFunction(runtime, kItemGridState, &itemGrid, g_itemGrid) ||
        !rg::timing::hookFunction(runtime, kCombineUpdate, &combineUpdate, g_combineUpdate) ||
        !rg::timing::hookFunction(runtime, kInfoPopupShow, &infoPopupShow, g_infoPopupShow) ||
        !rg::timing::hookFunction(runtime, kTabCycle, &tabCycle, g_tabCycle))
    {
        std::fprintf(stderr, "[rg] Alchemax almanac: a hook is missing, see above\n");
    }
}

// One of the player's weapons, for the page, and the work of asking about them all.
struct Held
{
    uint32_t stack = 0u;
    bool bag = false;
    int seasoned = 0, answer = 0;
};
struct PageWork
{
    bool going = false;
    std::vector<uint32_t> stacks;
    size_t next = 0u;
    std::map<uint16_t, std::vector<Held>> held;
};
PageWork g_pageWork;

void pageStarts() { g_pageWork = {}; }

bool pageEntries(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, std::vector<PageEntry> &out)
{
    const std::map<uint16_t, uint32_t> defs = itemDefinitions(rdram, ctx, runtime);
    if (!g_recipesKnown)
    {
        workOutRecipes(rdram, ctx, runtime, defs);
    }
    // The player's weapons, from the pool of stacks itself in one walk. What Toady says to
    // each takes most of a millisecond, so they are asked a few a frame.
    PageWork &work = g_pageWork;
    if (!work.going)
    {
        work = {};
        work.going = true;
        const uint32_t party = readWord(rdram, kGameData + kGameDataParty);
        const uint32_t pool = readWord(rdram, party + 0x168u), elements = readWord(rdram, pool + 8u);
        const uint32_t stride = readWord(rdram, pool + 0x10u), size = readWord(rdram, pool + 0x14u), used = readWord(rdram, pool + 0x20u);
        for (uint32_t i = 0u; pool && i < size && i < 4096u; ++i)
        {
            const uint32_t stack = elements + stride * i;
            if (!(readWord(rdram, used + (i >> 5u) * 4u) & (1u << (i & 31u))))
            {
                continue;
            }
            const uint32_t def = readWord(rdram, stack + 0x10u) & 0x1FFFFFFFu;
            if (def && def + 0x30u <= PS2_RAM_SIZE && (rdram[def + kDefKind] == 0u || rdram[def + kDefKind] == 1u))
            {
                work.stacks.push_back(stack);
            }
        }
    }
    constexpr auto kAFrame = std::chrono::milliseconds(5);
    const int32_t first = static_cast<int32_t>(readWord(rdram, 0x00465A08u)), last = static_cast<int32_t>(readWord(rdram, 0x00465A10u));
    for (const auto from = std::chrono::steady_clock::now(); work.next < work.stacks.size();)
    {
        if (std::chrono::steady_clock::now() - from > kAFrame)
        {
            return false;
        }
        Held one;
        one.stack = work.stacks[work.next++];
        const int32_t place = readHalf(rdram, one.stack + 6u);
        one.bag = place >= first && place <= last;
        if (one.bag)
        {
            one.answer = feedAnswer(rdram, ctx, runtime, one.stack);
            one.seasoned = one.answer > 0 ? 100 : seasoned(rdram, ctx, runtime, one.stack);
        }
        work.held[idOf(rdram, readWord(rdram, one.stack + 0x10u) & 0x1FFFFFFFu)].push_back(one);
    }
    work.going = false;
    out.clear();
    std::map<uint16_t, std::vector<Held>> &held = work.held;
    for (auto &[id, all] : held)
    {
        std::stable_sort(all.begin(), all.end(), [](const Held &x, const Held &y) {
            return std::make_tuple(x.bag, x.answer > 0, x.seasoned) > std::make_tuple(y.bag, y.answer > 0, y.seasoned);
        });
    }
    const auto part = [&](uint16_t id, uint32_t def, size_t nth) {
        PagePart p;
        p.id = id;
        p.name = nameOf(rdram, def);
        p.icon = readHalf(rdram, def + 0x2Cu);
        p.attack = readHalf(rdram, readWord(rdram, def + 0x20u) + 6u) & 0x3FF;
        p.level = readHalf(rdram, readWord(rdram, def + 0x20u) + 4u) & 0xFF;
        const auto it = held.find(id);
        if (it != held.end() && nth < it->second.size())
        {
            const Held &one = it->second[nth];
            p.owned = true;
            p.inBag = one.bag;
            p.seasoned = one.seasoned;
            p.tooRich = one.bag && one.answer == kTooRich;
            p.taken = one.answer > 0;
            p.stack = one.stack;
        }
        return p;
    };
    // Of the recipes for one weapon, the nearest.
    std::map<uint16_t, std::pair<int, PageEntry>> best;
    for (const Recipe &recipe : g_recipes)
    {
        const auto a = defs.find(recipe.a), b = defs.find(recipe.b), result = defs.find(recipe.result);
        if (a == defs.end() || b == defs.end() || result == defs.end())
        {
            continue;
        }
        PageEntry e;
        e.a = part(recipe.a, a->second, 0u);
        e.b = part(recipe.b, b->second, recipe.a == recipe.b ? 1u : 0u);
        e.ready = e.a.taken && e.b.taken;
        const auto near = [](const PagePart &p) { return (p.owned ? 1000 : 0) + (p.inBag ? 200 + p.seasoned : 0); };
        const int rank = (e.ready ? 10000 : 0) + near(e.a) + near(e.b);
        auto [at, fresh] = best.try_emplace(recipe.result, -1, PageEntry());
        if (rank > at->second.first)
        {
            e.result = part(recipe.result, result->second, 0u);
            e.owner = readHalf(rdram, result->second + kDefOwner) - 0x2AF9;
            e.subWeapon = rdram[result->second + kDefKind] == 1u;
            at->second = {rank, std::move(e)};
        }
    }
    for (auto &[id, entry] : best)
    {
        out.push_back(std::move(entry.second));
    }
    std::stable_sort(out.begin(), out.end(), [](const PageEntry &x, const PageEntry &y) { return x.owner < y.owner; });
    return g_recipesKnown;
}

bool anyReady(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, const std::set<uint16_t> &results)
{
    std::map<uint16_t, int> wanted; // how many of each are ready in the bag
    for (const Recipe &recipe : g_recipes)
    {
        if (results.count(recipe.result))
        {
            wanted[recipe.a] = wanted[recipe.b] = 0;
        }
    }
    if (wanted.empty())
    {
        return false;
    }
    const uint32_t pool = readWord(rdram, readWord(rdram, kGameData + kGameDataParty) + 0x168u);
    const uint32_t elements = readWord(rdram, pool + 8u), stride = readWord(rdram, pool + 0x10u);
    const uint32_t size = readWord(rdram, pool + 0x14u), used = readWord(rdram, pool + 0x20u);
    const int32_t first = static_cast<int32_t>(readWord(rdram, 0x00465A08u)), last = static_cast<int32_t>(readWord(rdram, 0x00465A10u));
    for (uint32_t i = 0u; pool && i < size && i < 4096u; ++i)
    {
        const uint32_t stack = elements + stride * i;
        if (!(readWord(rdram, used + (i >> 5u) * 4u) & (1u << (i & 31u))) || readHalf(rdram, stack + 6u) < first || readHalf(rdram, stack + 6u) > last)
        {
            continue;
        }
        const auto it = wanted.find(idOf(rdram, readWord(rdram, stack + 0x10u) & 0x1FFFFFFFu));
        if (it != wanted.end() && seasoned(rdram, ctx, runtime, stack) >= 100)
        {
            ++it->second;
        }
    }
    return std::any_of(g_recipes.begin(), g_recipes.end(), [&](const Recipe &recipe) {
        return results.count(recipe.result) && wanted[recipe.a] > 0 && wanted[recipe.b] > (recipe.a == recipe.b ? 1 : 0);
    });
}

void visitFromMenu(uint16_t a, uint16_t b)
{
    g_visitA = a;
    g_visitB = b;
    g_visitFuses = a != 0u && b != 0u;
    g_visitFrames = 0;
    g_visitModel = false;
    g_visiting = true;
}
bool visiting()
{
    return g_visiting;
}

bool isOpen()
{
    return g_open || g_guidePage >= 0;
}

} // namespace rg::alchemaxalmanac
