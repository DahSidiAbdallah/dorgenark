#include "button_glyphs.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "button_art.h"
#include "button_glyphs_logic.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "runtime/ps2_memory.h"
#include "scene_timing.h"

namespace rg::buttons
{
namespace
{

// GaijiLoadImage(archive) copies the picture to 0x4C3180 afresh (at boot
// and with every map's resources; the texture registered stays in use while
// a loading screen shows), and GaijiGetTex answers its texture for each
// special character drawn, which the game sends from that memory.
constexpr uint32_t kGaijiLoadImage = 0x002705A0u;
constexpr uint32_t kGaijiGetTex = 0x00270510u;
constexpr uint32_t kGaijiImage = 0x004C3180u;
constexpr uint32_t kGaijiImageSize = 0x10800u;
// gaiji2.img: an IM3 archive holding one TIM2 picture, its header at +0x60,
// 256x256 8-bit indexed (stored in the GS's PSMT8 order), its 256-colour
// CLUT (CSM1 order) after the pixels.
constexpr uint32_t kTim2 = 0x50u;
constexpr int kWidth = 256;
constexpr int kHeight = 256;
constexpr uint32_t kClutBytes = 256u * 4u;

// The buttons' corner of the picture: L2, L1, R1, R2 along the top, the
// face buttons below.
constexpr int kRegionWidth = 128;
constexpr int kRegionHeight = 42;
using art::Bitmap;
using art::Cell;
using art::kCells;
using art::kFaceSize;
using art::kPlateHeight;
using art::kPlateWidth;
using art::Rgb;
// The templates: the cross's circle and L1's plate, emptied.
constexpr Cell kCircle = kCells[0];
constexpr Cell kPlate = kCells[4];

// The loading screen's "Press X" (LoadingScreenFrame, 0x3435D0) is a
// picture of its own, Loading_01 of rc/loading2_?.img, which
// LoadingScreenLoadImages reads into its arena (0x4E8970, its size after)
// and registers with NameTableRegisterImArchive(table, archive, ...), the
// call returning to 0x344774, which sends its CLUT then: an IM3 archive, its
// count at +0x8 and 0x40-byte entries from +0x10, each a name of 0x20 bytes
// then its TIM2's offset at +0x24. Loading_01 is 128x64, 8-bit; the cross's
// circle, 20x20 at (81, 42), is redrawn before that call as the face buttons
// are, its centre a pixel nearer.
constexpr uint32_t kNameTableRegisterImArchive = 0x001594D0u;
// NameTableRegisterImArchiveFwd, for the effects' and the model configs' callers, ends in a
// `j` to it past the function table (as rg::artfix has it), the archive in a1 as well: a
// picture registered that way is only seen by hooking it too.
constexpr uint32_t kNameTableRegisterImArchiveFwd = 0x001594C0u;
constexpr uint32_t kLoadingArchiveReturn = 0x00344774u;
constexpr uint32_t kLoadingArena = 0x004E8970u;
constexpr char kLoadingPicture[] = "Loading_01";
constexpr int kLoadingWidth = 128;
constexpr int kLoadingHeight = 64;
// FNV-1a of the cross's 400 indices as loaded, row by row: drawn over only
// when it is that one.
constexpr uint64_t kLoadingCrossHash = 0x7B28227F944320B0ull;
// The transporter's Exchange Points draws "Press X button" from pictures of their
// own, registered with NameTableRegisterImArchive like Loading_01: tp_rslt_1 (256x64,
// the whole line) and tp_rslt_0 (256x256, a sheet with the same cross among the
// screen's icons). Their cross is the loading screen's 20x20 circle (its corner
// measured from the user's pictures of them, 2026-12-13). Its indices were never
// hashed, so a cross is redrawn only when its centre is the cross's blue and its
// circle grey (crossLooksRight).
struct CrossPicture
{
    const char *name;
    int width, height;
    int crossX, crossY;
};
constexpr CrossPicture kCrossPictures[] = {
    {"tp_rslt_1", 256, 64, 104, 6},
    {"tp_rslt_0", 256, 256, 1, 85},
};
// The end of the PS2's 32 MB: no archive reaches past it.
constexpr uint32_t kRdramEnd = 0x02000000u;
// What the larger versions take (crossArt), for the renderer's thread and
// sharp_letters.cpp's: a palette for each picture, 0 while it is not redrawn.
constexpr size_t kCrossArts = 1u + std::size(kCrossPictures); // Loading_01, then those
std::atomic<uint64_t> g_crossPalettes[kCrossArts] = {};
std::mutex g_crossMutex;
CrossArt g_crossArts[kCrossArts];

// Special characters added: tags the text can write, each a code past the game's last
// (0xFD47) with the metrics of a face button's at its cell in the empty part of the
// picture (art::kExtraCells). TextGaijiTagFind (0x26F060) finds a tag's entry ({char *tag,
// int16 length, uint16 code}); FontFindGaijiMetric (0x26F8C0, a1 the code) its metrics
// ({uint16 code, int16 u, v, width, then two more halfwords as a face button's}), whose
// table (0x44E680, 12 bytes an entry) has Triangle's (0xFD07) to copy.
constexpr uint32_t kTagFind = 0x0026F060u;
constexpr uint32_t kFindMetric = 0x0026F8C0u;
constexpr uint32_t kMetricTable = 0x0044E680u;
constexpr uint16_t kTriangleCode = 0xFD07u;
constexpr uint32_t kMetricBytes = 12u;
constexpr const char *kExtraTags[] = {"[sel]", "[r3]", "[rs]", "[l3]", "[tri]",
                                       "[lk1]", "[lk2]", "[lk3]", "[lk4]"};
constexpr uint16_t kExtraFirstCode = 0xFD48u;
constexpr size_t kExtraCount = std::size(kExtraTags);
// In the game's memory: the tag entries (8 bytes each), the metrics, the tags' text.
uint32_t g_extraEntries = 0u;
uint32_t g_extraMetrics = 0u;
PS2Runtime::RecompiledFunction g_tagFind = nullptr;
PS2Runtime::RecompiledFunction g_findMetric = nullptr;
PS2Runtime::RecompiledFunction g_loadOriginal = nullptr;
PS2Runtime::RecompiledFunction g_getTexOriginal = nullptr;
PS2Runtime::RecompiledFunction g_registerArchiveOriginal = nullptr;
PS2Runtime::RecompiledFunction g_registerArchiveFwdOriginal = nullptr;
const char *g_dumpPath = nullptr;

// Packed Glyphs, four bits a button: what the presenting thread wants, and
// what the picture has (the game's thread).
std::atomic<uint32_t> g_wanted{0u};
// RG_BUTTONS set what is drawn: the menu's choice does not change it.
bool g_forced = false;
uint32_t g_applied = 0u;
// Which keys the picture shows, by how many times they have changed.
std::atomic<uint32_t> g_labelsChanged{0u};
uint32_t g_labelsApplied = 0u;
bool g_loaded = false;
// The buttons' corner as loaded, unswizzled.
std::vector<uint8_t> g_original;

// The looks packed, the picture's pixel order and the CLUT's: button_glyphs_logic.h.
using logic::pack;
using logic::glyphAt;

using logic::swizzled;
static_assert(kWidth == 256, "swizzled()'s width");
using logic::clutEntry;

struct Picture
{
    uint8_t *pixels = nullptr;
    uint8_t *clut = nullptr;
    // The CLUT's order (the TIM2's CLUT type): CSM1 unless its bit 0x80 says CSM2.
    bool csm1 = true;
    // The pixels row by row, not in the GS's order (Exchange Points' pictures, if found so).
    bool linear = false;
    int width = 0, height = 0;
};

// The 8-bit TIM2 picture at `tim2`, 256 colours, if it is `width` by
// `height` (any size for 0 by 0) and lies within `limit` bytes.
bool tim2Picture(uint8_t *rdram, uint32_t tim2, int width, int height, uint32_t limit, Picture &out)
{
    uint8_t *image = getMemPtr(rdram, tim2);
    if (!image || limit < 0x40u || std::memcmp(image, "TIM2", 4) != 0)
    {
        return false;
    }
    const uint8_t *header = image + 0x10;
    uint32_t clutBytes = 0u, pixelBytes = 0u;
    uint16_t headerBytes = 0u, colours = 0u, w = 0u, h = 0u;
    std::memcpy(&clutBytes, header + 0x04, 4);
    std::memcpy(&pixelBytes, header + 0x08, 4);
    std::memcpy(&headerBytes, header + 0x0C, 2);
    std::memcpy(&colours, header + 0x0E, 2);
    std::memcpy(&w, header + 0x14, 2);
    std::memcpy(&h, header + 0x16, 2);
    const uint8_t imageType = header[0x13];
    const uint32_t pixels = 0x10u + headerBytes;
    if (width == 0 && height == 0)
    {
        width = w;
        height = h;
    }
    const uint32_t size = static_cast<uint32_t>(width * height);
    if (clutBytes != kClutBytes || pixelBytes != size || colours != 256u || imageType != 5u || w != width ||
        h != height || pixels + size + kClutBytes > limit)
    {
        return false;
    }
    out.width = width;
    out.height = height;
    out.pixels = image + pixels;
    out.clut = image + pixels + size;
    out.csm1 = logic::clutIsCsm1(header[0x12]);
    return true;
}

// The loaded picture, if it is the one this knows.
bool picture(uint8_t *rdram, Picture &out)
{
    return tim2Picture(rdram, kGaijiImage + kTim2, kWidth, kHeight, kGaijiImageSize - kTim2, out);
}

// The picture's colour nearest to `rgb` among its opaque ones.
uint8_t nearest(const Picture &pic, Rgb rgb)
{
    int best = 0;
    long bestError = -1;
    for (int index = 0; index < 256; ++index)
    {
        const uint8_t *c = pic.clut + clutEntry(index, pic.csm1) * 4;
        if (c[3] < 0x40)
        {
            continue;
        }
        const long dr = c[0] - rgb.r, dg = c[1] - rgb.g, db = c[2] - rgb.b;
        const long error = dr * dr + dg * dg + db * db;
        if (bestError < 0 || error < bestError)
        {
            best = index;
            bestError = error;
        }
    }
    return static_cast<uint8_t>(best);
}

// `rgb` itself, in the last of the picture's colours no pixel of its
// `pixelCount` uses (opaque as `like`), or the nearest when all are in use.
uint8_t exact(const Picture &pic, uint32_t pixelCount, Rgb rgb, uint8_t like)
{
    bool used[256] = {};
    for (uint32_t i = 0; i < pixelCount; ++i)
    {
        used[pic.pixels[i]] = true;
    }
    for (int index = 255; index > 0; --index)
    {
        if (!used[index])
        {
            uint8_t *c = pic.clut + clutEntry(index, pic.csm1) * 4;
            c[0] = rgb.r;
            c[1] = rgb.g;
            c[2] = rgb.b;
            c[3] = pic.clut[clutEntry(like, pic.csm1) * 4 + 3];
            return static_cast<uint8_t>(index);
        }
    }
    return nearest(pic, rgb);
}

// The region, unswizzled, to draw in.
struct Region
{
    uint8_t at[kRegionHeight][kRegionWidth];
};

uint8_t originalAt(int x, int y)
{
    return g_original[static_cast<size_t>(y) * kRegionWidth + x];
}

// The most common index of the template's pixels that `keep` accepts.
template <typename Keep>
uint8_t commonest(const Cell &cell, int width, int height, Keep keep)
{
    std::map<uint8_t, int> counts;
    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            if (keep(x, y))
            {
                ++counts[originalAt(cell.x + x, cell.y + y)];
            }
        }
    }
    uint8_t best = 0u;
    int bestCount = -1;
    for (const auto &[index, count] : counts)
    {
        if (count > bestCount)
        {
            best = index;
            bestCount = count;
        }
    }
    return best;
}

// A letter's cells at (x0, y0) of `at`, with a one-pixel edge around them.
template <int Height, int Width>
void stamp(uint8_t (&at)[Height][Width], const Bitmap &letter, int x0, int y0, uint8_t colour, uint8_t edge)
{
    const int width = letter.width();
    const auto on = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < width && y < letter.count && letter.rows[y][x] == 'X';
    };
    for (int y = -1; y <= letter.count; ++y)
    {
        for (int x = -1; x <= width; ++x)
        {
            const int px = x0 + x, py = y0 + y;
            if (px < 0 || py < 0 || px >= Width || py >= Height)
            {
                continue;
            }
            if (on(x, y))
            {
                at[py][px] = colour;
                continue;
            }
            bool near = false;
            for (int dy = -1; dy <= 1 && !near; ++dy)
            {
                for (int dx = -1; dx <= 1 && !near; ++dx)
                {
                    near = on(x + dx, y + dy);
                }
            }
            if (near)
            {
                at[py][px] = edge;
            }
        }
    }
}

void drawFace(Region &region, const Picture &pic, const Cell &cell, Glyph glyph)
{
    const auto distance = [](int x, int y) { return std::hypot(x - 10.5, y - 10.5); };
    const uint8_t fill = commonest(kCircle, kFaceSize, kFaceSize, [&](int x, int y) {
        const double d = distance(x, y);
        return d > 5.5 && d <= 7.6;
    });
    for (int y = 0; y < kFaceSize; ++y)
    {
        for (int x = 0; x < kFaceSize; ++x)
        {
            region.at[cell.y + y][cell.x + x] =
                distance(x, y) <= 7.6 ? fill : originalAt(kCircle.x + x, kCircle.y + y);
        }
    }
    const Bitmap letter = art::faceLetter(glyph);
    stamp(region.at, letter, cell.x + art::faceLetterX(letter), cell.y + art::kFaceLetterY,
          nearest(pic, art::faceColour(glyph)), nearest(pic, art::kLetterEdge));
}

void drawPlate(Region &region, const Picture &pic, const Cell &cell, Glyph glyph)
{
    const auto onFace = [](int x, int y) {
        return x >= art::kPlateFaceLeft && x <= art::kPlateFaceRight && y >= art::kPlateFaceTop &&
               y <= art::kPlateFaceBottom;
    };
    const uint8_t body = commonest(kPlate, kPlateWidth, kPlateHeight, onFace);
    const uint8_t shade = nearest(pic, art::kPlateShade);
    for (int y = 0; y < kPlateHeight; ++y)
    {
        for (int x = 0; x < kPlateWidth; ++x)
        {
            uint8_t index = originalAt(kPlate.x + x, kPlate.y + y);
            if (onFace(x, y))
            {
                index = body;
            }
            else if (x >= art::kPlateFaceLeft && x <= art::kPlateFaceRight && y == art::kPlateFaceBottom + 1)
            {
                index = shade;
            }
            region.at[cell.y + y][cell.x + x] = index;
        }
    }
    const uint8_t white = nearest(pic, art::kPlateWhite), edge = nearest(pic, art::kPlateEdge);
    for (const bool second : {false, true})
    {
        stamp(region.at, art::plateLetter(glyph, second), cell.x + art::plateLetterX(glyph, second),
              cell.y + art::kPlateLetterY, white, edge);
    }
}

// A key in a button's cell, drawn as the larger version is (button_art.h).
void drawKey(Region &region, const Picture &pic, const Cell &cell, const char *label)
{
    const int width = cell.face ? kFaceSize : kPlateWidth, height = cell.face ? kFaceSize : kPlateHeight;
    const Cell &blank = cell.face ? kCircle : kPlate;
    const uint8_t outline = nearest(pic, art::kKeyOutline), bevel = nearest(pic, art::kKeyBevel),
                  face = nearest(pic, art::kKeyFace), edge = nearest(pic, art::kPlateEdge),
                  letter = nearest(pic, art::kPlateWhite);
    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            uint8_t index = originalAt(blank.x, blank.y);
            switch (art::keyPart(label, width, height, float(x) + 0.5f, float(y) + 0.5f))
            {
            case art::KeyPart::Outline:
                index = outline;
                break;
            case art::KeyPart::Bevel:
                index = bevel;
                break;
            case art::KeyPart::Face:
                index = face;
                break;
            case art::KeyPart::Edge:
                index = edge;
                break;
            case art::KeyPart::Letter:
                index = letter;
                break;
            default:
                break;
            }
            region.at[cell.y + y][cell.x + x] = index;
        }
    }
}

using logic::faceGlyph;

// The looks of the added characters last drawn into the picture.
uint32_t g_extrasApplied = 0xFFFFFFFFu;

// The added characters' cells (art::kExtraCells), drawn into the picture as their
// prompts look now, at the picture's own size in its nearest colours, so they show
// with Sharp letters off too; drawn larger above that (art::drawLarger). With the
// PlayStation's look, which has no picture for them, the circle, triangle and square
// stand there, each its own content.
void drawExtras(const Picture &pic)
{
    uint8_t clear = 0u;
    for (int index = 0; index < 256; ++index)
    {
        if (pic.clut[clutEntry(index, pic.csm1) * 4 + 3] == 0u)
        {
            clear = static_cast<uint8_t>(index);
            break;
        }
    }
    std::vector<uint8_t> rgba;
    for (size_t extra = 0; extra < kExtraCount; ++extra)
    {
        const art::ExtraCell &to = art::kExtraCells[extra];
        const bool drawn = art::drawPrompt(to.prompt, kFaceSize, kFaceSize, 0.0f, 0.0f, float(kFaceSize),
                                           float(kFaceSize), 1u, rgba);
        // The PlayStation's face buttons stand in (its look has no picture for them).
        const Cell &from = kCells[extra < 3u ? 1u + extra : 0u];
        for (int y = 0; y < kFaceSize; ++y)
        {
            for (int x = 0; x < kFaceSize; ++x)
            {
                uint8_t index = originalAt(from.x + x, from.y + y);
                if (drawn)
                {
                    const uint8_t *texel = &rgba[(static_cast<size_t>(y) * kFaceSize + x) * 4u];
                    index = texel[3] < 0x40u ? clear : nearest(pic, Rgb{texel[0], texel[1], texel[2]});
                }
                pic.pixels[swizzled(to.x + x, to.y + y)] = index;
            }
        }
    }
    g_extrasApplied = art::promptLooksVersion();
}

void apply(uint8_t *rdram, uint32_t packed)
{
    Picture pic;
    if (!picture(rdram, pic))
    {
        return;
    }
    Region region;
    for (int y = 0; y < kRegionHeight; ++y)
    {
        for (int x = 0; x < kRegionWidth; ++x)
        {
            region.at[y][x] = originalAt(x, y);
        }
    }
    for (size_t i = 0; i < kButtons; ++i)
    {
        const Glyph glyph = glyphAt(packed, i);
        const Cell &cell = kCells[i];
        switch (logic::cellLook(glyph, cell.face))
        {
        case logic::CellLook::Key:
        {
            // A key's own label, or a button of the other shape by its name (LB in a circle).
            const KeyLabel label = glyph == Glyph::Key ? art::keyLabel(i) : logic::glyphName(glyph);
            drawKey(region, pic, cell, label.data());
            break;
        }
        case logic::CellLook::Glyph:
            if (cell.face)
            {
                drawFace(region, pic, cell, glyph);
            }
            else
            {
                drawPlate(region, pic, cell, glyph);
            }
            break;
        case logic::CellLook::Leave:
            break;
        }
    }
    for (int y = 0; y < kRegionHeight; ++y)
    {
        for (int x = 0; x < kRegionWidth; ++x)
        {
            pic.pixels[swizzled(x, y)] = region.at[y][x];
        }
    }
    drawExtras(pic);
    g_applied = packed;
    g_labelsApplied = g_labelsChanged.load(std::memory_order_relaxed);
}

void afterLoad(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t)
{
    Picture pic;
    if (!picture(rdram, pic))
    {
        std::fprintf(stderr, "[buttons] gaiji2.img is not the picture expected, left as it is\n");
        g_loaded = false;
        return;
    }
    if (g_dumpPath)
    {
        if (FILE *out = std::fopen(g_dumpPath, "wb"))
        {
            std::fwrite(getConstMemPtr(rdram, kGaijiImage), 1, kGaijiImageSize, out);
            std::fclose(out);
        }
    }
    // Loaded afresh: the PlayStation's buttons.
    g_original.resize(static_cast<size_t>(kRegionWidth) * kRegionHeight);
    for (int y = 0; y < kRegionHeight; ++y)
    {
        for (int x = 0; x < kRegionWidth; ++x)
        {
            g_original[static_cast<size_t>(y) * kRegionWidth + x] = pic.pixels[swizzled(x, y)];
        }
    }
    drawExtras(pic);
    g_loaded = true;
    g_applied = 0u;
    if (const uint32_t wanted = g_wanted.load(std::memory_order_relaxed); wanted != 0u)
    {
        apply(rdram, wanted);
    }
}

// a0 the text at a tag's opening bracket.
void tagFind(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t text = getRegU32(ctx, 4);
    if (g_extraEntries != 0u && text != 0u)
    {
        const char *at = reinterpret_cast<const char *>(getConstMemPtr(rdram, text));
        for (size_t extra = 0; at && extra < kExtraCount; ++extra)
        {
            if (std::strncmp(at, kExtraTags[extra], std::strlen(kExtraTags[extra])) == 0)
            {
                setReturnU32(ctx, g_extraEntries + static_cast<uint32_t>(extra) * 8u);
                ctx->pc = getRegU32(ctx, 31);
                return;
            }
        }
    }
    g_tagFind(rdram, ctx, runtime);
}

void findMetric(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint16_t code = static_cast<uint16_t>(getRegU32(ctx, 5));
    if (g_extraMetrics != 0u && code >= kExtraFirstCode && code < kExtraFirstCode + kExtraCount)
    {
        setReturnU32(ctx, g_extraMetrics + static_cast<uint32_t>(code - kExtraFirstCode) * kMetricBytes);
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    g_findMetric(rdram, ctx, runtime);
}

void gaijiLoadImage(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    rg::hooks::callThen(g_loadOriginal, rdram, ctx, runtime, &afterLoad, 0u);
}

void gaijiGetTex(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_loaded)
    {
        if (const uint32_t wanted = g_wanted.load(std::memory_order_relaxed);
            wanted != g_applied || g_labelsChanged.load(std::memory_order_relaxed) != g_labelsApplied ||
            art::promptLooksVersion() != g_extrasApplied)
        {
            apply(rdram, wanted);
        }
    }
    g_getTexOriginal(rdram, ctx, runtime);
}

// Loading_01 of the loading screen's archive, if it is there.
bool loadingPicture(uint8_t *rdram, uint32_t archive, Picture &out)
{
    uint32_t arena = 0u, arenaSize = 0u, count = 0u;
    const uint8_t *limits = getConstMemPtr(rdram, kLoadingArena);
    if (!limits)
    {
        return false;
    }
    std::memcpy(&arena, limits, 4);
    std::memcpy(&arenaSize, limits + 4, 4);
    const uint8_t *im3 = getConstMemPtr(rdram, archive);
    if (!im3 || archive < arena || archive + 0x10u > arena + arenaSize || std::memcmp(im3, "IM3", 4) != 0)
    {
        return false;
    }
    const uint32_t size = arena + arenaSize - archive;
    std::memcpy(&count, im3 + 8, 4);
    for (uint32_t i = 0; i < count && 0x10u + (i + 1u) * 0x40u <= size; ++i)
    {
        const uint8_t *entry = im3 + 0x10u + i * 0x40u;
        uint32_t offset = 0u;
        std::memcpy(&offset, entry + 0x24, 4);
        if (std::strncmp(reinterpret_cast<const char *>(entry), kLoadingPicture, 0x20) == 0)
        {
            return offset < size &&
                   tim2Picture(rdram, archive + offset, kLoadingWidth, kLoadingHeight, size - offset, out);
        }
    }
    return false;
}

// The cross's 20x20 circle at (crossX, crossY) of a picture `width` by `height`, its
// indices row by row.
using CrossCell = uint8_t[kLoadingCross][kLoadingCross];
uint64_t readCross(const Picture &pic, int width, int crossX, int crossY, CrossCell &cell)
{
    uint64_t hash = 0xCBF29CE484222325ull;
    for (int y = 0; y < kLoadingCross; ++y)
    {
        for (int x = 0; x < kLoadingCross; ++x)
        {
            cell[y][x] = pic.pixels[logic::pixelIndex(crossX + x, crossY + y, width, pic.linear)];
            hash = (hash ^ cell[y][x]) * 0x100000001B3ull;
        }
    }
    return hash;
}

// The circle emptied and the button bound to Cross drawn in it, as the face buttons
// in gaiji2.img are, its letter in a colour of the picture's own (one no pixel uses,
// set to the letter's).
void drawCross(const Picture &pic, int width, int height, int crossX, int crossY, Glyph glyph, CrossCell &cell)
{
    const auto distance = [](int x, int y) { return std::hypot(x - 9.5, y - 9.5); };
    std::map<uint8_t, int> counts;
    for (int y = 0; y < kLoadingCross; ++y)
    {
        for (int x = 0; x < kLoadingCross; ++x)
        {
            if (const double d = distance(x, y); d > 5.5 && d <= 7.6)
            {
                ++counts[cell[y][x]];
            }
        }
    }
    const uint8_t fill =
        std::max_element(counts.begin(), counts.end(), [](const auto &a, const auto &b) { return a.second < b.second; })
            ->first;
    for (int y = 0; y < kLoadingCross; ++y)
    {
        for (int x = 0; x < kLoadingCross; ++x)
        {
            if (distance(x, y) <= 7.6)
            {
                cell[y][x] = fill;
            }
        }
    }
    const auto put = [&] {
        for (int y = 0; y < kLoadingCross; ++y)
        {
            for (int x = 0; x < kLoadingCross; ++x)
            {
                pic.pixels[logic::pixelIndex(crossX + x, crossY + y, width, pic.linear)] = cell[y][x];
            }
        }
    };
    // Loading_01's 256 colours are all in use, the cross's blues by the cross
    // alone: emptied, one of them takes the letter's colour.
    put();
    const uint8_t colour = exact(pic, uint32_t(width * height), art::faceColour(glyph), fill);
    const Bitmap letter = art::faceLetter(glyph);
    stamp(cell, letter, art::faceLetterX(letter) - 1, art::kFaceLetterY - 1, colour, nearest(pic, art::kLetterEdge));
    put();
}

// The circle replaced by a key with a name on it: a button of the other shape (LB for Cross).
void drawCrossKey(const Picture &pic, int width, int crossX, int crossY, const char *label, const CrossCell &cell)
{
    const uint8_t outline = nearest(pic, art::kKeyOutline), bevel = nearest(pic, art::kKeyBevel),
                  face = nearest(pic, art::kKeyFace), edge = nearest(pic, art::kPlateEdge),
                  letter = nearest(pic, art::kPlateWhite);
    for (int y = 0; y < kLoadingCross; ++y)
    {
        for (int x = 0; x < kLoadingCross; ++x)
        {
            uint8_t index = cell[0][0];
            switch (art::keyPart(label, kLoadingCross, kLoadingCross, float(x) + 0.5f, float(y) + 0.5f))
            {
            case art::KeyPart::Outline:
                index = outline;
                break;
            case art::KeyPart::Bevel:
                index = bevel;
                break;
            case art::KeyPart::Face:
                index = face;
                break;
            case art::KeyPart::Edge:
                index = edge;
                break;
            case art::KeyPart::Letter:
                index = letter;
                break;
            default:
                break;
            }
            pic.pixels[logic::pixelIndex(crossX + x, crossY + y, width, pic.linear)] = index;
        }
    }
}

// A picture's cross as the button bound to Cross shows.
void redrawCross(const Picture &pic, int width, int height, int crossX, int crossY, Glyph glyph, CrossCell &cell)
{
    if (faceGlyph(glyph))
    {
        drawCross(pic, width, height, crossX, crossY, glyph, cell);
    }
    else
    {
        // A key's own label (a blank key without it), or a button of the other shape by its name.
        const KeyLabel label = glyph == Glyph::Key ? art::keyLabel(0) : logic::glyphName(glyph);
        drawCrossKey(pic, width, crossX, crossY, label.data(), cell);
    }
}

void keepCrossArt(uint8_t *rdram, size_t which, const Picture &pic, int crossX, int crossY, bool panel);

// The loading screen's pictures, before they are registered: its cross as
// the button bound to Cross shows.
void drawLoadingCross(uint8_t *rdram, uint32_t archive)
{
    g_crossPalettes[0].store(0u, std::memory_order_relaxed);
    const Glyph glyph = glyphAt(g_wanted.load(std::memory_order_relaxed), 0);
    Picture pic;
    if (logic::cellLook(glyph, true) == logic::CellLook::Leave || !loadingPicture(rdram, archive, pic))
    {
        return;
    }
    CrossCell cell;
    if (readCross(pic, kLoadingWidth, kLoadingCrossX, kLoadingCrossY, cell) != kLoadingCrossHash)
    {
        std::fprintf(stderr, "[buttons] the loading screen's cross is not the one expected, left as it is\n");
        return;
    }
    redrawCross(pic, kLoadingWidth, kLoadingHeight, kLoadingCrossX, kLoadingCrossY, glyph, cell);
    keepCrossArt(rdram, 0u, pic, kLoadingCrossX, kLoadingCrossY, false);
}

// For the larger version: the special characters' Cross cell with the
// same button (the face the text's buttons are drawn from), and the
// palette it goes with.
void keepCrossArt(uint8_t *rdram, size_t which, const Picture &pic, int crossX, int crossY, bool panel)
{
    Picture gaiji;
    if (!g_loaded || !picture(rdram, gaiji))
    {
        return;
    }
    if (const uint32_t wanted = g_wanted.load(std::memory_order_relaxed); wanted != g_applied)
    {
        apply(rdram, wanted);
    }
    std::vector<uint8_t> crossCell(size_t(kFaceSize) * kFaceSize * 4u);
    for (int y = 0; y < kFaceSize; ++y)
    {
        for (int x = 0; x < kFaceSize; ++x)
        {
            const uint8_t index = gaiji.pixels[swizzled(kCircle.x + x, kCircle.y + y)];
            std::memcpy(&crossCell[(size_t(y) * kFaceSize + x) * 4u],
                        gaiji.clut + clutEntry(index, gaiji.csm1) * 4, 4);
        }
    }
    const auto step = [](uint64_t hash, uint64_t value) {
        for (int byte = 0; byte < 8; ++byte)
        {
            hash = (hash ^ ((value >> (byte * 8)) & 0xFFu)) * 1099511628211ull;
        }
        return hash;
    };
    // PSMCT32 and CSM1 are both 0.
    uint64_t palette = step(step(1469598103934665603ull, 0u), 0u);
    for (int index = 0; index < 256; ++index)
    {
        uint32_t entry = 0u;
        std::memcpy(&entry, pic.clut + clutEntry(index, pic.csm1) * 4, 4);
        palette = step(palette, entry);
    }
    std::lock_guard<std::mutex> lock(g_crossMutex);
    g_crossArts[which] = {crossX, crossY, panel, std::move(crossCell)};
    g_crossPalettes[which].store(palette, std::memory_order_relaxed);
}

// A colour of the picture: its CLUT entry's red, green and blue.
const uint8_t *colourOf(const Picture &pic, uint8_t index)
{
    return pic.clut + clutEntry(index, pic.csm1) * 4;
}

// The circle as the PlayStation's cross draws it: blue at its centre (the X's
// crossing), grey a little in from its top (the circle's face).
bool crossLooksRight(const Picture &pic, const CrossCell &cell)
{
    const uint8_t *centre = colourOf(pic, cell[9][9]);
    const uint8_t *face = colourOf(pic, cell[4][9]);
    const bool blue = centre[2] > centre[0] + 50 && centre[2] > centre[1] + 30;
    const bool grey = std::abs(face[0] - face[1]) < 24 && std::abs(face[1] - face[2]) < 24 && face[0] > 30 &&
                      face[0] < 160;
    return blue && grey;
}

// What a picture's TIM2 header says it is, for the log: its size and its kind.
std::string tim2Says(uint8_t *rdram, uint32_t tim2)
{
    const uint8_t *image = getConstMemPtr(rdram, tim2);
    if (!image || std::memcmp(image, "TIM2", 4) != 0)
    {
        return "no TIM2 there";
    }
    uint16_t colours = 0u, w = 0u, h = 0u;
    std::memcpy(&colours, image + 0x10 + 0x0E, 2);
    std::memcpy(&w, image + 0x10 + 0x14, 2);
    std::memcpy(&h, image + 0x10 + 0x16, 2);
    char text[96];
    std::snprintf(text, sizeof(text), "%ux%u, %u colours, kind %u", w, h, colours, image[0x10 + 0x13]);
    return text;
}

// Exchange Points' pictures with a cross (kCrossPictures, and any other of the transporter's,
// named tp_...), before they are registered: each cross as the button bound to Cross shows.
// Where the cross is was measured from pictures of the screen and never seen in the picture
// itself, and the redraw never showed in the game (Dah 2026-12-19): so where it is not, it is
// looked for everywhere in the picture, in the GS's order of pixels and row by row. Every
// outcome is in the log once, by the picture's name.
void drawArchiveCrosses(uint8_t *rdram, uint32_t archive)
{
    const Glyph glyph = glyphAt(g_wanted.load(std::memory_order_relaxed), 0);
    // An uncached or kernel-segment pointer is the same memory (as art_fixes takes it).
    archive &= 0x1FFFFFFFu;
    const uint8_t *im3 = getConstMemPtr(rdram, archive);
    if (logic::cellLook(glyph, true) == logic::CellLook::Leave || !im3 || archive == 0u || archive + 0x10u > kRdramEnd ||
        std::memcmp(im3, "IM3", 4) != 0)
    {
        return;
    }
    static const bool log = std::getenv("RG_ARCHIVE_LOG") != nullptr;
    static std::mutex toldMutex;
    static std::map<std::string, std::string> told;
    const auto tell = [](const std::string &name, const std::string &what) {
        std::lock_guard<std::mutex> lock(toldMutex);
        std::string &last = told[name];
        if (last != what)
        {
            last = what;
            std::printf("[buttons] %s: %s\n", name.c_str(), what.c_str());
        }
    };
    const uint32_t size = kRdramEnd - archive;
    uint32_t count = 0u;
    std::memcpy(&count, im3 + 8, 4);
    for (uint32_t i = 0; i < count && i < 1024u && 0x10u + (i + 1u) * 0x40u <= size; ++i)
    {
        const uint8_t *entry = im3 + 0x10u + i * 0x40u;
        char name[0x21] = {};
        std::memcpy(name, entry, 0x20);
        if (log)
        {
            std::printf("[buttons] archive %08X picture %s\n", archive, name);
        }
        const CrossPicture *wanted = nullptr;
        for (const CrossPicture &known : kCrossPictures)
        {
            if (std::strncmp(name, known.name, 0x20) == 0)
            {
                wanted = &known;
            }
        }
        if (!wanted && std::strncmp(name, "tp_", 3) != 0)
        {
            continue;
        }
        uint32_t offset = 0u;
        std::memcpy(&offset, entry + 0x24, 4);
        Picture pic;
        if (offset >= size || !tim2Picture(rdram, archive + offset, 0, 0, size - offset, pic))
        {
            if (wanted)
            {
                tell(name, "not an 8-bit picture of 256 colours (" + tim2Says(rdram, archive + offset) + "), left as it is");
            }
            continue;
        }
        int crossX = -1, crossY = -1;
        CrossCell cell;
        uint64_t hash = 0u;
        // Where it was measured to be, first.
        if (wanted && wanted->width == pic.width && wanted->height == pic.height)
        {
            hash = readCross(pic, pic.width, wanted->crossX, wanted->crossY, cell);
            if (crossLooksRight(pic, cell))
            {
                crossX = wanted->crossX;
                crossY = wanted->crossY;
            }
        }
        if (crossX < 0)
        {
            const logic::CrossFound found = logic::findCross(pic.width, pic.height, [&](uint32_t index) {
                const uint8_t *c = colourOf(pic, pic.pixels[index]);
                return logic::Rgb8{c[0], c[1], c[2]};
            });
            if (found.likeness <= 0)
            {
                if (wanted)
                {
                    tell(name, tim2Says(rdram, archive + offset) + ", no cross found in it, left as it is");
                }
                continue;
            }
            crossX = found.x;
            crossY = found.y;
            pic.linear = found.linear;
            hash = readCross(pic, pic.width, crossX, crossY, cell);
        }
        redrawCross(pic, pic.width, pic.height, crossX, crossY, glyph, cell);
        if (wanted)
        {
            keepCrossArt(rdram, 1u + static_cast<size_t>(wanted - kCrossPictures), pic, crossX, crossY, true);
        }
        char what[128];
        std::snprintf(what, sizeof(what), "cross at %d,%d (%s) redrawn, it was %016llX", crossX, crossY,
                      pic.linear ? "row by row" : "the GS's order", static_cast<unsigned long long>(hash));
        tell(name, what);
    }
}

void nameTableRegisterImArchive(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (getRegU32(ctx, 31) == kLoadingArchiveReturn)
    {
        drawLoadingCross(rdram, getRegU32(ctx, 5));
    }
    else
    {
        drawArchiveCrosses(rdram, getRegU32(ctx, 5));
    }
    g_registerArchiveOriginal(rdram, ctx, runtime);
}

void nameTableRegisterImArchiveFwd(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    drawArchiveCrosses(rdram, getRegU32(ctx, 5));
    g_registerArchiveFwdOriginal(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (const char *dump = std::getenv("RG_GAIJI_DUMP"); dump && *dump)
    {
        g_dumpPath = dump;
    }
    // RG_BUTTONS=xbox draws an Xbox pad's from the start, for tests.
    if (const char *buttons = std::getenv("RG_BUTTONS"); buttons && std::strcmp(buttons, "xbox") == 0)
    {
        setGlyphs({Glyph::A, Glyph::B, Glyph::X, Glyph::Y, Glyph::LB, Glyph::RB, Glyph::LT, Glyph::RT});
        g_forced = true;
    }
    // The added characters' entries, metrics and tags.
    uint8_t *const rdram = runtime.memory().getRDRAM();
    const uint32_t block = runtime.guestCalloc(1, static_cast<uint32_t>(kExtraCount * (8u + kMetricBytes + 8u)));
    const uint8_t *triangle = nullptr;
    for (uint32_t entry = kMetricTable; block != 0u; entry += kMetricBytes)
    {
        uint16_t code = 0u;
        std::memcpy(&code, rdram + entry, sizeof(code));
        if (code == 0u)
        {
            break;
        }
        if (code == kTriangleCode)
        {
            triangle = rdram + entry;
            break;
        }
    }
    if (block != 0u && triangle)
    {
        g_extraEntries = block;
        g_extraMetrics = block + static_cast<uint32_t>(kExtraCount * 8u);
        const uint32_t texts = g_extraMetrics + static_cast<uint32_t>(kExtraCount * kMetricBytes);
        for (size_t extra = 0; extra < kExtraCount; ++extra)
        {
            const uint32_t tag = texts + static_cast<uint32_t>(extra) * 8u;
            std::memcpy(rdram + (tag & 0x1FFFFFFFu), kExtraTags[extra], std::strlen(kExtraTags[extra]) + 1u);
            uint8_t entry[8] = {};
            const int16_t length = static_cast<int16_t>(std::strlen(kExtraTags[extra]));
            const uint16_t code = static_cast<uint16_t>(kExtraFirstCode + extra);
            std::memcpy(entry, &tag, 4);
            std::memcpy(entry + 4, &length, 2);
            std::memcpy(entry + 6, &code, 2);
            std::memcpy(rdram + ((g_extraEntries + extra * 8u) & 0x1FFFFFFFu), entry, sizeof(entry));
            uint8_t metric[kMetricBytes];
            std::memcpy(metric, triangle, kMetricBytes);
            const int16_t u = static_cast<int16_t>(art::kExtraCells[extra].x);
            const int16_t v = static_cast<int16_t>(art::kExtraCells[extra].y);
            std::memcpy(metric, &code, 2);
            std::memcpy(metric + 2, &u, 2);
            std::memcpy(metric + 4, &v, 2);
            std::memcpy(rdram + ((g_extraMetrics + extra * kMetricBytes) & 0x1FFFFFFFu), metric, sizeof(metric));
        }
    }
    if (!rg::timing::hookFunction(runtime, kTagFind, &tagFind, g_tagFind) ||
        !rg::timing::hookFunction(runtime, kFindMetric, &findMetric, g_findMetric))
    {
        std::fprintf(stderr, "[rg] no Select, R3 or stick symbols for the text\n");
    }
    if (!rg::timing::hookFunction(runtime, kGaijiLoadImage, &gaijiLoadImage, g_loadOriginal) ||
        !rg::timing::hookFunction(runtime, kGaijiGetTex, &gaijiGetTex, g_getTexOriginal) ||
        !rg::timing::hookFunction(runtime, kNameTableRegisterImArchive, &nameTableRegisterImArchive,
                                  g_registerArchiveOriginal))
    {
        std::fprintf(stderr, "[rg] the button symbols stay the PlayStation's\n");
        return;
    }
    if (!rg::timing::hookFunction(runtime, kNameTableRegisterImArchiveFwd, &nameTableRegisterImArchiveFwd,
                                  g_registerArchiveFwdOriginal))
    {
        std::fprintf(stderr, "[rg] pictures registered through the forwarder keep the PlayStation's cross\n");
    }
}

void setGlyphs(const Glyphs &glyphs, const KeyLabels &labels)
{
    if (!g_forced)
    {
        for (size_t i = 0; i < kButtons; ++i)
        {
            if (art::keyLabel(i) != labels[i])
            {
                art::setKeyLabel(i, labels[i]);
                g_labelsChanged.fetch_add(1u, std::memory_order_relaxed);
            }
            art::setPromptLook(int(i), glyphs[i], labels[i]);
        }
        g_wanted.store(pack(glyphs), std::memory_order_relaxed);
    }
}

bool hasCross(uint64_t palette)
{
    for (const std::atomic<uint64_t> &known : g_crossPalettes)
    {
        if (palette != 0u && known.load(std::memory_order_relaxed) == palette)
        {
            return true;
        }
    }
    return false;
}

bool crossArt(uint64_t palette, CrossArt &out)
{
    std::lock_guard<std::mutex> lock(g_crossMutex);
    for (size_t i = 0; i < kCrossArts; ++i)
    {
        if (palette != 0u && g_crossPalettes[i].load(std::memory_order_relaxed) == palette)
        {
            out = g_crossArts[i];
            return true;
        }
    }
    return false;
}

} // namespace rg::buttons
