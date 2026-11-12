#include "alchemax_almanac.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "game_call.h"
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
// 1 set / -1 clear, cell): 0x10 is the dimming Toady gives what can't be picked (with 0x20 on
// the counts, 0x77), as MenuWeaponCombineGridHighlightMatching does. MenuItemPageRefresh(grid,
// 0x67, 0x76, 0x74, 0x77, 0x31, 0x30) draws the page again from the bag (menu_equip.cpp's).
constexpr uint32_t kMenuItemGrid = 0x00482374u;
constexpr uint32_t kDrawCell = 0x002A4D30u;
constexpr uint32_t kCellEmpty = 0x002A4C80u;
constexpr uint32_t kSetSpriteFlags = 0x00290BD0u;
constexpr uint32_t kSetSubItemFlags = 0x0028EF30u;
constexpr uint32_t kPageRefresh = 0x002A03D0u;
constexpr uint32_t kIcons = 0x76u, kCounts = 0x77u;
constexpr uint32_t kFlagsAll = 0x238u, kFlagDim = 0x10u, kFlagCountDim = 0x20u;
constexpr int kCells = 40, kColumns = 8;

// The game's buttons (+4 this frame, +0x5C the frame before, +0x24C a lock), as menu_equip.cpp.
constexpr uint32_t kPad = 0x004B2570u, kPadButtons = 0x4u, kPadPrevious = 0x5Cu, kPadLock = 0x24Cu;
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
constexpr int32_t kKindBagThenStorage = 10;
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
};
enum Filter : int
{
    kAll = 0,
    kReadyNow,
    kMissingOneFilter,
    kFilterCount,
};
constexpr const char *kFilterNames[] = {"All", "Ready now", "Missing one"};

bool g_open = false;
std::vector<Entry> g_entries;  // every result
std::vector<size_t> g_shown;   // the filter's, indexes into g_entries
int g_page = 0;
Filter g_filter = kAll;
uint32_t g_fakeStack = 0u, g_text = 0u;
int g_lastCell = -1, g_lastPage = -1;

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
constexpr uint32_t kWidgetSubItems = 0x24u;
uint32_t readWordFree(const uint8_t *rdram, uint32_t address);
uint32_t findWidget(const uint8_t *rdram, uint16_t id)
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
    std::map<uint16_t, Entry> byResult;
    for (const Recipe &recipe : g_recipes)
    {
        const auto a = defs.find(recipe.a), b = defs.find(recipe.b), result = defs.find(recipe.result);
        if (a == defs.end() || b == defs.end() || result == defs.end())
        {
            continue;
        }
        const Status status = static_cast<Status>(static_cast<int>(has(recipe.a)) + static_cast<int>(has(recipe.b)));
        Entry &entry = byResult[recipe.result];
        if (entry.result == 0u || status > entry.status)
        {
            entry = {result->second, a->second, b->second, status};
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
        if (g_filter == kAll || (g_filter == kReadyNow && status == kReady) ||
            (g_filter == kMissingOneFilter && status == kMissingOne))
        {
            g_shown.push_back(i);
        }
    }
    g_page = 0;
    g_lastCell = g_lastPage = -1;
}

int pageCount()
{
    return std::max<int>(1, static_cast<int>((g_shown.size() + kCells - 1) / kCells));
}

// This frame's buttons, and the frame before's as this screen last saw them (the pad's own
// "before" may already be this frame's by the time Toady's update runs).
uint32_t g_buttons = 0u, g_buttonsBefore = 0u;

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
    const uint32_t countsWidget = findWidget(rdram, kCounts);
    const uint32_t counts = countsWidget ? readWord(rdram, countsWidget + kWidgetSubItems) & 0x1FFFFFFFu : 0u;
    for (int cell = 0; cell < kCells; ++cell)
    {
        const size_t at = static_cast<size_t>(g_page * kCells + cell);
        callGame(rdram, ctx, runtime, kSetSpriteFlags, {widgets, kIcons, kFlagsAll, 0xFFFFFFFFu, static_cast<uint32_t>(cell)});
        if (counts && counts + (cell + 1) * 0x20u <= PS2_RAM_SIZE)
        {
            std::memset(rdram + counts + cell * 0x20u + 8u, 0, 8u);
            std::memset(rdram + counts + cell * 0x20u + 0x1Cu, 0, 4u);
        }
        if (at >= g_shown.size())
        {
            callGame(rdram, ctx, runtime, kCellEmpty, {grid, kIcons, static_cast<uint32_t>(cell)});
            continue;
        }
        const Entry &entry = g_entries[g_shown[at]];
        writeWord(rdram, g_fakeStack + 0x10u, entry.result);
        callGame(rdram, ctx, runtime, kDrawCell, {grid, kIcons, g_fakeStack, static_cast<uint32_t>(cell)});
        if (entry.status != kReady)
        {
            callGame(rdram, ctx, runtime, kSetSpriteFlags, {widgets, kIcons, kFlagDim, 1u, static_cast<uint32_t>(cell)});
        }
    }
}

// The message line: where you are, then the result under the cursor.
void describe(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t menu, int cell)
{
    char head[96];
    std::snprintf(head, sizeof(head), "Almanac %d/%d  %s", g_page + 1, pageCount(), kFilterNames[g_filter]);
    std::string text = head;
    const size_t at = static_cast<size_t>(g_page * kCells + cell);
    if (cell >= 0 && at < g_shown.size())
    {
        const Entry &entry = g_entries[g_shown[at]];
        const bool known = entry.status == kReady;
        text += "\n" + (known ? nameOf(rdram, entry.result) : std::string("???"));
        text += "\n" + nameOf(rdram, entry.a) + " + " + nameOf(rdram, entry.b);
        if (entry.status == kMissingOne)
        {
            text += " (have one)";
        }
    }
    else if (g_shown.empty())
    {
        text += "\nNothing here yet.";
    }
    text += "\n[l1][r1] Pages  (#) Filter  (A) Back";
    say(rdram, ctx, runtime, menu, text);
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

void closeAlmanac(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t menu)
{
    g_open = false;
    const uint32_t grid = readWord(rdram, kMenuItemGrid);
    const uint32_t widgets = readWord(rdram, menu + kMenuWidgets);
    for (int cell = 0; cell < kCells && widgets; ++cell)
    {
        callGame(rdram, ctx, runtime, kSetSpriteFlags, {widgets, kIcons, kFlagsAll, 0xFFFFFFFFu, static_cast<uint32_t>(cell)});
        callGame(rdram, ctx, runtime, kSetSubItemFlags, {widgets, kCounts, kFlagCountDim, 0xFFFFFFFFu, static_cast<uint32_t>(cell)});
    }
    if (grid)
    {
        callGame(rdram, ctx, runtime, kPageRefresh, {grid, 0x67u, 0x76u, 0x74u, 0x77u, 0x31u, 0x30u});
    }
    say(rdram, ctx, runtime, menu, "Almanac (A)");
}

void combineUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t menu = getRegU32(ctx, 4) & 0x1FFFFFFFu;
    const uint8_t step = menu && menu + kMenuStep < PS2_RAM_SIZE ? rdram[menu + kMenuStep] : 0u;
    const bool picking = step == 1u || step == 2u;
    readButtons(rdram);
    if (g_log)
    {
        static uint8_t lastStep = 0xFFu;
        if (step != lastStep)
        {
            std::fprintf(stderr, "[almanac] step %u (+0x94 %u, +0x96 %u)\n", step, rdram[menu + 0x94u], rdram[menu + 0x96u]);
            lastStep = step;
        }
    }
    if (!menu || (!picking && !g_open))
    {
        g_combineUpdate(rdram, ctx, runtime);
        return;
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
        }
        g_combineUpdate(rdram, ctx, runtime);
        if (g_open)
        {
            R5900Context after = *ctx;
            drawPage(rdram, &after, runtime, menu);
            describe(rdram, &after, runtime, menu, cursorCell(rdram, &after, runtime, menu));
        }
        return;
    }
    // Open: the page's own buttons; the arrows move the game's cursor as ever. Toady's bubble
    // stays up (MenuWeaponCombineAutoHideTick fades it out when its timer, +0x5C, runs out).
    writeWord(rdram, menu + kBubbleTimer, kBubbleFrames);
    bool redraw = false;
    if (pressed(rdram, kTriangle | kCircle))
    {
        strip(rdram, kTriangle | kCircle | kCross);
        g_combineUpdate(rdram, ctx, runtime);
        R5900Context after = *ctx;
        closeAlmanac(rdram, &after, runtime, menu);
        return;
    }
    if (pressed(rdram, kSquare))
    {
        g_filter = static_cast<Filter>((g_filter + 1) % kFilterCount);
        applyFilter();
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
    // Fusing from the page is still to come: Cross is kept from the game here, so it doesn't
    // pick the bag's item hidden under the cell.
    strip(rdram, kSquare | kL1 | kR1 | kCross | kTriangle | kCircle);
    g_combineUpdate(rdram, ctx, runtime);
    R5900Context after = *ctx;
    // The game's own frame may have redrawn its grid: ours again over it, every frame.
    drawPage(rdram, &after, runtime, menu);
    const int cell = cursorCell(rdram, &after, runtime, menu);
    if (redraw || cell != g_lastCell || g_page != g_lastPage)
    {
        describe(rdram, &after, runtime, menu, cell);
        g_lastCell = cell;
        g_lastPage = g_page;
    }
}

void itemGrid(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_itemGrid(rdram, ctx, runtime);
    if (g_testFrames >= 0 && ++g_testFrames == 30)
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
        rg::timing::hookFunction(runtime, kItemGridState, &itemGrid, g_itemGrid);
    }
    if (!rg::timing::hookFunction(runtime, kCombineUpdate, &combineUpdate, g_combineUpdate))
    {
        std::fprintf(stderr, "[rg] Alchemax almanac: a hook is missing, see above\n");
    }
}

bool isOpen()
{
    return g_open;
}

} // namespace rg::alchemaxalmanac
