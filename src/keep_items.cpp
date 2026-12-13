#include "keep_items.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include <smmintrin.h>

#include "keep_items_logic.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "scene_timing.h"

namespace rg::keepitems
{
namespace
{

constexpr uint32_t kItemStackSetCount = 0x003D3870u;
constexpr uint32_t kItemCount = 0x14u;

PS2Runtime::RecompiledFunction g_setCount = nullptr;
std::atomic<bool> g_enabled{false};

// The game's steps that move an item or give one up rather than spend it: while one runs,
// a count may fall (Dah, 2026-12-13: with every fall blocked, an item thrown away stayed,
// and a stack moved to another place was in both). The inventory's own discard and moves
// (InvDiscardItem; InvMoveItemMaybe, which the Items screen, the Item Storage and
// menu_equip.cpp's moves of several stacks all use; InvMoveItemToCategoryMaybe) and the
// story taking an item or setting its count (EvCmdInvConsumeItem, EvCmdInvAdjustItemCount).
struct Mover
{
    uint32_t address;
    const char *name;
};
constexpr Mover kMovers[] = {
    {0x003C5010u, "InvDiscardItem"},      {0x003C5B10u, "InvMoveItemMaybe"},
    {0x003C59B0u, "InvMoveItemToCategoryMaybe"}, {0x0025AF80u, "EvCmdInvConsumeItem"},
    {0x0025B9C0u, "EvCmdInvAdjustItemCount"},
};
constexpr size_t kMoverCount = sizeof(kMovers) / sizeof(kMovers[0]);
PS2Runtime::RecompiledFunction g_movers[kMoverCount] = {};
// How many of them are running (the game's thread). Taken down once each has returned to
// its caller (return_hook.h), so a step that stops for the scheduler partway still counts.
int g_moving = 0;

void moverDone(uint8_t *, R5900Context *, PS2Runtime *, uint32_t)
{
    if (g_moving > 0)
    {
        --g_moving;
    }
}

template <size_t Index>
void mover(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    ++g_moving;
    rg::hooks::callThen(g_movers[Index], rdram, ctx, runtime, &moverDone, 0u);
}

template <size_t... Index>
constexpr PS2Runtime::RecompiledFunction moverHook(size_t index, std::index_sequence<Index...>)
{
    constexpr PS2Runtime::RecompiledFunction hooks[] = {&mover<Index>...};
    return hooks[index];
}

void itemStackSetCount(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t item = getRegU32(ctx, 4) & 0x1FFFFFFFu;
    if (g_enabled.load(std::memory_order_relaxed) && item != 0u && item + kItemCount + 2u <= PS2_RAM_SIZE)
    {
        int16_t held = 0;
        std::memcpy(&held, rdram + item + kItemCount, sizeof(held));
        const int16_t wanted = static_cast<int16_t>(getRegU32(ctx, 5));
        if (!logic::countStands(held, wanted, g_moving))
        {
            ctx->r[5] = _mm_set_epi64x(_mm_extract_epi64(ctx->r[5], 1), held);
        }
    }
    g_setCount(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (const char *value = std::getenv("RG_KEEP_ITEMS"))
    {
        setEnabled(std::atoi(value) != 0);
    }
    if (!rg::timing::hookFunction(runtime, kItemStackSetCount, &itemStackSetCount, g_setCount))
    {
        std::fprintf(stderr, "[rg] keep items: the hook is missing, see above\n");
        return;
    }
    for (size_t index = 0; index < kMoverCount; ++index)
    {
        if (!rg::timing::hookFunction(runtime, kMovers[index].address,
                                      moverHook(index, std::make_index_sequence<kMoverCount>{}), g_movers[index]))
        {
            std::fprintf(stderr, "[rg] keep items: %s is not hooked, so it keeps its item too\n", kMovers[index].name);
        }
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::keepitems
