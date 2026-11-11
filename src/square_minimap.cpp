#include "square_minimap.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ps2_runtime.h"
#include "scene_timing.h"
#include "widescreen.h"

namespace rg::squareminimap
{
namespace
{

constexpr uint32_t kDrawEntry = 0x00325720u;
constexpr uint32_t kSetUV = 0x0013ED60u;
constexpr uint32_t kSetRGBAQ = 0x0013EE40u;
// The composite's texture filter (GsPktSetTexFilter from 0x327D28, nearest): zoomed out,
// nearest drops the corridors' thin edges into steps; filtered, they stay smooth.
constexpr uint32_t kSetTexFilter = 0x0013E3D0u;
constexpr uint32_t kCompositeFilterReturn = 0x00327D30u;
// The people's pass: IterNext from 0x327078 hands it each person's record (+0x08 its
// kind, 2 or 4 for the pointer above the head; +0x48 its flags, 1 shown, 2/4/8/0x10 the
// orb above the head, NpcObjDrawIcons; +0x56 bit 0 shown), its dot's colour set from
// 0x32703C. A person with an orb but no pointer is let through, its dot in the orb's
// colour; the record's kind is put back with the next person.
constexpr uint32_t kIterNext = 0x00370040u;
constexpr uint32_t kPeopleNextReturn = 0x00327080u;
constexpr uint32_t kPeopleColourReturn = 0x00327044u;
constexpr uint32_t kPersonKind = 0x08u;
constexpr uint32_t kPersonFlags = 0x48u;
// The corner map's window, 160 by 144 (MinimapSetNormalView): square here.
constexpr uint32_t kSetWinSize = 0x00324C50u;
constexpr int32_t kNormalWidth = 0xA0, kNormalHeight = 0x90, kSquare = 0x90;
// Its place (MinimapSetScreenAnchorPos, -1 for the game's: the frame's width less 0xD2):
// nearer the right edge, as far in from it as the button guide.
constexpr uint32_t kSetAnchor = 0x00324CA0u;
constexpr int32_t kFrameWidth = 512, kRightMargin = 24;
// The window's corner and size in the minimap (MinimapSetScreenAnchorPos, MinimapSetWinSize).
constexpr uint32_t kSetXYZf = 0x0013F060u;
// MinimapEmitQuadTris(-, packet, corners x4, t2 x, t3 y, ...): an icon, about (x, y). After
// the composite they go straight onto the frame (the leader's arrow, the markers), and move
// with the narrowed window.
constexpr uint32_t kEmitQuadTris = 0x00324E20u;
// MinimapIsCellExplored(map, cell, who, quadrant): whether a cell of the map has been walked.
// "Reveal Maps": every cell answers yes, so a map shows whole from the first step in it.
constexpr uint32_t kIsCellExplored = 0x00325550u;
// The clear of the map's own picture, and the composite to the screen.
constexpr uint32_t kClearColourReturn = 0x003259A4u;
constexpr uint32_t kCompositeFirst = 0x00327FD4u;
constexpr uint32_t kCompositeLast = 0x003285ECu;
// The minimap: its view (+0x11C: 0 the corner map, 2 the full map).
constexpr uint32_t kView = 0x11Cu;
constexpr uint32_t kGameMode = 0x004B51A0u;
constexpr uint32_t kModeField = 6u;
// The corner map's middle in its picture's texels: 100..260 by 111..255 at the game's own
// zoom; its picture spans about 0..320 each way.
constexpr float kZoom = 1.6f;
// The panel: Rogue Galaxy's menu navy, and its border.
constexpr uint32_t kPanelR = 0x14u, kPanelG = 0x1Cu, kPanelB = 0x34u;
constexpr uint32_t kBorderShade = 0x38u;

PS2Runtime::RecompiledFunction g_drawEntry = nullptr;
PS2Runtime::RecompiledFunction g_setUV = nullptr;
PS2Runtime::RecompiledFunction g_setRGBAQ = nullptr;
PS2Runtime::RecompiledFunction g_setTexFilter = nullptr;
PS2Runtime::RecompiledFunction g_iterNext = nullptr;
PS2Runtime::RecompiledFunction g_setWinSize = nullptr;
PS2Runtime::RecompiledFunction g_setAnchor = nullptr;
PS2Runtime::RecompiledFunction g_setXYZf = nullptr;
PS2Runtime::RecompiledFunction g_emitQuadTris = nullptr;
PS2Runtime::RecompiledFunction g_isCellExplored = nullptr;
std::atomic<bool> g_reveal{true};
// The record whose kind was lent the pointer's bit, and the next dot's colour.
uint32_t g_lent = 0u;
int16_t g_lentKind = 0;
uint32_t g_dot[3] = {0x80u, 0x80u, 0x80u};
std::atomic<bool> g_enabled{true};

// The game thread's: the corner map is being drawn now; its composite's texture middle
// (the first strip's corners, then the rest about it), and the window's alpha.
bool g_active = false;
int g_uvCalls = 0;
// Each of the composite's 16 corners is its middle plus a fixed offset (the window's half
// size, its inset edge): learnt from one whole frame, so each corner moves by the same
// whole texels as the game's and the zoomed frame never changes size. Rounding every
// corner about the last frame's middle made it wobble a texel as the map scrolled, and
// the corridors' lines flickered (2026-11-07).
constexpr int kCorners = 16;
float g_offsetU[kCorners] = {}, g_offsetV[kCorners] = {};
bool g_learnt = false;
float g_uSeen[kCorners] = {}, g_vSeen[kCorners] = {};
// The frame is shown wider than 4:3 by this much: the window narrows by it to stay square
// on screen.
float g_widen = 1.0f;
uint32_t g_innerAlpha = 0x40u;

bool inComposite(uint32_t ra)
{
    return ra > kCompositeFirst && ra <= kCompositeLast + 8u;
}

void drawEntry(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    uint8_t view = 0xFFu;
    uint32_t mode = 0u;
    const uint32_t minimap = getRegU32(ctx, 4) & 0x1FFFFFFFu;
    if (minimap != 0u && minimap + kView < PS2_RAM_SIZE)
    {
        view = rdram[minimap + kView];
    }
    std::memcpy(&mode, rdram + kGameMode, sizeof(mode));
    g_active = g_enabled.load(std::memory_order_relaxed) && view == 0u && mode == kModeField;
    g_uvCalls = 0;
    if (g_active)
    {
        // Square on screen: on a frame shown wider than 4:3 a frame pixel is wider than
        // tall, so the composite narrows by as much toward its right edge (setXYZf), its
        // margin from the frame's edge as wide on screen as at 4:3.
        g_widen = std::clamp(rg::widescreen::shownAspect() / (4.0f / 3.0f), 1.0f, 2.67f);
    }
    // Left set: the drawing can pause and resume past this call, and the packet hooks
    // act only on this function's own calls.
    g_drawEntry(rdram, ctx, runtime);
}

// a1 and a2 the texel, whole.
void setUV(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_active && inComposite(getRegU32(ctx, 31)) && g_uvCalls < kCorners)
    {
        const int32_t u = int32_t(getRegU32(ctx, 5)), v = int32_t(getRegU32(ctx, 6));
        const int i = g_uvCalls++;
        g_uSeen[i] = float(u);
        g_vSeen[i] = float(v);
        if (i == kCorners - 1)
        {
            // Learnt again whenever the composite's size changes (the map opening, a new
            // window): the offsets of a half-open map put the leader off its middle.
            float u0 = g_uSeen[0], u1 = u0, v0 = g_vSeen[0], v1 = v0;
            for (int k = 1; k < kCorners; ++k)
            {
                u0 = std::min(u0, g_uSeen[k]);
                u1 = std::max(u1, g_uSeen[k]);
                v0 = std::min(v0, g_vSeen[k]);
                v1 = std::max(v1, g_vSeen[k]);
            }
            static float spanU = 0.0f, spanV = 0.0f;
            if (!g_learnt || u1 - u0 != spanU || v1 - v0 != spanV)
            {
                spanU = u1 - u0;
                spanV = v1 - v0;
                for (int k = 0; k < kCorners; ++k)
                {
                    g_offsetU[k] = g_uSeen[k] - 0.5f * (u0 + u1);
                    g_offsetV[k] = g_vSeen[k] - 0.5f * (v0 + v1);
                }
                g_learnt = true;
                static const bool log = std::getenv("RG_MINIMAP_LOG") != nullptr;
                if (log)
                {
                    std::fprintf(stderr, "[minimap] composite %.0f..%.0f by %.0f..%.0f\n", u0, u1, v0, v1);
                }
            }
        }
        if (g_learnt)
        {
            // Out from the middle by the zoom, wider across by the frame's widening: a
            // fixed whole number of texels for each corner.
            const long du = std::lround(g_offsetU[i] * (kZoom - 1.0f));
            const long dv = std::lround(g_offsetV[i] * (kZoom - 1.0f));
            ctx->r[5] = _mm_set_epi64x(0, int64_t(u + du));
            ctx->r[6] = _mm_set_epi64x(0, int64_t(v + dv));
        }
    }
    g_setUV(rdram, ctx, runtime);
}
void isCellExplored(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_isCellExplored(rdram, ctx, runtime);
    if (g_reveal.load(std::memory_order_relaxed))
    {
        setReturnS32(ctx, 1);
    }
}

float narrowed(float x)
{
    const float right = float(kFrameWidth - kRightMargin);
    return float(kFrameWidth) - float(kRightMargin) / g_widen - (right - x) / g_widen;
}

void emitQuadTris(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_active && g_widen > 1.0f && getRegU32(ctx, 31) > kCompositeLast + 8u && getRegU32(ctx, 31) < kDrawEntry + 0x4000u)
    {
        const float x = narrowed(float(int32_t(getRegU32(ctx, 10))));
        ctx->r[10] = _mm_set_epi64x(0, int64_t(int32_t(std::lround(x))));
    }
    g_emitQuadTris(rdram, ctx, runtime);
}

// f12 and f13 the composite's corner on the frame, in pixels.
void setXYZf(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_active && g_widen > 1.0f && inComposite(getRegU32(ctx, 31)))
    {
        ctx->f[12] = narrowed(ctx->f[12]);
    }
    g_setXYZf(rdram, ctx, runtime);
}

// a1..a3 the colour, t0 the alpha.
void setRGBAQ(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_active)
    {
        const uint32_t ra = getRegU32(ctx, 31);
        if (ra == kPeopleColourReturn)
        {
            ctx->r[5] = _mm_set_epi64x(0, g_dot[0]);
            ctx->r[6] = _mm_set_epi64x(0, g_dot[1]);
            ctx->r[7] = _mm_set_epi64x(0, g_dot[2]);
        }
        else if (ra == kClearColourReturn)
        {
            ctx->r[5] = _mm_set_epi64x(0, kPanelR);
            ctx->r[6] = _mm_set_epi64x(0, kPanelG);
            ctx->r[7] = _mm_set_epi64x(0, kPanelB);
            ctx->r[8] = _mm_set_epi64x(0, 0x80);
        }
        else if (inComposite(ra))
        {
            // The inset edge at the window's alpha (0x40 shown in full, less while it
            // fades), the outer one at 0: shown solid, the outer edge dark.
            const uint32_t alpha = getRegU32(ctx, 8) & 0xFFu;
            if (alpha != 0u)
            {
                g_innerAlpha = alpha;
            }
            const uint32_t solid = std::min<uint32_t>(0x80u, g_innerAlpha * 2u);
            const uint32_t shade = alpha != 0u ? 0x80u : kBorderShade;
            ctx->r[5] = _mm_set_epi64x(0, shade);
            ctx->r[6] = _mm_set_epi64x(0, shade);
            ctx->r[7] = _mm_set_epi64x(0, shade);
            ctx->r[8] = _mm_set_epi64x(0, solid);
        }
    }
    g_setRGBAQ(rdram, ctx, runtime);
}

void giveBack(uint8_t *rdram)
{
    if (g_lent != 0u)
    {
        std::memcpy(rdram + g_lent + kPersonKind, &g_lentKind, sizeof(g_lentKind));
        g_lent = 0u;
    }
}

// The orb's colour, as NpcObjDrawIcons picks it (the last bit wins).
bool orbColour(int32_t flags, uint32_t (&rgb)[3])
{
    struct Orb
    {
        int32_t bit;
        uint32_t r, g, b;
    };
    constexpr Orb kOrbs[] = {{0x2, 0xFF, 0x98, 0x30}, {0x4, 0x40, 0xB0, 0xFF}, {0x8, 0x50, 0xF0, 0x60},
                             {0x10, 0xF0, 0x50, 0xF0}};
    bool any = false;
    for (const Orb &orb : kOrbs)
    {
        if (flags & orb.bit)
        {
            rgb[0] = orb.r;
            rgb[1] = orb.g;
            rgb[2] = orb.b;
            any = true;
        }
    }
    return any;
}

void iterNext(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    g_iterNext(rdram, ctx, runtime);
    if (!g_active || ra != kPeopleNextReturn)
    {
        return;
    }
    giveBack(rdram);
    g_dot[0] = g_dot[1] = g_dot[2] = 0x80u;
    const uint32_t person = getRegU32(ctx, 2) & 0x1FFFFFFFu;
    if (person == 0u || person + 0x58u > PS2_RAM_SIZE)
    {
        return;
    }
    int16_t kind = 0;
    int32_t flags = 0;
    std::memcpy(&kind, rdram + person + kPersonKind, sizeof(kind));
    std::memcpy(&flags, rdram + person + kPersonFlags, sizeof(flags));
    if ((flags & 1) && orbColour(flags, g_dot) && !(kind & 6))
    {
        g_lent = person;
        g_lentKind = kind;
        const int16_t lent = static_cast<int16_t>(kind | 2);
        std::memcpy(rdram + person + kPersonKind, &lent, sizeof(lent));
    }
}

// a1 and a2 the window's size.
void setWinSize(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_enabled.load(std::memory_order_relaxed) && int32_t(getRegU32(ctx, 5)) == kNormalWidth &&
        int32_t(getRegU32(ctx, 6)) == kNormalHeight)
    {
        ctx->r[5] = _mm_set_epi64x(0, kSquare);
    }
    g_setWinSize(rdram, ctx, runtime);
}

// a1 and a2 the window's corner, -1 for the game's own.
void setAnchor(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_enabled.load(std::memory_order_relaxed) && int32_t(getRegU32(ctx, 5)) == -1 &&
        int32_t(getRegU32(ctx, 6)) == -1)
    {
        ctx->r[5] = _mm_set_epi64x(0, kFrameWidth - kSquare - kRightMargin);
    }
    g_setAnchor(rdram, ctx, runtime);
}

// a1: 0 nearest, 1 filtered.
void setTexFilter(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_active && getRegU32(ctx, 31) == kCompositeFilterReturn)
    {
        ctx->r[5] = _mm_set_epi64x(0, 1);
    }
    g_setTexFilter(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (const char *value = std::getenv("RG_REVEAL_MAPS"))
    {
        g_reveal.store(*value != '0', std::memory_order_relaxed);
    }
    if (const char *value = std::getenv("RG_MODERN_MINIMAP"))
    {
        g_enabled.store(*value != '0', std::memory_order_relaxed);
    }
    const bool complete = rg::timing::hookFunction(runtime, kDrawEntry, &drawEntry, g_drawEntry) &&
                          rg::timing::hookFunction(runtime, kSetUV, &setUV, g_setUV) &&
                          rg::timing::hookFunction(runtime, kSetRGBAQ, &setRGBAQ, g_setRGBAQ) &&
                          rg::timing::hookFunction(runtime, kSetTexFilter, &setTexFilter, g_setTexFilter) &&
                          rg::timing::hookFunction(runtime, kIterNext, &iterNext, g_iterNext) &&
                          rg::timing::hookFunction(runtime, kSetWinSize, &setWinSize, g_setWinSize) &&
                          rg::timing::hookFunction(runtime, kSetAnchor, &setAnchor, g_setAnchor) &&
                          rg::timing::hookFunction(runtime, kSetXYZf, &setXYZf, g_setXYZf) &&
                          rg::timing::hookFunction(runtime, kEmitQuadTris, &emitQuadTris, g_emitQuadTris) &&
                          rg::timing::hookFunction(runtime, kIsCellExplored, &isCellExplored, g_isCellExplored);
    if (!complete)
    {
        std::fprintf(stderr, "[rg] modern minimap: some hooks are missing, see above\n");
    }
}

void setReveal(bool on)
{
    g_reveal.store(on, std::memory_order_relaxed);
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::squareminimap
