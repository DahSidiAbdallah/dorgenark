#include "instant_text.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>

#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::instanttext
{
namespace
{

constexpr uint32_t kMesWinGetInstant = 0x00277600u;
// MesWinGetSeEnabled (a leaf: the window's +0x85 byte): MesWinDraw (0x270CB0 to
// 0x2710B0) asks it before the typing sound. With the text at once there is nothing
// being typed to sound.
constexpr uint32_t kMesWinGetSeEnabled = 0x00272B40u;
constexpr uint32_t kDrawStart = 0x00270CB0u;
constexpr uint32_t kDrawEnd = 0x002710B0u;

PS2Runtime::RecompiledFunction g_original = nullptr;
PS2Runtime::RecompiledFunction g_seEnabled = nullptr;
std::atomic<bool> g_enabled{false};

void mesWinGetInstant(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_enabled.load(std::memory_order_relaxed))
    {
        g_original(rdram, ctx, runtime);
        return;
    }
    setReturnS32(ctx, 1);
    // A host function stands in for the guest's `jr ra` too (see
    // libc_rand.cpp).
    ctx->pc = getRegU32(ctx, 31);
}

void mesWinGetSeEnabled(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t from = getRegU32(ctx, 31);
    if (g_enabled.load(std::memory_order_relaxed) && from >= kDrawStart && from < kDrawEnd)
    {
        setReturnS32(ctx, 0);
        ctx->pc = from;
        return;
    }
    g_seEnabled(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    const char *enabled = std::getenv("RG_INSTANT_TEXT");
    if (enabled && *enabled && *enabled != '0')
    {
        setEnabled(true);
    }
    if (!rg::timing::hookFunction(runtime, kMesWinGetInstant, &mesWinGetInstant, g_original) ||
        !rg::timing::hookFunction(runtime, kMesWinGetSeEnabled, &mesWinGetSeEnabled, g_seEnabled))
    {
        std::fprintf(stderr, "[rg] the text stays letter by letter\n");
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::instanttext
