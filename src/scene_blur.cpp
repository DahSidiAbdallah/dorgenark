#include "scene_blur.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>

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

} // namespace

void install(PS2Runtime &runtime)
{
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
