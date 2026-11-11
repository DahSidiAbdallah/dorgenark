#include "revelation_storage.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <vector>

#include <smmintrin.h>

#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::revelationstorage
{
namespace
{

// The inventory's questions, each with the kind of places to look in as its third argument
// (a2): 0 the bag, 10 the bag then the storage (the range table at 0x4659E8).
constexpr uint32_t kInvHasItemInCategory = 0x003C7F40u;
constexpr uint32_t kInvCountById = 0x003C78D0u;
constexpr uint32_t kInvFindInCategoryRange = 0x003C8370u;
constexpr uint32_t kInvFindByUniqueId = 0x003C85D0u;
// InvMoveItem(party, stack, place, -1, 0, 0, 0, 0), as menu_equip.cpp moves stacks.
constexpr uint32_t kInvMoveItem = 0x003C5B10u;
constexpr int32_t kKindBag = 0;
constexpr int32_t kKindBagThenStorage = 10;

// The Revelation Flow's code that asks them: the board, its confirm, the item picker and
// the placing, and SkillFlowCountByItem as the confirm asks it. First and last address.
struct Range
{
    uint32_t first, last;
};
constexpr Range kRevelation[] = {
    {0x00347DD0u, 0x00348A34u}, // MenuRevelationBoardState
    {0x003476A0u, 0x00347B68u}, // MenuRevelationConfirmOpenState
    {0x003E9B40u, 0x003EAA48u}, // RevelationBoardPlaceItem
    {0x003EAEC0u, 0x003EB500u}, // RevelationBoardRefresh (which spots can take their item)
    {0x00346F40u, 0x003472F8u}, // RevelationItemSelectOpen
    {0x00346AF0u, 0x00346F34u}, // RevelationItemSelect
    {0x003E97C0u, 0x003E9A9Cu}, // SkillFlowCountByItem
};
// RevelationItemSelectOpen's look for the spot's item (InvFindInCategoryRange): the picker
// shows the bag's pages, so an item only in the storage is brought into the bag first.
constexpr uint32_t kPickerFindReturn = 0x003471F0u;

// The pool, as factory_autobuild.cpp reads it.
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

PS2Runtime::RecompiledFunction g_hasItem = nullptr;
PS2Runtime::RecompiledFunction g_countById = nullptr;
PS2Runtime::RecompiledFunction g_findInRange = nullptr;
PS2Runtime::RecompiledFunction g_findByUniqueId = nullptr;
std::atomic<bool> g_enabled{true};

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

void setArgument(R5900Context &ctx, int reg, uint32_t value)
{
    ctx.r[reg] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(value)));
}

bool fromRevelation(const R5900Context *ctx)
{
    const uint32_t ra = getRegU32(ctx, 31);
    for (const Range &range : kRevelation)
    {
        if (ra > range.first && ra <= range.last + 8u)
        {
            return true;
        }
    }
    return false;
}

// Asked by the Revelation Flow about the bag: asked about the bag and the storage instead.
void widen(R5900Context *ctx)
{
    if (g_enabled.load(std::memory_order_relaxed) && static_cast<int32_t>(getRegU32(ctx, 6)) == kKindBag &&
        fromRevelation(ctx))
    {
        setArgument(*ctx, 6, static_cast<uint32_t>(kKindBagThenStorage));
    }
}

void hasItem(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    widen(ctx);
    g_hasItem(rdram, ctx, runtime);
}

void countById(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    widen(ctx);
    g_countById(rdram, ctx, runtime);
}

void findByUniqueId(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    widen(ctx);
    g_findByUniqueId(rdram, ctx, runtime);
}

// Runs a game function to its end on a copy of the context, as the game's run loop would
// (an indirect call or a scheduler checkpoint inside it comes back here with pc set).
uint32_t callGame(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t function,
                  std::initializer_list<uint32_t> arguments)
{
    R5900Context local = *ctx;
    int reg = 4;
    for (const uint32_t argument : arguments)
    {
        setArgument(local, reg++, argument);
    }
    setArgument(local, 29, (getRegU32(ctx, 29) - 0x400u) & ~0xFu);
    setArgument(local, 31, 0u);
    local.pc = function;
    for (int step = 0; step < 100000 && local.pc != 0u; ++step)
    {
        if (!runtime->hasFunction(local.pc))
        {
            return 0u;
        }
        runtime->lookupFunction(local.pc)(rdram, &local, runtime);
    }
    return getRegU32(&local, 2);
}

// A free place in the bag, or -1.
int32_t freeBagPlace(const uint8_t *rdram)
{
    uint32_t party = 0u, pool = 0u, elements = 0u, stride = 0u, size = 0u, used = 0u;
    int32_t first = 0, last = -1;
    if (!read(rdram, kGameData + kGameDataParty, party) || !read(rdram, party + kPartyPool, pool) ||
        !read(rdram, pool + kPoolElements, elements) || !read(rdram, pool + kPoolStride, stride) ||
        !read(rdram, pool + kPoolSize, size) || !read(rdram, pool + kPoolUsed, used) ||
        !read(rdram, kBagFirst, first) || !read(rdram, kBagLast, last) || last < first)
    {
        return -1;
    }
    std::vector<bool> taken(static_cast<size_t>(last - first + 1), false);
    for (uint32_t index = 0u; index < size && index < 4096u; ++index)
    {
        uint32_t bits = 0u;
        int16_t place = 0;
        if (read(rdram, used + (index >> 5u) * 4u, bits) && (bits & (1u << (index & 31u))) &&
            read(rdram, elements + stride * index + kStackPlace, place) && place >= first && place <= last)
        {
            taken[static_cast<size_t>(place - first)] = true;
        }
    }
    for (int32_t place = first; place <= last; ++place)
    {
        if (!taken[static_cast<size_t>(place - first)])
        {
            return place;
        }
    }
    return -1;
}

void findInRange(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_enabled.load(std::memory_order_relaxed) || getRegU32(ctx, 31) != kPickerFindReturn ||
        static_cast<int32_t>(getRegU32(ctx, 6)) != kKindBag)
    {
        widen(ctx);
        g_findInRange(rdram, ctx, runtime);
        return;
    }
    // The picker: the spot's item in the bag, or else brought there from the storage, then
    // looked for in the bag as the game asked.
    const uint32_t party = getRegU32(ctx, 4), item = getRegU32(ctx, 5);
    if (callGame(rdram, ctx, runtime, kInvFindInCategoryRange,
                 {party, item, static_cast<uint32_t>(kKindBag), getRegU32(ctx, 7), getRegU32(ctx, 8),
                  getRegU32(ctx, 9)}) == 0u)
    {
        const uint32_t stack = callGame(rdram, ctx, runtime, kInvFindInCategoryRange,
                                        {party, item, static_cast<uint32_t>(kKindBagThenStorage),
                                         getRegU32(ctx, 7), getRegU32(ctx, 8), getRegU32(ctx, 9)});
        const int32_t place = stack != 0u ? freeBagPlace(rdram) : -1;
        if (place >= 0)
        {
            callGame(rdram, ctx, runtime, kInvMoveItem,
                     {party, stack, static_cast<uint32_t>(place), 0xFFFFFFFFu, 0u, 0u, 0u, 0u});
            std::fprintf(stderr, "[rg] Revelation Flow: item %04X brought from the storage to the bag\n",
                         item & 0xFFFFu);
        }
    }
    g_findInRange(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (const char *value = std::getenv("RG_REVELATION_STORAGE"))
    {
        g_enabled.store(*value != '0', std::memory_order_relaxed);
    }
    const bool complete =
        runtime.hasFunction(kInvMoveItem) &&
        rg::timing::hookFunction(runtime, kInvHasItemInCategory, &hasItem, g_hasItem) &&
        rg::timing::hookFunction(runtime, kInvCountById, &countById, g_countById) &&
        rg::timing::hookFunction(runtime, kInvFindInCategoryRange, &findInRange, g_findInRange) &&
        rg::timing::hookFunction(runtime, kInvFindByUniqueId, &findByUniqueId, g_findByUniqueId);
    if (!complete)
    {
        std::fprintf(stderr, "[rg] Revelation Flow from storage: a function is missing, see above\n");
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::revelationstorage
