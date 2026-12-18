#include "widescreen.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "loading_screen.h"
#include "overlay/overlay_manager.h"
#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::widescreen
{
namespace
{

constexpr uint32_t kGetAspectMode = 0x001C6AA0u;
constexpr uint32_t kIsWidescreen = 0x001C6AB0u;
constexpr uint32_t kViewSetAspect = 0x00142F50u;
constexpr uint32_t kViewSetPerspective = 0x001564A0u;
constexpr uint32_t kGsPktSetXyzPixel = 0x0013F110u;
// LetterboxDraw(fade): an event's black bars above and below the scene, the
// scene's picture moved down between them. Wide, the bars are not drawn: the
// scene fills the frame, as in the PCSX2 patch, and the text stays where the
// fade put it (LetterboxFadeStep still runs), over the scene's bottom.
constexpr uint32_t kLetterboxDraw = 0x00277FF0u;
constexpr uint32_t kSpriteAnchorBlAlpha = 0x00383810u;

// The wide mode's camera: ViewSetAspect(ctx, f12 9/16) from
// SceneCameraApplyAspect (0x1C6A58), whatever the picture's shape.
constexpr uint32_t kCameraAspectReturn = 0x001C6A60u;
constexpr float kWideAspect = 0.5625f;
// ViewSetPerspective(view, f12 fov, f13 aspect, ...) from CompassHudRender
// (lui v0,0x3f40 at 0x37112C) and DrawModelWithCamera (0x28C070, the
// insect menus' previews).
constexpr uint32_t kCompassPerspectiveReturn = 0x0037114Cu;
constexpr uint32_t kModelPerspectiveReturn = 0x0028C0A0u;
constexpr float kStandardAspect = 0.75f;

// MovieDrawFrame's picture, centred in the 512x448 frame:
// GsPktSetXYZPixel(packet, x, y, z) for its top left (x = offset + s5,
// y = offset + s6, the bars beside and above it) and its bottom right
// (x + s1 - 1, y + s0 - 1, s1 x s0 its size).
constexpr uint32_t kMovieTopLeftReturn = 0x001D5A80u;
constexpr uint32_t kMovieBottomRightReturn = 0x001D5ADCu;
[[maybe_unused]] constexpr int kLeftRegister = 21;
[[maybe_unused]] constexpr int kTopRegister = 22;
constexpr int kWidthRegister = 17;
constexpr int kHeightRegister = 16;
constexpr int32_t kFrameWidth = 0x200;
constexpr int32_t kFrameHeight = 0x1C0;

// AttackChainDraw (0x380660, the Burning Strike's presses) ends the damage's
// number at x 96 and starts the word "Damage" there. In the wide mode it
// starts the word at 96 * 3/4 and leaves the number, so the two overlap
// ("D0mage"); the hits' count and word move together. The word goes back to
// 96, GsDrawSpriteAnchorBLAlpha's x (f12), as at 4:3: each hit's digits fly
// to 96 too, and a number of five digits stays clear of the edge.
constexpr uint32_t kDamageWordReturn = 0x00381A6Cu;
constexpr float kDamageWordX = 96.0f;

// The patch's fifth word, an event's letterbox left open (0x2611D4), is not
// taken: the letterbox's fade also places the text over the scene
// (LetterboxFadeStep moves the map captions by it), and without it an
// event's messages ran off the bottom and the bar's edge stayed drawn at
// the top (2026-10-21).

PS2Runtime::RecompiledFunction g_getAspectMode = nullptr;
PS2Runtime::RecompiledFunction g_isWidescreen = nullptr;
PS2Runtime::RecompiledFunction g_viewSetAspect = nullptr;
PS2Runtime::RecompiledFunction g_viewSetPerspective = nullptr;
PS2Runtime::RecompiledFunction g_gsPktSetXyzPixel = nullptr;
PS2Runtime::RecompiledFunction g_letterboxDraw = nullptr;
PS2Runtime::RecompiledFunction g_spriteAnchorBlAlpha = nullptr;
std::atomic<bool> g_enabled{false};
// Full-screen menus at 4:3 (the menu's `menus_standard`): their 2D art is drawn for 4:3.
std::atomic<bool> g_menusStandard{true};
const uint8_t *g_rdram = nullptr;
// When a movie's picture was last placed (its two corners' calls).
std::atomic<std::chrono::steady_clock::rep> g_movieAt{0};
// GetGameMode's word, and the modes that are a full-screen menu: the main menu (17), the
// transporter's (20: save, teleport, item storage).
constexpr uint32_t kGameMode = 0x004B51A0u;
constexpr uint32_t kMenuModes[] = {17u, 20u};
bool g_logModes = false;

bool menuShown()
{
    if (g_rdram == nullptr)
    {
        return false;
    }
    uint32_t mode = 0u;
    std::memcpy(&mode, g_rdram + kGameMode, sizeof(mode));
    if (g_logModes)
    {
        static std::atomic<uint32_t> last{0xFFFFFFFFu};
        if (last.exchange(mode, std::memory_order_relaxed) != mode)
        {
            std::printf("[widescreen] game mode %u\n", mode);
        }
    }
    for (const uint32_t menu : kMenuModes)
    {
        if (mode == menu)
        {
            return true;
        }
    }
    return false;
}
// The picture's width over its height, from the presenting thread.
std::atomic<float> g_aspect{16.0f / 9.0f};
// Wider than 4:3, past the rounding of a window's shape (shownWide).
constexpr float kShownWide = 4.0f / 3.0f + 0.01f;

// What the game's views take for the shape: its height over its width.
float projection()
{
    return 1.0f / g_aspect.load(std::memory_order_relaxed);
}

int32_t argument(const R5900Context *ctx, int reg)
{
    return static_cast<int32_t>(getRegU32(ctx, reg));
}

void setArgument(R5900Context *ctx, int reg, int32_t value)
{
    ctx->r[reg] = _mm_set_epi64x(0, static_cast<int64_t>(value));
}

struct Box
{
    int32_t left, top, width, height;
};

// A movie's place in the frame shown wide: the largest box of the shape it
// had on a 4:3 screen. Movies made for 16:9 come 512x336, between bars on
// the 4:3 screen, and fill a 16:9 frame; the 4:3 ones (512x448, as the
// title overlay's are) keep bars at their sides.
Box widePicture(int32_t width, int32_t height)
{
    const double kWide = g_aspect.load(std::memory_order_relaxed);
    const double shape = (4.0 / 3.0) * (double(width) / kFrameWidth) / (double(height) / kFrameHeight);
    int32_t w = kFrameWidth;
    int32_t h = kFrameHeight;
    if (shape >= kWide)
    {
        h = static_cast<int32_t>(std::lround(kFrameHeight * kWide / shape));
    }
    else
    {
        w = static_cast<int32_t>(std::lround(kFrameWidth * shape / kWide));
    }
    return {(kFrameWidth - w) / 2, (kFrameHeight - h) / 2, w, h};
}

void getAspectMode(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_getAspectMode(rdram, ctx, runtime);
    if (wide())
    {
        setReturnS32(ctx, 1);
    }
}

void isWidescreen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_isWidescreen(rdram, ctx, runtime);
    if (wide())
    {
        setReturnS32(ctx, 1);
    }
}

void viewSetAspect(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (getRegU32(ctx, 31) == kCameraAspectReturn && ctx->f[12] == kWideAspect && wide())
    {
        ctx->f[12] = projection();
    }
    g_viewSetAspect(rdram, ctx, runtime);
}

void viewSetPerspective(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    if (wide() && (ra == kCompassPerspectiveReturn || ra == kModelPerspectiveReturn) &&
        ctx->f[13] == kStandardAspect)
    {
        ctx->f[13] = projection();
    }
    g_viewSetPerspective(rdram, ctx, runtime);
}

void gsPktSetXyzPixel(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    const int32_t width = argument(ctx, kWidthRegister);
    const int32_t height = argument(ctx, kHeightRegister);
    if (ra == kMovieTopLeftReturn || ra == kMovieBottomRightReturn)
        g_movieAt.store(std::chrono::steady_clock::now().time_since_epoch().count(), std::memory_order_relaxed);
    if ((ra == kMovieTopLeftReturn || ra == kMovieBottomRightReturn) && wide() && width > 0 && height > 0)
    {
        const bool bottomRight = ra == kMovieBottomRightReturn;
        const Box box = widePicture(width, height);
        // What is left of x and y is the movie's own shift (MovieDrawFrame's
        // +0x17970/+0x17974): on a 4:3 screen it lifted the picture to leave
        // its subtitles a band below. Wide, the picture fills the frame and
        // the shift only cut its top and left a black strip under it
        // (2026-11-07): it is left out.
        setArgument(ctx, 5, box.left + (bottomRight ? box.width - 1 : 0));
        setArgument(ctx, 6, box.top + (bottomRight ? box.height - 1 : 0));
    }
    g_gsPktSetXyzPixel(rdram, ctx, runtime);
}

void letterboxDraw(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (wide() && std::getenv("RG_EVENT_BARS") == nullptr)
    {
        // Skipped: straight back to the caller (without this the dispatcher
        // ran the hook again at the same pc, and the game hung, 2026-11-07).
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    g_letterboxDraw(rdram, ctx, runtime);
}

void spriteAnchorBlAlpha(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (getRegU32(ctx, 31) == kDamageWordReturn)
    {
        ctx->f[12] = kDamageWordX;
    }
    g_spriteAnchorBlAlpha(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_rdram = runtime.memory().getRDRAM();
    g_logModes = std::getenv("RG_MODE_LOG") != nullptr;
    const char *wide = std::getenv("RG_WIDESCREEN");
    if (wide && *wide && *wide != '0')
    {
        setEnabled(true);
    }
    const bool complete =
        rg::timing::hookFunction(runtime, kGetAspectMode, &getAspectMode, g_getAspectMode) &&
        rg::timing::hookFunction(runtime, kIsWidescreen, &isWidescreen, g_isWidescreen) &&
        rg::timing::hookFunction(runtime, kViewSetAspect, &viewSetAspect, g_viewSetAspect) &&
        rg::timing::hookFunction(runtime, kViewSetPerspective, &viewSetPerspective, g_viewSetPerspective) &&
        rg::timing::hookFunction(runtime, kGsPktSetXyzPixel, &gsPktSetXyzPixel, g_gsPktSetXyzPixel) &&
        rg::timing::hookFunction(runtime, kLetterboxDraw, &letterboxDraw, g_letterboxDraw) &&
        rg::timing::hookFunction(runtime, kSpriteAnchorBlAlpha, &spriteAnchorBlAlpha, g_spriteAnchorBlAlpha);
    if (!complete)
    {
        std::fprintf(stderr, "[rg] widescreen: some hooks are missing, see above\n");
    }
}

// The screens before the game (the title overlay's: opening, title, load list) and the
// loading screen's recap: drawn for 4:3 alone; shown wide, narrowed like the menus.
bool earlyScreen()
{
    // Not while a movie plays: its picture is drawn whole, the movies' own way.
    const auto movie = std::chrono::steady_clock::time_point(
        std::chrono::steady_clock::duration(g_movieAt.load(std::memory_order_relaxed)));
    if (std::chrono::steady_clock::now() - movie < std::chrono::milliseconds(300))
        return false;
    return rg::loading::active() || std::strcmp(rg::overlay::residentName(), "title") == 0;
}

bool frameWide()
{
    // The screens before the game stretched wide, as PCSX2's widescreen patch shows
    // them, the title's moving background and the opening movie too (Dah, 2026-11-19).
    const bool early = rg::loading::active() || std::strcmp(rg::overlay::residentName(), "title") == 0;
    return wide() || (g_enabled.load(std::memory_order_relaxed) && !g_menusStandard.load(std::memory_order_relaxed) &&
                      early && g_aspect.load(std::memory_order_relaxed) > 4.0f / 3.0f + 0.01f);
}

bool wide()
{
    return g_enabled.load(std::memory_order_relaxed) && !rg::loading::active() &&
           std::strcmp(rg::overlay::residentName(), "title") != 0 &&
           !(g_menusStandard.load(std::memory_order_relaxed) && menuShown());
}

bool earlyScreen();

float menuSqueeze()
{
    // Off: see graphics.cpp (the narrowing damaged the 2D). RG_MENU_SQUEEZE=1 for work on it.
    static const bool squeeze = std::getenv("RG_MENU_SQUEEZE") != nullptr;
    if (!squeeze)
        return 0.0f;
    static const bool log = std::getenv("DQ8_GFX_SQUEEZE_LOG") != nullptr;
    if (log)
    {
        static auto last = std::chrono::steady_clock::time_point{};
        const auto now = std::chrono::steady_clock::now();
        if (now - last > std::chrono::seconds(2))
        {
            last = now;
            std::fprintf(stderr, "[squeeze] enabled %d standard %d menu %d aspect %.3f\n",
                         g_enabled.load() ? 1 : 0, g_menusStandard.load() ? 1 : 0, menuShown() ? 1 : 0,
                         g_aspect.load());
        }
    }
    if (!g_enabled.load(std::memory_order_relaxed) || g_menusStandard.load(std::memory_order_relaxed) ||
        !(menuShown() || earlyScreen()))
        return 0.0f;
    const float aspect = g_aspect.load(std::memory_order_relaxed);
    return aspect > 4.0f / 3.0f + 0.01f ? (4.0f / 3.0f) / aspect : 0.0f;
}

bool menuStandardNow()
{
    return g_enabled.load(std::memory_order_relaxed) && g_menusStandard.load(std::memory_order_relaxed) &&
           menuShown();
}

void setMenusStandard(bool standard)
{
    g_menusStandard.store(standard, std::memory_order_relaxed);
}

bool shownWide()
{
    return g_aspect.load(std::memory_order_relaxed) > kShownWide;
}

void setEnabled(bool enable)
{
    g_enabled.store(enable, std::memory_order_relaxed);
}

float shownAspect()
{
    return wide() ? g_aspect.load(std::memory_order_relaxed) : 4.0f / 3.0f;
}

void setAspect(float aspect)
{
    // RG_TEST_ASPECT=1.778 (tests): a hidden window keeps a 4:3 shape.
    static const float forced = [] {
        const char *value = std::getenv("RG_TEST_ASPECT");
        return value ? static_cast<float>(std::atof(value)) : 0.0f;
    }();
    if (forced > 0.0f)
        aspect = forced;
    g_aspect.store(std::clamp(aspect, 4.0f / 3.0f, 32.0f / 9.0f), std::memory_order_relaxed);
}

} // namespace rg::widescreen
