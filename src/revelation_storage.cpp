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
#include "return_hook.h"
#include "revelation_storage_logic.h"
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

static_assert(logic::kRamSize == PS2_RAM_SIZE, "revelation_storage_logic.h's memory size is the framework's");

PS2Runtime::RecompiledFunction g_hasItem = nullptr;
PS2Runtime::RecompiledFunction g_countById = nullptr;
PS2Runtime::RecompiledFunction g_findInRange = nullptr;
PS2Runtime::RecompiledFunction g_findByUniqueId = nullptr;
std::atomic<bool> g_enabled{true};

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

// The borrow out now, if any (revelation_storage_logic.h). Put back once the item is placed
// or the chart is closed, so the bag and the storage end as they were (but for what the
// placing used up; with items that never run out, nothing). The storage need not have a
// free place.
logic::Borrow g_borrow;

void restoreBorrow(uint8_t *rdram, R5900Context *, PS2Runtime *)
{
    logic::restore(rdram, g_borrow);
}

// After the item is placed (RevelationBoardPlaceItem) or the chart is closed
// (RevelationBoardClose, also after a cancelled pick): the borrow put back.
constexpr uint32_t kBoardPlaceItem = 0x003E9B40u;
constexpr uint32_t kBoardClose = 0x00347B90u;
PS2Runtime::RecompiledFunction g_boardPlaceItem = nullptr;
PS2Runtime::RecompiledFunction g_boardClose = nullptr;

// Once RevelationBoardPlaceItem has really returned: a call inside it can hand the rest of
// it back to the run loop (return_hook.h), and putting the item back then would take it
// out of the bag while the placing still uses it.
void afterPlaceItem(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t)
{
    logic::restore(rdram, g_borrow);
}

void boardPlaceItem(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    rg::hooks::callThen(g_boardPlaceItem, rdram, ctx, runtime, &afterPlaceItem, 0u);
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
    logic::Borrow brought;
    switch (logic::borrow(rdram, stack, brought))
    {
    case logic::BorrowResult::Brought:
        g_borrow = brought;
        std::fprintf(stderr, "[rg] Revelation Flow: item %04X brought from the storage to bag place %d%s\n",
                     item & 0xFFFFu, brought.to,
                     brought.displaced != 0u ? " (the bag's last item waits in the storage)" : "");
        break;
    case logic::BorrowResult::Failed:
        std::fprintf(stderr, "[rg] Revelation Flow: item %04X could not be brought from the storage\n",
                     item & 0xFFFFu);
        break;
    default:
        break;
    }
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
    if (g_borrow.stack != 0u && getRegU32(ctx, 31) == kNameShownReturn &&
        (getRegU32(ctx, 6) & 0x1FFFFFFFu) == kNameBuffer && getRegU32(ctx, 18) == g_borrow.stack)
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
    if (g_borrow.stack != 0u && inBag != g_borrow.stack)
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

uint32_t borrowedStack()
{
    return g_borrow.stack;
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::revelationstorage
