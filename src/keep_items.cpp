#include "keep_items.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <smmintrin.h>

#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::keepitems
{
namespace
{

constexpr uint32_t kItemStackSetCount = 0x003D3870u;
constexpr uint32_t kItemCount = 0x14u;

PS2Runtime::RecompiledFunction g_setCount = nullptr;
std::atomic<bool> g_enabled{false};

void itemStackSetCount(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t item = getRegU32(ctx, 4) & 0x1FFFFFFFu;
    if (g_enabled.load(std::memory_order_relaxed) && item != 0u && item + kItemCount + 2u <= PS2_RAM_SIZE)
    {
        int16_t held = 0;
        std::memcpy(&held, rdram + item + kItemCount, sizeof(held));
        const int16_t wanted = static_cast<int16_t>(getRegU32(ctx, 5));
        if (wanted < held)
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
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::keepitems
