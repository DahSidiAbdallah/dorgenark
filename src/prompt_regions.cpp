#include "prompt_regions.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <set>
#include <string>

#include "button_art.h"
#include "gfx/backends/sdlgpu/sdlgpu_backend.h"

// raylib's stb_image_write, which the runtime links in.
extern "C" int stbi_write_png(const char *filename, int w, int h, int comp, const void *data, int stride_in_bytes);

namespace rg::prompts
{
namespace
{

constexpr uint32_t kGameMode = 0x004B51A0u;
[[maybe_unused]] constexpr uint32_t kModeBattle = 7u;
// Samples come from every screen past the title unless RG_PROMPT_SAMPLE_MODE names one.
constexpr uint32_t kAnyMode = 0xFFFFFFFFu;
constexpr const char *kSampleDirectory = "build/prompt-samples";
constexpr size_t kMostSamples = 800u;
const uint8_t *g_rdram = nullptr;
std::mutex g_sampleMutex;
std::set<std::string> g_sampled;

// A small region drawn in battle, kept once as a picture (alpha doubled, so the GS's
// 0x80 is opaque).
void sample(const dq8::gfx::RegionRequest &request)
{
    static const bool off = [] {
        // Only when asked for (RG_PROMPT_SAMPLES=1): it asks about every region drawn.
        const char *value = std::getenv("RG_PROMPT_SAMPLES");
        return !(value && *value == '1');
    }();
    if (std::getenv("RG_PROMPT_LOG"))
    {
        static int entered = 0;
        if (entered++ < 5)
        {
            std::printf("[prompts] sample entered: off %d memory %d %ux%u\n", off ? 1 : 0, g_rdram ? 1 : 0,
                        request.width, request.height);
        }
    }
    // Up to 512x128: a whole line drawn as one picture ("Press X button" on Exchange
    // Points, about 180 texels wide) goes into wide/, apart from the small ones.
    if (off || !g_rdram || request.width > 512u || request.height > 128u || request.width < 8u ||
        request.height < 8u)
    {
        return;
    }
    const bool wide = request.width > 160u || request.height > 48u;
    uint32_t mode = 0u;
    std::memcpy(&mode, g_rdram + kGameMode, sizeof(mode));
    const uint8_t *pixels = request.full ? request.full : request.rgba;
    static const uint32_t wantedMode = [] {
        const char *value = std::getenv("RG_PROMPT_SAMPLE_MODE");
        return value && *value ? static_cast<uint32_t>(std::atoi(value)) : kAnyMode;
    }();
    static const bool log = std::getenv("RG_PROMPT_LOG") != nullptr;
    if (log)
    {
        static int shown = 0;
        if (shown++ < 10)
        {
            std::printf("[prompts] sample? mode %u wanted %u pixels %d\n", mode, wantedMode, pixels ? 1 : 0);
        }
    }
    if ((wantedMode != kAnyMode && mode != wantedMode) || mode == 0u || !pixels)
    {
        return;
    }
    char name[96];
    std::snprintf(name, sizeof(name), "%016llX_%016llX_%ux%u.png", static_cast<unsigned long long>(request.texels),
                  static_cast<unsigned long long>(request.clut), request.width, request.height);
    {
        std::lock_guard<std::mutex> lock(g_sampleMutex);
        if (g_sampled.size() >= kMostSamples || !g_sampled.insert(name).second)
        {
            return;
        }
        if (g_sampled.size() == 1u)
        {
            std::error_code error;
            std::filesystem::create_directories(std::string(kSampleDirectory) + "/wide", error);
        }
    }
    std::vector<uint8_t> copy(pixels, pixels + size_t(request.width) * request.height * 4u);
    for (size_t index = 3u; index < copy.size(); index += 4u)
    {
        copy[index] = static_cast<uint8_t>(std::min(255u, copy[index] * 2u));
    }
    const std::string path = std::string(kSampleDirectory) + (wide ? "/wide/" : "/") + name;
    if (wide)
    {
        std::printf("[prompts] wide sample %s\n", name);
    }
    stbi_write_png(path.c_str(), int(request.width), int(request.height), 4, copy.data(), int(request.width * 4u));
}

namespace art = rg::buttons::art;

enum class Fit : uint8_t
{
    // The prompt fills the region (a 22x22 face button's).
    Whole,
    // The prompt in the region, a little in from its edge (a big round button's).
    Inset,
    // A word to leave out once the prompt stands beside it ("button" of "START button").
    Blank,
    // A word the prompt takes the place of, at the region's right end.
    RegionEnd,
    // The prompt over a button inside a larger picture (the battle menu's "Help"
    // plate), at the box given, the rest of the picture kept.
    Over,
    // A word the prompt takes the place of, right-aligned to where its letters end
    // ("button", just before the ":Continue" that follows).
    WordEnd,
    // The prompt in place of the picture's top rows (boxSize of them, a plate), the
    // rest below kept (the arrow under a menu's L1 and R1).
    Top,
};

struct Known
{
    uint64_t texels;
    uint64_t clut;
    uint16_t width, height;
    Fit fit;
    int prompt;
    // For Over: the button's box in the region's texels.
    int8_t boxX = 0, boxY = 0, boxSize = 0;
};

// Measured 2026-11-05 at 3x with RG_TEXTURE_DUMP (texels_palette_WxH).
constexpr uint64_t kPausePalette = 0xB1A8978B7A105276ull;
constexpr uint64_t kSequencePalette = 0xCA737A8E4409D931ull;
[[maybe_unused]] constexpr uint64_t kSceneButtonPalette = 0x844F1E0969532C9Dull;
constexpr uint64_t kMenuTabPalette = 0xEAA223ABC2880E9Bull;
constexpr uint64_t kItemAskPalette = 0x4180A642426A5273ull;
constexpr Known kKnown[] = {
    // The pause: "START button :Continue", "[Square] :Go back to title".
    {0xF486ECF83907540Cull, kPausePalette, 22, 22, Fit::Whole, 2},
    // "START" becomes Start's button at the far end of its picture, which reaches
    // nearly to the colon of ":Continue"; "button" goes, here and after the battle's
    // "SKIP:L3", which shares it.
    {0x70918532DAB608A5ull, kPausePalette, 76, 18, Fit::RegionEnd, art::kPromptStart},
    {0xE2CABBFE9D280F78ull, kPausePalette, 76, 18, Fit::Blank, art::kPromptStart},
    // The battle: the partners' suggestions' L1 and L2, "SKIP:L3"'s L3. Measured
    // 2026-11-06 from build/prompt-samples.
    {0xC7998FAD459704C7ull, kPausePalette, 32, 20, Fit::Whole, 4},
    {0xC4059393A5F24059ull, kPausePalette, 32, 14, Fit::Whole, 6},
    {0x82D3963F8F57EF3Bull, kPausePalette, 16, 16, Fit::Whole, art::kPromptL3},
    // A special attack's button sequence: Cross, Circle, Square.
    {0x557492FF22D502FEull, kSequencePalette, 34, 34, Fit::Inset, 0},
    {0x5B1265C5E4BBF4B0ull, kSequencePalette, 34, 34, Fit::Inset, 1},
    {0xC11CDC5BDD25A49Cull, kSequencePalette, 34, 34, Fit::Inset, 2},
    // An ability's cut-in, "Triangle :Skip".
    {0x7B29A044332F48BAull, kPausePalette, 22, 22, Fit::Whole, 3},
    // The battle menu's "Triangle Help" plate.
    {0xBF3ED7673A16D010ull, kPausePalette, 102, 30, Fit::Over, 3, 4, 3, 22},
    // The item pages' tabs: Item Storage's L2 and R2 (cleared: menu_equip.cpp writes them there
    // as the other hints are), and the L1 and R1 (an arrow under
    // each) of the page that asks for an item. From build/prompt-samples, 2026-11-11.
    {0xA9B05AE3D88ABB4Full, kMenuTabPalette, 32, 20, Fit::Blank, 6},
    {0x5D0F9F105A73C16Full, kMenuTabPalette, 32, 20, Fit::Blank, 7},
    {0x4EBE2397D7BFD525ull, kItemAskPalette, 32, 28, Fit::Top, 4, 0, 0, 20},
    {0x0285CD2C546B21A2ull, kItemAskPalette, 32, 28, Fit::Top, 5, 0, 0, 20},
};

std::atomic<bool> g_answered{false};

const Known *find(const dq8::gfx::RegionRequest &request)
{
    for (const Known &known : kKnown)
    {
        if (known.texels == request.texels && known.clut == request.clut && known.width == request.width &&
            known.height == request.height)
        {
            return &known;
        }
    }
    return nullptr;
}

// The minimap's icon sheet ("minimap_icon", 64x64): its chest, a yellow dot 8x8 at
// 0x34,0, and its people, an "S" 14x14 at 0,0x32 (MinimapDrawEntry's passes), drawn as
// what they stand for; its transporters (rings 18x18 at 0,0 lit and 0x12,0 not yet) and its
// ways out (a diamond 16x16 at 0x24,0), the objective's star (0,0x12 on its floor,
// 0,0x22 off it), insect cages (0x20,0x12) and a red arrow (0x10,0x12) drawn again at the target's size. Known by their
// place in the sheet. The palette from build/prompt-samples, 2026-11-11.
constexpr uint64_t kMapIconPalette = 0x272F0D1D2FD79C88ull;
std::atomic<bool> g_mapIcons{true};

struct Paint
{
    uint8_t r, g, b, a;
};
constexpr Paint kNone{0, 0, 0, 0}, kInk{0x18, 0x10, 0x08, 0x80};

// A chest: a banded box with a lid and a lock. x and y in 0..1.
Paint chestAt(float x, float y)
{
    const float left = 0.04f, right = 0.96f, top = 0.14f, bottom = 0.92f, edge = 0.11f;
    if (x < left || x > right || y < top || y > bottom)
    {
        return kNone;
    }
    if (x < left + edge || x > right - edge || y < top + edge || y > bottom - edge)
    {
        return kInk;
    }
    if (std::fabs(x - 0.5f) < 0.1f && y > 0.4f && y < 0.66f)
    {
        return {0xFF, 0xF0, 0x90, 0x80};
    }
    if (y > 0.44f && y < 0.54f)
    {
        return kInk;
    }
    return y < 0.44f ? Paint{0xF0, 0xB0, 0x38, 0x80} : Paint{0xC8, 0x78, 0x20, 0x80};
}

// A person: a head over shoulders, light so the marker's own colour shows.
Paint personAt(float x, float y)
{
    const auto head = [](float px, float py, float r) { return std::hypot(px - 0.5f, py - 0.3f) <= r; };
    const auto body = [](float px, float py, float grow) {
        if (py > 0.94f + grow || py < 0.5f - grow)
        {
            return false;
        }
        const float dx = (px - 0.5f) / (0.36f + grow), dy = (py - 0.95f) / (0.43f + grow);
        return dx * dx + dy * dy <= 1.0f;
    };
    if (head(x, y, 0.19f) || body(x, y, 0.0f))
    {
        return {0xF8, 0xF8, 0xF8, 0x80};
    }
    if (head(x, y, 0.27f) || body(x, y, 0.08f))
    {
        return kInk;
    }
    return kNone;
}

// A quarry's circle: the "?" that stands over it, light so the marker's own colour shows.
Paint questionAt(float x, float y)
{
    const auto shape = [](float px, float py, float half) {
        const float dx = px - 0.5f, dy = py - 0.34f;
        // The hook: a ring but for its lower left, then down to the stem.
        const bool hook = std::fabs(std::hypot(dx, dy) - 0.2f) <= half && (dy <= 0.0f || dx >= 0.0f);
        const bool stem = std::fabs(dx) <= half && py >= 0.54f - half && py <= 0.64f + half;
        return hook || stem || std::hypot(dx, py - 0.86f) <= half + 0.01f;
    };
    return shape(x, y, 0.075f) ? Paint{0xF8, 0xF8, 0xF8, 0x80} : shape(x, y, 0.135f) ? kInk : kNone;
}

// A shop: a coin bag, light so the marker's own colour (the game's yellow) shows.
[[maybe_unused]] Paint shopAt(float x, float y)
{
    const auto bag = [](float px, float py, float grow) {
        const float dx = (px - 0.5f) / (0.36f + grow), dy = (py - 0.62f) / (0.32f + grow);
        return dx * dx + dy * dy <= 1.0f;
    };
    const auto neck = [](float px, float py, float grow) {
        return std::fabs(px - 0.5f) <= 0.13f + grow && py >= 0.16f - grow && py <= 0.36f + grow;
    };
    const auto tie = [](float px, float py) { return std::fabs(px - 0.5f) <= 0.2f && std::fabs(py - 0.33f) <= 0.04f; };
    if (tie(x, y))
    {
        return kInk;
    }
    // The coin's mark on the bag.
    if (std::hypot(x - 0.5f, y - 0.64f) <= 0.12f && std::hypot(x - 0.5f, y - 0.64f) >= 0.06f)
    {
        return kInk;
    }
    if (bag(x, y, 0.0f) || neck(x, y, 0.0f))
    {
        return {0xF8, 0xF8, 0xF8, 0x80};
    }
    if (bag(x, y, 0.07f) || neck(x, y, 0.06f))
    {
        return kInk;
    }
    return kNone;
}

// A transporter: a ring of eight segments, as the game's own.
Paint ringAt(float x, float y, Paint colour)
{
    const float dx = x - 0.5f, dy = y - 0.5f;
    const float d = std::hypot(dx, dy);
    if (d > 0.49f || d < 0.17f)
    {
        return kNone;
    }
    if (d > 0.43f || d < 0.23f)
    {
        return kInk;
    }
    const float turn = std::atan2(dy, dx) / 6.2831853f * 8.0f + 8.0f;
    const float part = turn - std::floor(turn);
    return part < 0.16f ? kInk : colour;
}
Paint ringLitAt(float x, float y)
{
    return ringAt(x, y, {0x30, 0xE0, 0xF8, 0x80});
}
Paint ringUnlitAt(float x, float y)
{
    return ringAt(x, y, {0xF8, 0x48, 0x38, 0x80});
}

// A way out: a doorway, an arch over a dark opening.
Paint doorAt(float x, float y)
{
    const auto arch = [](float px, float py, float half, float top) {
        if (py > 0.94f)
        {
            return false;
        }
        if (py >= top)
        {
            return std::fabs(px - 0.5f) <= half;
        }
        return std::hypot(px - 0.5f, py - top) <= half;
    };
    if (arch(x, y, 0.15f, 0.5f))
    {
        return {0x28, 0x18, 0x10, 0x80};
    }
    if (arch(x, y, 0.28f, 0.46f))
    {
        return {0xF8, 0xA0, 0x28, 0x80};
    }
    if (arch(x, y, 0.36f, 0.44f) && y < 0.98f)
    {
        return kInk;
    }
    return kNone;
}

// Whether (x, y) is inside a polygon of n points.
bool insidePolygon(const float (*points)[2], int n, float x, float y)
{
    bool inside = false;
    for (int i = 0, j = n - 1; i < n; j = i++)
    {
        const float xi = points[i][0], yi = points[i][1], xj = points[j][0], yj = points[j][1];
        if ((yi > y) != (yj > y) && x < (xj - xi) * (y - yi) / (yj - yi) + xi)
        {
            inside = !inside;
        }
    }
    return inside;
}

// The objective's star (16x16 at 0,0x12 and 0,0x22): bold, five points, a dark edge.
bool insideStar(float x, float y, float scale)
{
    float points[10][2];
    for (int i = 0; i < 10; ++i)
    {
        const float radius = (i % 2 == 0 ? 0.46f : 0.21f) * scale;
        const float angle = -1.5707963f + float(i) * 0.62831853f;
        points[i][0] = 0.5f + radius * std::cos(angle);
        points[i][1] = 0.54f + radius * std::sin(angle);
    }
    return insidePolygon(points, 10, x, y);
}
// The star's own colour, from the game's picture: yellow when the objective is on this floor
// (0,0x12), blue when not (0,0x22). Set by mapIcon before it paints.
thread_local Paint g_starColour{0xF8, 0xE0, 0x30, 0x80};
Paint starAt(float x, float y)
{
    if (insideStar(x, y, 0.82f))
    {
        // Its upper half a little lighter, as lit from above.
        const Paint &c = g_starColour;
        const auto light = [](uint8_t v) { return static_cast<uint8_t>(v + (0xFF - v) * 2 / 5); };
        return y < 0.5f ? Paint{light(c.r), light(c.g), light(c.b), 0x80} : Paint{c.r, c.g, c.b, 0x80};
    }
    if (insideStar(x, y, 1.08f))
    {
        return kInk;
    }
    return kNone;
}

// An insect cage (0x20,0x12 18x18): green bars under a domed top, a dark edge.
Paint cageAt(float x, float y)
{
    const Paint green{0x58, 0xF0, 0x60, 0x80}, light{0xB8, 0xFF, 0xA0, 0x80};
    const float left = 0.16f, right = 0.84f, top = 0.34f, bottom = 0.9f;
    const auto dome = [](float px, float py, float grow) {
        const float dx = (px - 0.5f) / (0.34f + grow), dy = (py - 0.36f) / (0.24f + grow);
        return py <= 0.36f && dx * dx + dy * dy <= 1.0f;
    };
    const bool body = x >= left && x <= right && y >= top && y <= bottom;
    const bool ring = std::hypot(x - 0.5f, y - 0.08f) <= 0.07f && std::hypot(x - 0.5f, y - 0.08f) >= 0.02f;
    if (ring)
    {
        return light;
    }
    if (dome(x, y, 0.0f))
    {
        return dome(x, y, -0.09f) ? kInk : light;
    }
    if (body)
    {
        // The base and the rails, and four bars between.
        if (y > bottom - 0.12f || y < top + 0.06f)
        {
            return green;
        }
        const float across = (x - left) / (right - left) * 5.0f;
        return across - std::floor(across) < 0.38f || x > right - 0.08f ? green : kInk;
    }
    if (dome(x, y, 0.08f) || (x >= left - 0.08f && x <= right + 0.08f && y >= top - 0.02f && y <= bottom + 0.08f) ||
        std::hypot(x - 0.5f, y - 0.08f) <= 0.12f)
    {
        return kInk;
    }
    return kNone;
}

// A red arrow (0x10,0x12 16x16), as the game's, bolder, with a dark edge.
bool insideArrow(float x, float y, float grow)
{
    const float head[3][2] = {{0.5f, 0.06f - grow}, {0.92f + grow, 0.56f + grow * 0.5f}, {0.08f - grow, 0.56f + grow * 0.5f}};
    if (insidePolygon(head, 3, x, y))
    {
        return true;
    }
    return std::fabs(x - 0.5f) <= 0.17f + grow && y >= 0.5f && y <= 0.94f + grow;
}
Paint arrowAt(float x, float y)
{
    if (insideArrow(x, y, 0.0f))
    {
        return x < 0.5f ? Paint{0xFF, 0x70, 0x60, 0x80} : Paint{0xE8, 0x28, 0x20, 0x80};
    }
    if (insideArrow(x, y, 0.07f))
    {
        return kInk;
    }
    return kNone;
}

bool mapIcon(const dq8::gfx::RegionRequest &request, std::vector<uint8_t> &rgba)
{
    static const bool off = std::getenv("RG_PLAIN_MAP_ICONS") != nullptr;
    if (off || !g_mapIcons.load(std::memory_order_relaxed) || request.clut != kMapIconPalette)
    {
        return false;
    }
    // RG_MAP_ICON_DUMP: each place in the sheet kept once as a picture, named by its place.
    static const bool dump = std::getenv("RG_MAP_ICON_DUMP") != nullptr;
    if (dump && request.full)
    {
        char name[96];
        std::snprintf(name, sizeof(name), "%s/icon_%02X_%02X_%ux%u.png", kSampleDirectory, request.x, request.y,
                      request.width, request.height);
        std::lock_guard<std::mutex> lock(g_sampleMutex);
        if (g_sampled.insert(name).second)
        {
            std::vector<uint8_t> copy(request.full, request.full + size_t(request.width) * request.height * 4u);
            for (size_t index = 3; index < copy.size(); index += 4)
            {
                copy[index] = static_cast<uint8_t>(std::min(255u, copy[index] * 2u));
            }
            stbi_write_png(name, int(request.width), int(request.height), 4, copy.data(), int(request.width * 4u));
        }
    }
    Paint (*at)(float, float) = nullptr;
    struct Icon
    {
        uint32_t x, y, width, height;
        Paint (*at)(float, float);
    };
    static const Icon kIcons[] = {
        {0x34, 0, 8, 8, &chestAt},      {0x10, 0x32, 14, 14, &personAt}, {0x20, 0x32, 14, 14, &questionAt}, {0, 0, 18, 18, &ringLitAt},
        {0x12, 0, 18, 18, &ringUnlitAt}, {0x24, 0, 16, 16, &doorAt},    {0, 0x22, 16, 16, &starAt},     {0, 0x12, 16, 16, &starAt},
        {0x20, 0x12, 18, 18, &cageAt},   {0x10, 0x12, 16, 16, &arrowAt},
    };
    for (const Icon &icon : kIcons)
    {
        if (request.x == icon.x && request.y == icon.y && request.width == icon.width &&
            request.height == icon.height)
        {
            at = icon.at;
        }
    }
    if (!at)
    {
        return false;
    }
    if (at == &starAt && request.full)
    {
        // The picture's own colour: the average of its solid texels.
        uint32_t sum[3] = {}, count = 0u;
        for (size_t i = 0; i < size_t(request.width) * request.height; ++i)
        {
            const uint8_t *texel = request.full + i * 4u;
            if (texel[3] >= 0x40u)
            {
                sum[0] += texel[0];
                sum[1] += texel[1];
                sum[2] += texel[2];
                ++count;
            }
        }
        if (count != 0u)
        {
            g_starColour = {uint8_t(sum[0] / count), uint8_t(sum[1] / count), uint8_t(sum[2] / count), 0x80};
        }
    }
    const uint32_t w = request.width * request.scale, h = request.height * request.scale;
    rgba.assign(size_t(w) * h * 4u, 0u);
    for (uint32_t y = 0; y < h; ++y)
    {
        for (uint32_t x = 0; x < w; ++x)
        {
            const Paint paint = at((float(x) + 0.5f) / float(w), (float(y) + 0.5f) / float(h));
            std::memcpy(&rgba[(size_t(y) * w + x) * 4u], &paint, 4u);
        }
    }
    return true;
}

} // namespace

bool wantsPalette(uint64_t clut)
{
    if (clut == kMapIconPalette)
    {
        return true;
    }
    // While samples are still wanted, every region drawn in battle is asked about.
    static const bool off = [] {
        // Only when asked for (RG_PROMPT_SAMPLES=1): it asks about every region drawn.
        const char *value = std::getenv("RG_PROMPT_SAMPLES");
        return !(value && *value == '1');
    }();
    static const uint32_t sampleMode = [] {
        const char *value = std::getenv("RG_PROMPT_SAMPLE_MODE");
        return value && *value ? static_cast<uint32_t>(std::atoi(value)) : kAnyMode;
    }();
    if (!off && g_rdram)
    {
        uint32_t mode = 0u;
        std::memcpy(&mode, g_rdram + kGameMode, sizeof(mode));
        std::lock_guard<std::mutex> lock(g_sampleMutex);
        if ((sampleMode == kAnyMode || mode == sampleMode) && mode != 0u && g_sampled.size() < kMostSamples)
        {
            return true;
        }
    }
    for (const Known &known : kKnown)
    {
        if (known.clut == clut)
        {
            return true;
        }
    }
    return false;
}

int regionLookup(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height,
                 std::vector<uint8_t> &rgba)
{
    static const bool log = std::getenv("RG_PROMPT_LOG") != nullptr;
    if (log)
    {
        // Each region once, with its palette.
        static std::mutex mutex;
        static std::set<std::pair<uint64_t, uint64_t>> asked;
        std::lock_guard<std::mutex> lock(mutex);
        if (asked.size() < 4000u && asked.insert({request.texels, request.clut}).second)
        {
            std::printf("[prompts] asked %016llX_%016llX %ux%u whole %d border %d shadow %d scale %u\n",
                        static_cast<unsigned long long>(request.texels), static_cast<unsigned long long>(request.clut),
                        request.width, request.height, request.whole ? 1 : 0, request.border ? 1 : 0,
                        request.shadow ? 1 : 0, request.scale);
        }
    }
    if (request.whole || request.border || request.shadow || request.scale < 2u)
    {
        return dq8::gfx::kRegionNone;
    }
    if (mapIcon(request, rgba))
    {
        width = request.width * request.scale;
        height = request.height * request.scale;
        return dq8::gfx::kRegionReady;
    }
    const Known *known = find(request);
    if (!known)
    {
        sample(request);
    }
    if (known)
    {
        // Asked about, drawn or not: a later change of look must let the answer go.
        g_answered.store(true, std::memory_order_relaxed);
    }
    if (!known || !art::promptDrawn(known->prompt))
    {
        return dq8::gfx::kRegionNone;
    }
    const uint32_t scale = request.scale;
    const uint32_t w = request.width, h = request.height;
    bool drawn = false;
    switch (known->fit)
    {
    case Fit::Whole:
        drawn = art::drawPrompt(known->prompt, w, h, 0.0f, 0.0f, float(w), float(h), scale, rgba);
        break;
    case Fit::Inset: {
        const float margin = float(w) / 8.0f;
        drawn = art::drawPrompt(known->prompt, w, h, margin, margin, float(w) - 2.0f * margin,
                                float(h) - 2.0f * margin, scale, rgba);
        break;
    }
    case Fit::RegionEnd: {
        const float boxHeight = float(h) - 1.0f;
        const float boxWidth = std::min(float(w), art::promptWidth(known->prompt, boxHeight));
        drawn = art::drawPrompt(known->prompt, w, h, float(w) - 1.0f - boxWidth, 0.5f, boxWidth, boxHeight, scale,
                                rgba);
        break;
    }
    case Fit::Over: {
        const uint8_t *pixels = request.full ? request.full : request.rgba;
        std::vector<uint8_t> button;
        if (!pixels || !art::drawPrompt(known->prompt, w, h, float(known->boxX), float(known->boxY),
                                        float(known->boxSize), float(known->boxSize), scale, button))
        {
            break;
        }
        // The picture as it is, larger by whole texels, the button laid over it.
        rgba.assign(size_t(w) * scale * h * scale * 4u, 0u);
        for (uint32_t y = 0; y < h * scale; ++y)
        {
            for (uint32_t x = 0; x < w * scale; ++x)
            {
                uint8_t *out = &rgba[(size_t(y) * w * scale + x) * 4u];
                const uint8_t *in = &pixels[(size_t(y / scale) * w + x / scale) * 4u];
                const uint8_t *top = &button[(size_t(y) * w * scale + x) * 4u];
                const float a = std::min(float(top[3]) / 128.0f, 1.0f);
                for (int k = 0; k < 3; ++k)
                {
                    out[k] = uint8_t(float(top[k]) * a + float(in[k]) * (1.0f - a) + 0.5f);
                }
                out[3] = uint8_t(std::max(float(in[3]), float(top[3])));
            }
        }
        drawn = true;
        break;
    }
    case Fit::Top: {
        const uint8_t *pixels = request.full ? request.full : request.rgba;
        const uint32_t rows = uint32_t(known->boxSize);
        std::vector<uint8_t> button;
        if (!pixels || rows == 0u || rows > h ||
            !art::drawPrompt(known->prompt, w, h, 0.0f, 0.0f, float(w), float(rows), scale, button))
        {
            break;
        }
        rgba.assign(size_t(w) * scale * h * scale * 4u, 0u);
        for (uint32_t y = 0; y < h * scale; ++y)
        {
            for (uint32_t x = 0; x < w * scale; ++x)
            {
                uint8_t *out = &rgba[(size_t(y) * w * scale + x) * 4u];
                const uint8_t *in = y / scale < rows ? &button[(size_t(y) * w * scale + x) * 4u]
                                                     : &pixels[(size_t(y / scale) * w + x / scale) * 4u];
                std::memcpy(out, in, 4u);
            }
        }
        drawn = true;
        break;
    }
    case Fit::Blank:
        rgba.assign(size_t(w) * scale * h * scale * 4u, 0u);
        drawn = true;
        break;
    case Fit::WordEnd: {
        // Where the word's letters end.
        const uint8_t *pixels = request.full ? request.full : request.rgba;
        uint32_t right = w;
        if (pixels)
        {
            right = 0u;
            for (uint32_t y = 0; y < h; ++y)
            {
                for (uint32_t x = 0; x < w; ++x)
                {
                    if (pixels[(size_t(y) * w + x) * 4u + 3u] != 0u)
                    {
                        right = std::max(right, x + 1u);
                    }
                }
            }
            if (right == 0u)
            {
                right = w;
            }
        }
        const float boxHeight = float(h) - 1.0f;
        const float boxWidth = std::min(float(right), art::promptWidth(known->prompt, boxHeight));
        drawn = art::drawPrompt(known->prompt, w, h, float(right) - boxWidth, 0.5f, boxWidth, boxHeight, scale,
                                rgba);
        break;
    }
    }
    if (!drawn)
    {
        return dq8::gfx::kRegionNone;
    }
    if (log)
    {
        std::printf("[prompts] %016llX %ux%u drawn as prompt %d\n", static_cast<unsigned long long>(request.texels),
                    w, h, known->prompt);
    }
    g_answered.store(true, std::memory_order_relaxed);
    width = w * scale;
    height = h * scale;
    return dq8::gfx::kRegionReady;
}

int buttonLookup(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height,
                 std::vector<uint8_t> &rgba)
{
    return find(request) ? regionLookup(request, width, height, rgba) : dq8::gfx::kRegionNone;
}

void setMemory(const uint8_t *rdram)
{
    g_rdram = rdram;
}

void update(dq8::gfx::SdlGpuBackend &backend)
{
    static uint32_t seen = art::promptLooksVersion();
    const uint32_t now = art::promptLooksVersion();
    // The game's own picture of the buttons takes the new labels a frame or two later: what was
    // enlarged in between had the old texels and the new label, and stayed under the old ones
    // (a menu's Triangle came back as the field's Enter). So once more when that has settled.
    constexpr int kSettleFrames = 12;
    static int settle = 0;
    if (now == seen)
    {
        if (settle > 0 && --settle == 0)
        {
            backend.invalidateRegionReplacements();
        }
        return;
    }
    seen = now;
    settle = kSettleFrames;
    // Only what was drawn needs drawing again; the larger art of everything else goes
    // with it, so not for nothing.
    const bool drawn = art::takePromptDrawn();
    if (g_answered.exchange(false, std::memory_order_relaxed) || drawn)
    {
        backend.invalidateRegionReplacements();
    }
}

void setMapIcons(bool on)
{
    g_mapIcons.store(on, std::memory_order_relaxed);
}

} // namespace rg::prompts
