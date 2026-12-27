#include "scene_blur.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "game_call.h"
#include "gfx/backends/sdlgpu/sdlgpu_window.h"
#include "ps2_runtime.h"
#include "scene_fires.h"
#include "scene_surfaces.h"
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

// TaskDrawShadowMap and TaskDrawShadow: the game's shadows of people, each by a light of its
// own. Left out while the sun's are drawn (scene_finish.frag): two shadows of one person,
// lying apart, looked split (Dah 2026-12-18).
constexpr uint32_t kShadowMap = 0x001F70F0u, kShadow = 0x001F7360u;
PS2Runtime::RecompiledFunction g_shadowMap = nullptr, g_shadow = nullptr;
template <PS2Runtime::RecompiledFunction *Original>
void ownShadow(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (dq8::gfx::sunShadowsShown())
        ctx->pc = getRegU32(ctx, 31); // skipped: back to the caller
    else
        (*Original)(rdram, ctx, runtime);
}
std::atomic<bool> g_depthBlur{true};

// The scene ends here: what follows is blur, then the 2D. Told to the renderer by a sprite it
// does not draw, with how the scene is seen, for its ambient occlusion and smoothed edges.
constexpr uint32_t kDrawContext = 0x004810A4u;
constexpr uint32_t kDrawView = 0xF20u;
constexpr uint32_t kViewMatrix = 0x1C0u;
constexpr uint32_t kViewOffset = 0x14u + 0x24u;
constexpr uint32_t kViewSize = 0x14u + 0x14u;

bool sceneView(const uint8_t *rdram, dq8::gfx::SdlGpuSceneView &out)
{
    uint32_t context = 0u, view = 0u;
    std::memcpy(&context, rdram + kDrawContext, 4);
    context &= 0x1FFFFFFFu;
    if (context == 0u || context + kDrawView + 4u > PS2_RAM_SIZE)
        return false;
    std::memcpy(&view, rdram + context + kDrawView, 4);
    view &= 0x1FFFFFFFu;
    if (view == 0u || view + kViewMatrix + 64u > PS2_RAM_SIZE)
        return false;
    float m[16], offset[2], size[2];
    std::memcpy(m, rdram + view + kViewMatrix, sizeof(m));
    std::memcpy(offset, rdram + view + kViewOffset, sizeof(offset));
    std::memcpy(size, rdram + view + kViewSize, sizeof(size));
    // m[0], m[4], m[8], m[12] give x times the distance, m[3].. the distance.
    const auto dot = [&](int a, int b) { return m[a] * m[b] + m[a + 4] * m[b + 4] + m[a + 8] * m[b + 8]; };
    const float ww = dot(3, 3);
    if (!(ww > 1.0e-6f))
        return false;
    const float unit = std::sqrt(ww);
    const float cx = dot(0, 3) / ww, cy = dot(1, 3) / ww, cz = dot(2, 3) / ww;
    out.a = cz;
    out.b = (m[14] - cz * m[15]) / unit;
    out.focalX = std::sqrt(std::max(dot(0, 0) - cx * cx * ww, 0.0f)) / unit;
    out.focalY = std::sqrt(std::max(dot(1, 1) - cy * cy * ww, 0.0f)) / unit;
    out.centreX = cx - (offset[0] - size[0] * 0.5f);
    out.centreY = cy - (offset[1] - size[1] * 0.5f);
    const float across = out.focalX * unit, down = out.focalY * unit;
    if (!(across > 0.0f) || !(down > 0.0f))
        return false;
    float far[3]; // the world's origin along each axis
    for (int i = 0; i < 4; ++i)
    {
        const float ahead = m[i * 4 + 3];
        const float along[3] = {(m[i * 4] - cx * ahead) / across, (m[i * 4 + 1] - cy * ahead) / down, ahead / unit};
        for (int axis = 0; axis < 3; ++axis)
            (i < 3 ? out.axes[axis * 3 + i] : far[axis]) = along[axis];
    }
    for (int i = 0; i < 3; ++i)
        out.eye[i] = -(out.axes[i] * far[0] + out.axes[3 + i] * far[1] + out.axes[6 + i] * far[2]);
    return std::isfinite(out.b) && std::isfinite(out.eye[0]) && out.focalX > 1.0f && out.focalY > 1.0f;
}

void markSceneEnd(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    dq8::gfx::SdlGpuSceneView view;
    if (!sceneView(rdram, view))
        return;
    static const bool log = std::getenv("RG_SCENE_LOG") != nullptr;
    static int frames = 0;
    if (log && frames++ % 60 == 0)
        std::fprintf(stderr, "[scene] a %.1f b %.1f focal %.1f %.1f centre %.1f %.1f\n", view.a, view.b, view.focalX,
                     view.focalY, view.centreX, view.centreY);
    rg::surfaces::describe(rdram, ctx, runtime, view);
    rg::fires::describe(view);
    dq8::gfx::setSceneView(view);
    const uint32_t draw = callGame(rdram, ctx, runtime, 0x0015DE80u, {}); // GetDrawCtx
    if (draw == 0u)
        return;
    R5900Context call = *ctx;
    call.f[12] = 1.0f;
    callGame(rdram, &call, runtime, 0x001418C0u, {draw, 0x31Bu}); // the order the blur draws at
    const uint32_t packet = callGame(rdram, ctx, runtime, 0x00141B00u, {draw});
    if (packet == 0u)
        return;
    const auto set = [&](uint32_t function, uint32_t value) { callGame(rdram, ctx, runtime, function, {packet, value}); };
    set(0x0013E2F0u, 0u); // origin mode
    set(0x0013E460u, 0u); // no depth test
    set(0x0013E430u, 1u); // depth kept
    set(0x0013E4D0u, 0u); // no alpha test
    set(0x0013E400u, 0u); // untextured
    set(0x0013E500u, 1u); // blended, at alpha 0: nothing to see even if it were drawn
    set(0x0013F730u, 6u); // a sprite
    callGame(rdram, ctx, runtime, 0x0013EE40u,
             {packet, dq8::gfx::kSceneEndMark[0], dq8::gfx::kSceneEndMark[1], dq8::gfx::kSceneEndMark[2], 0u});
    callGame(rdram, ctx, runtime, 0x0013EF10u, {packet, 0u, 0u, 0u});
    callGame(rdram, ctx, runtime, 0x0013EF10u, {packet, 16u, 16u, 0u});
    callGame(rdram, ctx, runtime, 0x0013F5B0u, {packet});
    callGame(rdram, ctx, runtime, 0x00141A20u, {draw});
}

bool g_marked = false; // this frame's scene, by its status task

void dofDraw(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!std::exchange(g_marked, false))
        markSceneEnd(rdram, ctx, runtime);
    if (!g_depthBlur.load(std::memory_order_relaxed))
    {
        ctx->pc = getRegU32(ctx, 31); // skipped: back to the caller
        return;
    }
    g_dofDraw(rdram, ctx, runtime);
}

} // namespace

void beforeStatus(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    markSceneEnd(rdram, ctx, runtime);
    g_marked = true;
}

void install(PS2Runtime &runtime)
{
    if (const char *value = std::getenv("RG_DEPTH_BLUR"))
    {
        g_depthBlur.store(*value != '0', std::memory_order_relaxed);
    }
    if (!rg::timing::hookFunction(runtime, kShadowMap, &ownShadow<&g_shadowMap>, g_shadowMap) ||
        !rg::timing::hookFunction(runtime, kShadow, &ownShadow<&g_shadow>, g_shadow))
        std::fprintf(stderr, "[rg] sun shadows: a hook is missing, see above\n");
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
