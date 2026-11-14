#include "revelation_storage.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <vector>

#include <smmintrin.h>

#include "game_call.h"
#include "landing_marker.h"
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
    {0x003E9580u, 0x003E97B0u}, // SkillFlowHasLearnable (the menu's and the characters' glow)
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

// The storage's first and last places, in the same range table as the bag's.
constexpr uint32_t kStorageFirst = 0x00465A38u;
constexpr uint32_t kStorageLast = 0x00465A40u;

// A borrow: the item brought from the storage (its stack and the storage place it came
// from) and, for a full bag, the bag item that stepped to the storage (its stack and
// bag place). Both are put back once the item is placed or the chart is closed, so
// the bag and the storage end as they were (but for what the placing used up; with
// items that never run out, nothing).
uint32_t g_borrowed = 0u;
int32_t g_borrowedFrom = -1;
uint32_t g_displaced = 0u;
int32_t g_displacedPlace = -1;

// A free place between the places at `firstAt` and `lastAt` (the bag's or the
// storage's), or -1; `holder`, when given, gets the stack at the range's last place.
int32_t freePlace(const uint8_t *rdram, uint32_t firstAt, uint32_t lastAt, uint32_t *holder = nullptr)
{
    uint32_t party = 0u, pool = 0u, elements = 0u, stride = 0u, size = 0u, used = 0u;
    int32_t first = 0, last = -1;
    if (!read(rdram, kGameData + kGameDataParty, party) || !read(rdram, party + kPartyPool, pool) ||
        !read(rdram, pool + kPoolElements, elements) || !read(rdram, pool + kPoolStride, stride) ||
        !read(rdram, pool + kPoolSize, size) || !read(rdram, pool + kPoolUsed, used) ||
        !read(rdram, firstAt, first) || !read(rdram, lastAt, last) || last < first)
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
            if (holder && place == last)
            {
                *holder = elements + stride * index;
            }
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

// Whether `stack` is still an item of the party's (its pool slot in use), and its place.
bool stackPlace(const uint8_t *rdram, uint32_t stack, int16_t &place)
{
    uint32_t party = 0u, pool = 0u, elements = 0u, stride = 0u, size = 0u, used = 0u, bits = 0u;
    if (stack == 0u || !read(rdram, kGameData + kGameDataParty, party) || !read(rdram, party + kPartyPool, pool) ||
        !read(rdram, pool + kPoolElements, elements) || !read(rdram, pool + kPoolStride, stride) ||
        !read(rdram, pool + kPoolSize, size) || !read(rdram, pool + kPoolUsed, used) || stride == 0u ||
        stack < elements)
    {
        return false;
    }
    const uint32_t index = (stack - elements) / stride;
    return index < size && read(rdram, used + (index >> 5u) * 4u, bits) && (bits & (1u << (index & 31u))) &&
           read(rdram, stack + kStackPlace, place);
}

// The borrow put back: what is left of the borrowed item to its storage place, then the
// bag item that made room to its bag place.
void restoreBorrow(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    uint32_t party = 0u;
    if ((g_borrowed == 0u && g_displaced == 0u) || !read(rdram, kGameData + kGameDataParty, party))
    {
        return;
    }
    int16_t at = -1;
    if (g_borrowed != 0u && g_borrowedFrom >= 0 && stackPlace(rdram, g_borrowed, at))
    {
        callGame(rdram, ctx, runtime, kInvMoveItem,
                 {party, g_borrowed, static_cast<uint32_t>(g_borrowedFrom), 0xFFFFFFFFu, 0u, 0u, 0u, 0u});
    }
    if (g_displaced != 0u && g_displacedPlace >= 0 && stackPlace(rdram, g_displaced, at))
    {
        callGame(rdram, ctx, runtime, kInvMoveItem,
                 {party, g_displaced, static_cast<uint32_t>(g_displacedPlace), 0xFFFFFFFFu, 0u, 0u, 0u, 0u});
    }
    g_borrowed = 0u;
    g_borrowedFrom = -1;
    g_displaced = 0u;
    g_displacedPlace = -1;
}

// After the item is placed (RevelationBoardPlaceItem) or the chart is closed
// (RevelationBoardClose, also after a cancelled pick): the borrow put back.
constexpr uint32_t kBoardPlaceItem = 0x003E9B40u;
constexpr uint32_t kBoardClose = 0x00347B90u;
PS2Runtime::RecompiledFunction g_boardPlaceItem = nullptr;
PS2Runtime::RecompiledFunction g_boardClose = nullptr;

void boardPlaceItem(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_boardPlaceItem(rdram, ctx, runtime);
    R5900Context call = *ctx;
    restoreBorrow(rdram, &call, runtime);
}

void boardClose(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    R5900Context call = *ctx;
    restoreBorrow(rdram, &call, runtime);
    g_boardClose(rdram, ctx, runtime);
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
        uint32_t lastStack = 0u;
        int32_t place = stack != 0u ? freePlace(rdram, kBagFirst, kBagLast, &lastStack) : -1;
        // A full bag: its last place's item steps to the storage for the moment
        // (restoreBorrow puts it back).
        int32_t last = -1;
        if (stack != 0u && place < 0 && lastStack != 0u && g_borrowed == 0u && read(rdram, kBagLast, last))
        {
            const int32_t spare = freePlace(rdram, kStorageFirst, kStorageLast);
            if (spare >= 0)
            {
                callGame(rdram, ctx, runtime, kInvMoveItem,
                         {party, lastStack, static_cast<uint32_t>(spare), 0xFFFFFFFFu, 0u, 0u, 0u, 0u});
                g_displaced = lastStack;
                g_displacedPlace = last;
                place = freePlace(rdram, kBagFirst, kBagLast);
            }
        }
        int16_t from = -1;
        if (place >= 0 && stackPlace(rdram, stack, from))
        {
            g_borrowed = stack;
            g_borrowedFrom = from;
            callGame(rdram, ctx, runtime, kInvMoveItem,
                     {party, stack, static_cast<uint32_t>(place), 0xFFFFFFFFu, 0u, 0u, 0u, 0u});
            rg::landingmarker::showNote("Brought from the Item Storage", 2.5f);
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
        rg::timing::hookFunction(runtime, kInvFindByUniqueId, &findByUniqueId, g_findByUniqueId) &&
        rg::timing::hookFunction(runtime, kBoardPlaceItem, &boardPlaceItem, g_boardPlaceItem) &&
        rg::timing::hookFunction(runtime, kBoardClose, &boardClose, g_boardClose);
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
