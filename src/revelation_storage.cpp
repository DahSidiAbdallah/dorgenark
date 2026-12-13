#include "revelation_storage.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <vector>

#include <smmintrin.h>

#include "game_call.h"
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
// RevelationItemSelectOpen: its look for the spot's item (InvFindInCategoryRange, kind 0)
// places the picker's cursor. The picker shows the bag's pages, so an item only in the
// storage is brought into the bag first. Any of its calls counts (not one return address).
constexpr Range kPickerOpen{0x00346F40u, 0x003472F8u};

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

// A borrow: the item brought from the storage (its stack, the bag place it was brought to
// and the storage place it came from) and, when the bag had no free place, the bag item it
// swapped places with, which waits at that storage place. Put back once the item is placed
// or the chart is closed, so the bag and the storage end as they were (but for what the
// placing used up; with items that never run out, nothing). The storage need not have a
// free place.
uint32_t g_borrowed = 0u;
int32_t g_borrowedTo = -1;
int32_t g_borrowedFrom = -1;
uint32_t g_displaced = 0u;

// A free place in the bag, or -1; `holder` gets the stack at the bag's last place.
int32_t freeBagPlace(const uint8_t *rdram, uint32_t &holder)
{
    uint32_t party = 0u, pool = 0u, elements = 0u, stride = 0u, size = 0u, used = 0u;
    int32_t first = 0, last = -1;
    holder = 0u;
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
            if (place == last)
            {
                holder = elements + stride * index;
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

// The party's stack at `place`, or 0.
uint32_t stackAt(const uint8_t *rdram, int32_t place)
{
    uint32_t party = 0u, pool = 0u, elements = 0u, stride = 0u, size = 0u, used = 0u;
    if (!read(rdram, kGameData + kGameDataParty, party) || !read(rdram, party + kPartyPool, pool) ||
        !read(rdram, pool + kPoolElements, elements) || !read(rdram, pool + kPoolStride, stride) ||
        !read(rdram, pool + kPoolSize, size) || !read(rdram, pool + kPoolUsed, used))
    {
        return 0u;
    }
    for (uint32_t index = 0u; index < size && index < 4096u; ++index)
    {
        uint32_t bits = 0u;
        int16_t at = 0;
        if (read(rdram, used + (index >> 5u) * 4u, bits) && (bits & (1u << (index & 31u))) &&
            read(rdram, elements + stride * index + kStackPlace, at) && at == place)
        {
            return elements + stride * index;
        }
    }
    return 0u;
}

// A stack's place set, as items_menu.cpp's Arrange sets them: where a stack is (the bag,
// the storage) is its place alone. InvMoveItem won't take a storage stack to a bag place
// (Dah's log, 2026-12-13: it returned 0 and moved nothing), so the borrow sets the places.
void setPlace(uint8_t *rdram, uint32_t stack, int32_t place)
{
    const int16_t value = static_cast<int16_t>(place);
    std::memcpy(rdram + (stack & 0x1FFFFFFFu) + kStackPlace, &value, sizeof(value));
}

// The borrow put back: what is left of the borrowed item to its storage place (the bag item
// waiting there swaps back to the bag); or, the item used up, that bag item to its place.
void restoreBorrow(uint8_t *rdram, R5900Context *, PS2Runtime *)
{
    if (g_borrowed != 0u)
    {
        int16_t at = -1, displacedAt = -1;
        const bool borrowedThere = stackPlace(rdram, g_borrowed, at) && at == g_borrowedTo;
        const bool displacedThere =
            g_displaced != 0u && stackPlace(rdram, g_displaced, displacedAt) && displacedAt == g_borrowedFrom;
        if (borrowedThere)
        {
            setPlace(rdram, g_borrowed, g_borrowedFrom);
        }
        if (displacedThere && (borrowedThere || stackAt(rdram, g_borrowedTo) == 0u))
        {
            setPlace(rdram, g_displaced, g_borrowedTo);
        }
    }
    g_borrowed = 0u;
    g_borrowedTo = -1;
    g_borrowedFrom = -1;
    g_displaced = 0u;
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

// The storage's stack of the spot's item brought to the bag: to a free place, or, the bag
// full, swapped with the bag's last item.
void borrow(uint8_t *rdram, uint32_t stack, uint32_t item)
{
    int16_t from = -1;
    if (!stackPlace(rdram, stack, from))
    {
        return;
    }
    int32_t bagFirst = 0, bagLast = -1;
    if (!read(rdram, kBagFirst, bagFirst) || !read(rdram, kBagLast, bagLast) || (from >= bagFirst && from <= bagLast))
    {
        return;
    }
    uint32_t lastStack = 0u;
    int32_t to = freeBagPlace(rdram, lastStack);
    if (to >= 0)
    {
        lastStack = 0u;
    }
    else if (lastStack == 0u)
    {
        return;
    }
    else
    {
        to = bagLast;
    }
    // The full bag's last item to the stored item's place, the stored item to the bag.
    if (lastStack != 0u)
    {
        setPlace(rdram, lastStack, from);
    }
    setPlace(rdram, stack, to);
    int16_t now = -1;
    if (!stackPlace(rdram, stack, now) || now != to)
    {
        std::fprintf(stderr, "[rg] Revelation Flow: item %04X could not be brought from the storage\n",
                     item & 0xFFFFu);
        return;
    }
    g_borrowed = stack;
    g_borrowedTo = to;
    g_borrowedFrom = from;
    g_displaced = lastStack;
    std::fprintf(stderr, "[rg] Revelation Flow: item %04X brought from the storage to bag place %d%s\n",
                 item & 0xFFFFu, to, lastStack != 0u ? " (the bag's last item waits in the storage)" : "");
}

// The picker's item box says where a borrowed item came from. MenuItemInfoPopupShow writes
// the item's name into 0x4DB390 and shows it with UiSetTextString(list, widget, text, 0),
// returning to 0x2A3590, its s2 the stack (as items_menu.cpp reads it). This hook is
// installed before items_menu.cpp's, so that one runs first and its count ("  x1") is
// already on the line: the note goes after it, short, as the counts are.
constexpr uint32_t kSetTextString = 0x0028F510u;
constexpr uint32_t kNameShownReturn = 0x002A3590u;
constexpr uint32_t kNameBuffer = 0x004DB390u;
constexpr uint32_t kNameBytes = 96u;
constexpr char kBorrowedNote[] = "  from storage";
PS2Runtime::RecompiledFunction g_setTextString = nullptr;

void setTextString(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_borrowed != 0u && getRegU32(ctx, 31) == kNameShownReturn &&
        (getRegU32(ctx, 6) & 0x1FFFFFFFu) == kNameBuffer && getRegU32(ctx, 18) == g_borrowed)
    {
        char *name = reinterpret_cast<char *>(rdram + kNameBuffer);
        const size_t length = strnlen(name, kNameBytes - 1u);
        if (length + sizeof(kBorrowedNote) <= kNameBytes)
        {
            std::memcpy(name + length, kBorrowedNote, sizeof(kBorrowedNote));
        }
    }
    g_setTextString(rdram, ctx, runtime);
}

void findInRange(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    if (!g_enabled.load(std::memory_order_relaxed) || ra <= kPickerOpen.first || ra > kPickerOpen.last + 8u ||
        static_cast<int32_t>(getRegU32(ctx, 6)) != kKindBag)
    {
        widen(ctx);
        g_findInRange(rdram, ctx, runtime);
        return;
    }
    // The picker opening: the spot's item looked for in the bag, or else brought there from
    // the storage, then looked for in the bag as the game asked, so the picker opens on it.
    // An earlier borrow still out, for another spot, is put back first.
    const uint32_t party = getRegU32(ctx, 4), item = getRegU32(ctx, 5);
    const auto find = [&](int32_t kind) {
        return callGame(rdram, ctx, runtime, kInvFindInCategoryRange,
                        {party, item, static_cast<uint32_t>(kind), getRegU32(ctx, 7), getRegU32(ctx, 8),
                         getRegU32(ctx, 9)});
    };
    uint32_t inBag = find(kKindBag);
    if (g_borrowed != 0u && inBag != g_borrowed)
    {
        R5900Context call = *ctx;
        restoreBorrow(rdram, &call, runtime);
        inBag = find(kKindBag);
    }
    if (inBag == 0u)
    {
        if (const uint32_t stack = find(kKindBagThenStorage))
        {
            borrow(rdram, stack, item);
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
        rg::timing::hookFunction(runtime, kInvHasItemInCategory, &hasItem, g_hasItem) &&
        rg::timing::hookFunction(runtime, kInvCountById, &countById, g_countById) &&
        rg::timing::hookFunction(runtime, kInvFindInCategoryRange, &findInRange, g_findInRange) &&
        rg::timing::hookFunction(runtime, kInvFindByUniqueId, &findByUniqueId, g_findByUniqueId) &&
        rg::timing::hookFunction(runtime, kBoardPlaceItem, &boardPlaceItem, g_boardPlaceItem) &&
        rg::timing::hookFunction(runtime, kBoardClose, &boardClose, g_boardClose) &&
        rg::timing::hookFunction(runtime, kSetTextString, &setTextString, g_setTextString);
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
