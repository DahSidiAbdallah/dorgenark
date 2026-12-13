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
// The marks layer (0x74): its flag 8 is the glow Toady puts behind a weapon that matches.
constexpr uint32_t kMarks = 0x74u, kGlow = 0x75u, kFlagGlow = 0x8u;
// A sprite's shown bit (+0x1C, 2, as MenuItemGridDrawCell sets it): the marks' glow is drawn
// from the bag item's own icon, so it is hidden outright while the Almanac covers the grid.
constexpr uint32_t kFlagShown = 0x2u;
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
        const int rank = static_cast<int>(status) * 3 + (status == kNone ? 0 : static_cast<int>(inBag(recipe.a)) + static_cast<int>(inBag(recipe.b)));
        Entry &entry = byResult[recipe.result];
        if (entry.result == 0u || rank > rankOf[recipe.result])
        {
            entry = {result->second, a->second, b->second, status};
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
    const uint32_t counts = callGame(rdram, ctx, runtime, kGetSubItem, {readWord(rdram, grid), kCounts, 0u}) & 0x1FFFFFFFu;
    // The marks layer's sprites (0x74, 0x20 apart): MenuItemGridMarkInUse shows an equipped
    // weapon's highlight by giving its sprite a size (+4, +6); none while the Almanac is up.
    // The same for the glow over a picked or matching weapon (0x75), drawn from the bag item's own
    // icon on top of the cell.
    for (const uint32_t layer : {kMarks, kGlow})
    {
        const uint32_t sprites = callGame(rdram, ctx, runtime, kGetSprite, {readWord(rdram, grid), layer, 0u}) & 0x1FFFFFFFu;
        for (int cell = 0; sprites && cell < kCells && sprites + (cell + 1) * 0x20u <= PS2_RAM_SIZE; ++cell)
        {
            std::memset(rdram + sprites + cell * 0x20u + 4u, 0, 4u);
        }
    }
    for (int cell = 0; cell < kCells; ++cell)
    {
        const size_t at = static_cast<size_t>(g_page * kCells + cell);
        callGame(rdram, ctx, runtime, kSetSpriteFlags, {widgets, kIcons, kFlagsAll, 0xFFFFFFFFu, static_cast<uint32_t>(cell), 0u});
        callGame(rdram, ctx, runtime, kSetSpriteFlags, {widgets, kMarks, kFlagGlow | kFlagShown, 0xFFFFFFFFu, static_cast<uint32_t>(cell), 0u});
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
        if (entry.status != kReady)
        {
            callGame(rdram, ctx, runtime, kSetSpriteFlags, {widgets, kIcons, kFlagDim, 1u, static_cast<uint32_t>(cell), 0u});
        }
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

// The message line: where you are, then the result under the cursor.
void describe(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t menu, int cell,
              const std::string &note = std::string())
{
    char head[96];
    std::snprintf(head, sizeof(head), "Almanac %d/%d  %s", g_page + 1, pageCount(), kFilterNames[g_filter]);
    std::string text = head;
    const size_t at = static_cast<size_t>(g_page * kCells + cell);
    if (cell >= 0 && at < g_shown.size())
    {
        const Entry &entry = g_entries[g_shown[at]];
        const bool known = entry.status == kReady;
        g_cursorResult = entry.result;
        g_cursorKnown = known;
        text += "\n" + (known ? nameOf(rdram, entry.result) + "  (X) Fuse" : std::string("???"));
        text += "\n" + (note.empty() ? nameOf(rdram, entry.a) + " + " + nameOf(rdram, entry.b) : note);
        if (note.empty() && entry.status == kMissingOne)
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

void refreshInfo(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime);

// Toady's guide: Square while you pick a weapon has him explain the fusion in his own bubble,
// a page at a time (Cross on, Circle away). The first time his picking starts, he says it is
// there (kept beside the memory card, toady-guide-seen.txt).
constexpr const char *kToadyHint = "Almanac (A)  Guide (#)";
constexpr const char *kGuidePages[] = {
    "Here's how it works!\nFeed me two weapons and I'll mix 'em\ninto a brand-new one!",
    "Pick one weapon, then a second.\nThe ones I can mix with it stay bright.\nBoth go in my belly, so choose well!",
    "Some weapons are too rich for me.\nMy big brother can handle those!",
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

// A weapon Toady won't take ("Too rich for my blood!"): his update asks the stack's virtual
// +0x48 before a first pick and takes the weapon only when it answers 2; his big brother fuses
// the others.
bool tooRich(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t stack)
{
    const uint32_t table = readWord(rdram, stack) & 0x1FFFFFFFu;
    const uint32_t function = table ? readWord(rdram, table + 0x48u) : 0u;
    return function && callGame(rdram, ctx, runtime, function, {stack}) != 2u;
}
int g_fuseStage = 0, g_fuseWait = 0;
uint8_t g_fuseFirstStep = 0u;
bool g_fuseLeft = false;
int g_fuseTalk = 0;
constexpr uint8_t kStepTalk = 6u;
constexpr int kFuseTalkFrames = 30, kFuseSettleFrames = 10, kFuseTimeout = 600;
constexpr uint32_t kMenuBusy = 0x60u;
Spot g_spotA, g_spotB;

// Where in the bag a weapon lies (not at avoid): false when it is only in storage.
bool findInBag(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t item, const Spot &avoid, Spot &out)
{
    const uint32_t grid = readWord(rdram, kMenuItemGrid) & 0x1FFFFFFFu;
    const uint32_t party = readWord(rdram, kGameData + kGameDataParty);
    if (!grid || !party)
    {
        return false;
    }
    const int tabs = std::min<int>(rdram[grid + kGridTabs], 8);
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
                    out = {tab, column, row, stack};
                    return true;
                }
            }
        }
    }
    return false;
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
    if (grid)
    {
        callGame(rdram, ctx, runtime, kPageRefresh, {grid, 0x67u, 0x76u, 0x74u, 0x77u, 0x31u, 0x30u});
    }
    say(rdram, ctx, runtime, menu, kToadyHint);
}

void combineUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t menu = getRegU32(ctx, 4) & 0x1FFFFFFFu;
    const uint8_t step = menu && menu + kMenuStep < PS2_RAM_SIZE ? rdram[menu + kMenuStep] : 0u;
    const bool picking = step == 1u || step == 2u;
    readButtons(rdram);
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
        if (g_fuseStage == 1 && picking)
        {
            g_fuseFirstStep = step;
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
        if (g_fuseStage == 2 && picking && (g_fuseLeft || step != g_fuseFirstStep) && rdram[menu + kMenuBusy] == 0u &&
            ++g_fuseTalk >= kFuseSettleFrames)
        {
            g_fuseStage = 0;
            pickSpot(rdram, ctx, runtime, menu, g_spotB);
            return;
        }
        // The game went elsewhere (a message, the picks undone): leave it be.
        if (++g_fuseWait > kFuseTimeout)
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
            describe(rdram, &after, runtime, menu, cursorCell(rdram, &after, runtime, menu));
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
        strip(rdram, kTriangle | kCircle | kCross);
        ctx->r[5] = _mm_set_epi64x(0, static_cast<int32_t>(kNoButton));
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
    // Cross fuses the result under the cursor (it is kept from the game, which would pick the
    // bag's item hidden under the cell).
    std::string fuseNote;
    if (pressed(rdram, kCross))
    {
        R5900Context look = *ctx;
        const int cell = cursorCell(rdram, &look, runtime, menu);
        const size_t at = static_cast<size_t>(g_page * kCells + cell);
        if (cell >= 0 && at < g_shown.size())
        {
            const Entry &entry = g_entries[g_shown[at]];
            Spot a, b;
            if (entry.status != kReady)
            {
                fuseNote = "You need both weapons first.";
            }
            else if (!findInBag(rdram, &look, runtime, entry.a, Spot{}, a) ||
                     !findInBag(rdram, &look, runtime, entry.b, a, b))
            {
                fuseNote = "Take both weapons out of storage first.";
            }
            else if (tooRich(rdram, &look, runtime, a.stack) || tooRich(rdram, &look, runtime, b.stack))
            {
                fuseNote = "Too rich for Toady: his big brother fuses this.";
            }
            else
            {
                g_spotA = a;
                g_spotB = b;
                g_fuseStage = 1;
                g_fuseWait = 0;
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
    const int cell = cursorCell(rdram, &after, runtime, menu);
    if (!fuseNote.empty())
    {
        describe(rdram, &after, runtime, menu, cell, fuseNote);
        g_lastCell = cell;
        g_lastPage = g_page;
    }
    else if (redraw || cell != g_lastCell || g_page != g_lastPage)
    {
        describe(rdram, &after, runtime, menu, cell);
        if (redraw)
        {
            refreshInfo(rdram, &after, runtime);
        }
        g_lastCell = cell;
        g_lastPage = g_page;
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
        if (g_infoStack && g_template && g_cursorResult && g_cursorKnown)
        {
            if (stack != (g_infoStack & 0x1FFFFFFFu))
            {
                std::memcpy(rdram + (g_infoStack & 0x1FFFFFFFu), rdram + g_template, kStackBytes);
            }
            writeWord(rdram, g_infoStack + 0x10u, g_cursorResult);
            ctx->r[5] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(g_infoStack)));
        }
        else
        {
            // Not yet within reach: the box is left empty, as for an empty cell.
            ctx->r[5] = _mm_setzero_si128();
        }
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
    if (!rg::timing::hookFunction(runtime, kCombineUpdate, &combineUpdate, g_combineUpdate) ||
        !rg::timing::hookFunction(runtime, kInfoPopupShow, &infoPopupShow, g_infoPopupShow) ||
        !rg::timing::hookFunction(runtime, kTabCycle, &tabCycle, g_tabCycle))
    {
        std::fprintf(stderr, "[rg] Alchemax almanac: a hook is missing, see above\n");
    }
}

bool isOpen()
{
    return g_open || g_guidePage >= 0;
}

} // namespace rg::alchemaxalmanac
