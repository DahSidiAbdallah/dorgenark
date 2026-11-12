#include "alchemax_almanac.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

#include "game_call.h"
#include "ps2_runtime.h"
#include "return_hook.h"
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

// The combine screen's frame (MenuWeaponCombineUpdate(menu, input)); its step, +0x95, is 1 or 2
// once its grid is up, by which time its tables have loaded.
constexpr uint32_t kCombineUpdate = 0x00362920u;
constexpr uint32_t kMenuStep = 0x95u;

// Every item's definition: the item table ([[0x4838EC] + 0x40]) keeps them in a list at its
// +0x88, whose virtual +8 counts them and +0xC gives the one at an index. A definition: its
// id (+0), kind (+2: 0 a weapon, 1 a sub-weapon), owner (+8, the character), name (+0xC).
constexpr uint32_t kItemTableHolder = 0x1884u; // below gp
constexpr uint32_t kItemTable = 0x40u;
constexpr uint32_t kItemList = 0x88u;
constexpr uint32_t kListCount = 0x8u, kListAt = 0xCu;
constexpr uint32_t kDefKind = 0x2u, kDefOwner = 0x8u, kDefName = 0xCu;

// WeaponCombineLookup(party, A, A's byte, B, B's byte, &int, &byte, &byte, then on the stack
// &int, 0, 0, 0): what A and B make, or 0 (as WeaponCombineCheck asks it).
constexpr uint32_t kCombineLookup = 0x003C4280u;
constexpr uint32_t kGameData = 0x004B8B30u;
constexpr uint32_t kGameDataParty = 0x18u;

PS2Runtime::RecompiledFunction g_combineUpdate = nullptr;
PS2Runtime *g_runtime = nullptr;
bool g_log = false;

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

const char *nameOf(const uint8_t *rdram, uint32_t def)
{
    const uint32_t text = readWord(rdram, def + kDefName) & 0x1FFFFFFFu;
    return text && text + 64u < PS2_RAM_SIZE ? reinterpret_cast<const char *>(rdram + text) : "?";
}

} // namespace

// Every fusion, worked out once the combine screen has its tables: each pair of weapons of the
// same owner and kind, asked of the game's own lookup.
std::vector<Fusion> g_fusions;
bool g_fusionsBuilt = false;

namespace
{

void buildFusions(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t)
{
    if (g_fusionsBuilt)
    {
        return;
    }
    // [[[gp-0x1884] + 0x40] + 8], as InsectApplyItem hands it to ItemDefFindByKeys.
    const uint32_t table =
        readWord(rdram, readWord(rdram, readWord(rdram, getRegU32(ctx, 28) - kItemTableHolder) + kItemTable) + 8u);
    const uint32_t list = table ? table + kItemList : 0u;
    const uint32_t vtable = list ? readWord(rdram, list) : 0u;
    const uint32_t countMethod = vtable ? readWord(rdram, vtable + kListCount) : 0u;
    const uint32_t atMethod = vtable ? readWord(rdram, vtable + kListAt) : 0u;
    if (!countMethod || !atMethod)
    {
        std::fprintf(stderr, "[rg] Alchemax almanac: the item list wasn't found (gp %08X holder %08X table %08X vtable %08X)\n",
                     getRegU32(ctx, 28), readWord(rdram, getRegU32(ctx, 28) - kItemTableHolder), table, vtable);
        return;
    }
    const int32_t count = static_cast<int32_t>(callGame(rdram, ctx, runtime, countMethod, {list}));
    // The weapons, by owner and kind.
    std::map<uint32_t, std::vector<uint32_t>> groups;
    for (int32_t index = 0; index < count && index < 8192; ++index)
    {
        const uint32_t def = callGame(rdram, ctx, runtime, atMethod, {list, static_cast<uint32_t>(index)}) & 0x1FFFFFFFu;
        if (!def || def + 0x10u > PS2_RAM_SIZE)
        {
            continue;
        }
        const int8_t kind = static_cast<int8_t>(rdram[def + kDefKind]);
        if (kind == 0 || kind == 1)
        {
            const uint32_t key = (static_cast<uint32_t>(static_cast<uint16_t>(readHalf(rdram, def + kDefOwner))) << 8u) |
                                 static_cast<uint8_t>(kind);
            groups[key].push_back(def);
        }
    }
    const uint32_t party = readWord(rdram, kGameData + kGameDataParty);
    if (g_log && !groups.empty())
    {
        const uint32_t owners = readWord(rdram, readWord(rdram, readWord(rdram, getRegU32(ctx, 28) - 0x18DCu) + 0x90u) + 0xCu);
        const uint32_t find = readWord(rdram, readWord(rdram, owners) + 0x70u);
        const auto &[key, defs] = *groups.begin();
        const uint32_t found = find ? callGame(rdram, ctx, runtime, find, {owners, key >> 8u}) : 0u;
        std::fprintf(stderr, "[almanac] owners table %08X find %08X owner %u (%zu weapons, first %04X) -> %08X\n", owners,
                     find, key >> 8u, defs.size(), readWord(rdram, defs[0]) & 0xFFFFu, found);
        const int16_t records = readHalf(rdram, owners + 0x7Cu);
        const uint32_t keyOf = readWord(rdram, readWord(rdram, owners) + 0x38u);
        std::fprintf(stderr, "[almanac] records %d flags %02X keys:", records, rdram[(owners + 0x7Au) & 0x1FFFFFFFu]);
        for (int16_t i = 0; i < records && i < 12; ++i)
        {
            std::fprintf(stderr, " %d", static_cast<int32_t>(callGame(rdram, ctx, runtime, keyOf, {owners, static_cast<uint32_t>(i)})));
        }
        std::fprintf(stderr, "\n");
        std::map<int, int> owned;
        for (const auto &[k, d] : groups)
        {
            owned[static_cast<int>(k >> 8u)] += static_cast<int>(d.size());
        }
        std::fprintf(stderr, "[almanac] weapon owners:");
        for (const auto &[o, n] : owned)
        {
            std::fprintf(stderr, " %d(%d)", o, n);
        }
        std::fprintf(stderr, "\n");
    }
    const uint32_t out = callScratch(ctx);
    size_t weapons = 0u;
    for (const auto &[key, defs] : groups)
    {
        weapons += defs.size();
        for (size_t a = 0; a < defs.size(); ++a)
        {
            for (size_t b = a + 1; b < defs.size(); ++b)
            {
                std::memset(rdram + (out & 0x1FFFFFFFu), 0, 16);
                uint32_t result = callGame(rdram, ctx, runtime, kCombineLookup,
                                           {party, defs[a], 0u, defs[b], 0u, out, out + 4u, out + 8u},
                                           {out + 12u, 0u, 0u, 0u});
                if (!result)
                {
                    std::memset(rdram + (out & 0x1FFFFFFFu), 0, 16);
                    result = callGame(rdram, ctx, runtime, kCombineLookup,
                                      {party, defs[b], 0u, defs[a], 0u, out, out + 4u, out + 8u},
                                      {out + 12u, 0u, 0u, 0u});
                }
                if (result)
                {
                    g_fusions.push_back({defs[a], defs[b], result & 0x1FFFFFFFu, static_cast<uint16_t>(key >> 8u)});
                }
            }
        }
    }
    g_fusionsBuilt = true;
    // Distinct results.
    std::vector<uint32_t> results;
    for (const Fusion &fusion : g_fusions)
    {
        results.push_back(fusion.result);
    }
    std::sort(results.begin(), results.end());
    results.erase(std::unique(results.begin(), results.end()), results.end());
    std::fprintf(stderr, "[rg] Alchemax almanac: %zu weapons, %zu recipes, %zu results\n", weapons, g_fusions.size(),
                 results.size());
    if (g_log)
    {
        for (size_t i = 0; i < g_fusions.size() && i < 30u; ++i)
        {
            std::fprintf(stderr, "[almanac] %s + %s = %s\n", nameOf(rdram, g_fusions[i].a), nameOf(rdram, g_fusions[i].b),
                         nameOf(rdram, g_fusions[i].result));
        }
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

void combineUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    // The fusion table ([[gp-0x18DC] + 0x90] + 0xC) loads when it is first asked for: its
    // virtual +0x30 (DataTableFindByKey's "ready?") starts it and answers no until it has its
    // records (+0x7C). Asked every half second until it has them, then the list is built.
    static int frames = 0;
    if (!g_fusionsBuilt && ++frames % 30 == 0)
    {
        const uint32_t owners =
            readWord(rdram, readWord(rdram, readWord(rdram, getRegU32(ctx, 28) - 0x18DCu) + 0x90u) + 0xCu);
        const uint32_t ready = owners ? readWord(rdram, readWord(rdram, owners) + 0x30u) : 0u;
        if (ready)
        {
            callGame(rdram, ctx, runtime, ready, {owners});
        }
        if (owners && readHalf(rdram, owners + 0x7Cu) > 0)
        {
            buildFusions(rdram, ctx, runtime, 0u);
        }
        else if (g_log && frames % 300 == 0)
        {
            std::fprintf(stderr, "[almanac] fusion table not loaded yet (%d frames; table %08X ready %08X vtable %08X)\n",
                         frames, owners, ready, readWord(rdram, owners));
        }
    }
    g_combineUpdate(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_runtime = &runtime;
    g_log = std::getenv("RG_ALMANAC_LOG") != nullptr;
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

const std::vector<Fusion> &fusions()
{
    return g_fusions;
}

} // namespace rg::alchemaxalmanac
