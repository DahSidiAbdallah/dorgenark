#include "scene_blur.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <iterator>

#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::sceneblur
{
namespace
{

// GameSceneDofDraw(scene, name, texture): the map's depth of field, by time of day
// (RGDecomp's GameSceneDofDraw_1cefb0.c). DofFilterDrawMaybe copies the frame into a
// half-size texture, then draws it back over everything farther than the map's
// distances (z test), each pass smaller again: the farther, the softer.
constexpr uint32_t kDofDraw = 0x001CEFB0u;

PS2Runtime::RecompiledFunction g_dofDraw = nullptr;
std::atomic<bool> g_depthBlur{true};

void dofDraw(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_depthBlur.load(std::memory_order_relaxed))
    {
        ctx->pc = getRegU32(ctx, 31); // skipped: back to the caller
        return;
    }
    g_dofDraw(rdram, ctx, runtime);
}

// Test switches: RG_NO_GLARE (TaskDrawGlare's GlareFilterDraw, 0x17A0D0), RG_NO_FOCUS
// (TaskDrawFocus's FocusFilterDraw, 0x17C000), RG_NO_CBLUR (GameSceneCBlurDraw, 0x1CF860).
struct Skip
{
    const char *env;
    uint32_t address;
    PS2Runtime::RecompiledFunction original;
    bool skip;
};
Skip g_skips[] = {
    {"RG_NO_GLARE", 0x0017A0D0u, nullptr, false},
    {"RG_NO_FOCUS", 0x0017C000u, nullptr, false},
    {"RG_NO_CBLUR", 0x001CF860u, nullptr, false},
};
template <int I> void skipped(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_skips[I].skip)
    {
        g_skips[I].original(rdram, ctx, runtime);
        return;
    }
    ctx->pc = getRegU32(ctx, 31);
}
constexpr PS2Runtime::RecompiledFunction kSkipped[] = {&skipped<0>, &skipped<1>, &skipped<2>};

} // namespace

void install(PS2Runtime &runtime)
{
    for (size_t i = 0; i < std::size(g_skips); ++i)
    {
        g_skips[i].skip = std::getenv(g_skips[i].env) != nullptr;
        if (g_skips[i].skip)
        {
            rg::timing::hookFunction(runtime, g_skips[i].address, kSkipped[i], g_skips[i].original);
            std::fprintf(stderr, "[rg] %s: skipped\n", g_skips[i].env);
        }
    }
    if (const char *value = std::getenv("RG_DEPTH_BLUR"))
    {
        g_depthBlur.store(*value != '0', std::memory_order_relaxed);
    }
    if (!rg::timing::hookFunction(runtime, kDofDraw, &dofDraw, g_dofDraw))
    {
        std::fprintf(stderr, "[rg] depth blur: the hook is missing, see above\n");
    }
}

void setDepthBlur(bool on)
{
    g_depthBlur.store(on, std::memory_order_relaxed);
}

} // namespace rg::sceneblur
