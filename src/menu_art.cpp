#include "menu_art.h"

#include "menu_row_art_logic.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <future>
#include <iterator>
#include <string_view>

#include "bestiary.h"
#include "font_trace.h"

namespace rg::menuart
{
namespace
{

uint32_t u32(const std::vector<uint8_t> &data, size_t at)
{
    uint32_t value = 0u;
    if (at + 4u <= data.size())
    {
        std::memcpy(&value, data.data() + at, 4u);
    }
    return value;
}
uint16_t u16(const std::vector<uint8_t> &data, size_t at)
{
    uint16_t value = 0u;
    if (at + 2u <= data.size())
    {
        std::memcpy(&value, data.data() + at, 2u);
    }
    return value;
}

// The files of a pack (0x50-byte headers: the name, where its bytes begin, how many, and
// how far the next one is).
struct Entry
{
    std::string name;
    size_t at, size;
};
std::vector<Entry> packEntries(const std::vector<uint8_t> &pack)
{
    std::vector<Entry> out;
    for (size_t at = 0; at + 0x50u <= pack.size();)
    {
        const uint32_t head = u32(pack, at + 0x40u), size = u32(pack, at + 0x44u), stride = u32(pack, at + 0x48u);
        if (size == 0xFFFFFFFFu || at + head + size_t(size) > pack.size())
        {
            break;
        }
        const char *name = reinterpret_cast<const char *>(pack.data() + at);
        out.push_back({std::string(name, strnlen(name, 0x40u)), at + head, size});
        if (stride == 0u)
        {
            break;
        }
        at += stride;
    }
    return out;
}

// One TIM2 picture: 4 bits a texel as they lie, or 8 bits as the PS2's memory swizzles them.
struct Tim
{
    int width = 0, height = 0;
    std::vector<uint8_t> index;
    std::vector<std::array<uint8_t, 4>> palette;
};
bool readTim(const std::vector<uint8_t> &data, size_t at, Tim &out)
{
    if (at + 0x40u > data.size() || std::memcmp(data.data() + at, "TIM2", 4u) != 0)
    {
        return false;
    }
    const size_t header = at + 0x10u;
    const uint32_t clutBytes = u32(data, header + 4u), imageBytes = u32(data, header + 8u);
    const uint16_t headBytes = u16(data, header + 12u), colours = u16(data, header + 14u);
    const int type = data[header + 19u], width = u16(data, header + 20u), height = u16(data, header + 22u);
    const size_t pixels = header + headBytes, clut = pixels + imageBytes;
    if ((type != 4 && type != 5) || clut + clutBytes > data.size() || clutBytes < size_t(colours) * 4u || width <= 0 ||
        height <= 0 || size_t(width) * size_t(height) / (type == 4 ? 2u : 1u) > imageBytes)
    {
        return false;
    }
    out.width = width;
    out.height = height;
    out.index.resize(size_t(width) * size_t(height));
    out.palette.resize(type == 4 ? 16u : 256u, {0, 0, 0, 0});
    for (size_t i = 0; i < out.palette.size() && i < colours; ++i)
    {
        const size_t from = type == 4 ? i : (i & 0xE7u) | ((i & 8u) << 1) | ((i & 16u) >> 1);
        std::memcpy(out.palette[i].data(), data.data() + clut + from * 4u, 4u);
        out.palette[i][3] = static_cast<uint8_t>(std::min(255, out.palette[i][3] * 2));
    }
    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            const size_t i = size_t(y) * size_t(width) + size_t(x);
            if (type == 4)
            {
                const uint8_t two = data[pixels + i / 2u];
                out.index[i] = i & 1u ? two >> 4 : two & 15u;
                continue;
            }
            const int block = (y & ~15) * width + (x & ~15) * 2;
            const int swap = (((y + 2) >> 2) & 1) * 4;
            const int row = (((y & ~3) >> 1) + (y & 1)) & 7;
            const int from = block + row * width * 2 + ((x + swap) & 7) * 4 + ((y >> 1) & 1) + ((x >> 2) & 2);
            out.index[i] = size_t(from) < imageBytes ? data[pixels + size_t(from)] : 0u;
        }
    }
    return true;
}

// `scale` times larger by cubic curves (Catmull-Rom), the colours weighted by their alpha so
// that what is under a transparent texel doesn't bleed out of an edge.
Picture enlarge(const std::string &name, const Tim &tim, int scale)
{
    const int w = tim.width, h = tim.height, W = w * scale, H = h * scale;
    std::vector<std::array<float, 4>> source(size_t(w) * size_t(h)), across(size_t(W) * size_t(h));
    for (size_t i = 0; i < source.size(); ++i)
    {
        const auto &texel = tim.palette[tim.index[i]];
        const float a = texel[3] / 255.0f;
        source[i] = {texel[0] * a, texel[1] * a, texel[2] * a, a * 255.0f};
    }
    const auto weights = [scale](int at, int &first) {
        const float centre = (float(at) + 0.5f) / float(scale) - 0.5f;
        first = static_cast<int>(std::floor(centre));
        const float t = centre - float(first);
        return std::array<float, 4>{((-0.5f * t + 1.0f) * t - 0.5f) * t, (1.5f * t - 2.5f) * t * t + 1.0f,
                                    ((-1.5f * t + 2.0f) * t + 0.5f) * t, (0.5f * t - 0.5f) * t * t};
    };
    for (int x = 0; x < W; ++x)
    {
        int first = 0;
        const auto weight = weights(x, first);
        for (int y = 0; y < h; ++y)
        {
            auto &to = across[size_t(y) * size_t(W) + size_t(x)];
            to = {};
            for (int k = 0; k < 4; ++k)
            {
                const auto &from = source[size_t(y) * size_t(w) + size_t(std::clamp(first - 1 + k, 0, w - 1))];
                for (int c = 0; c < 4; ++c)
                {
                    to[c] += from[c] * weight[k];
                }
            }
        }
    }
    Picture out{name, w, h, scale, std::vector<uint8_t>(size_t(W) * size_t(H) * 4u)};
    for (int y = 0; y < H; ++y)
    {
        int first = 0;
        const auto weight = weights(y, first);
        for (int x = 0; x < W; ++x)
        {
            float sum[4] = {};
            for (int k = 0; k < 4; ++k)
            {
                const auto &from = across[size_t(std::clamp(first - 1 + k, 0, h - 1)) * size_t(W) + size_t(x)];
                for (int c = 0; c < 4; ++c)
                {
                    sum[c] += from[c] * weight[k];
                }
            }
            const float a = std::clamp(sum[3], 0.0f, 255.0f);
            uint8_t *to = &out.rgba[(size_t(y) * size_t(W) + size_t(x)) * 4u];
            for (int c = 0; c < 3; ++c)
            {
                to[c] = static_cast<uint8_t>(a > 0.5f ? std::clamp(sum[c] * 255.0f / a, 0.0f, 255.0f) : 0.0f);
            }
            to[3] = static_cast<uint8_t>(a + 0.5f);
        }
    }
    return out;
}

struct Wanted
{
    const char *name;
    int scale;
};
constexpr Wanted kWanted[] = {{"back_01", 3},     {"back_02", 3}, {"topmenu_01", 4}, {"topmenu_05a", 4},
                              {"topmenu_07a", 4}, {"Itm_01", 4},  {"Itm_04a", 4},    {"Sys_01a", 4}};

std::vector<Picture> makePictures(const std::vector<std::vector<uint8_t>> &packs)
{
    std::vector<Picture> out;
    for (const std::vector<uint8_t> &pack : packs)
    {
        for (const Entry &entry : packEntries(pack))
        {
            if (entry.size < 16u || std::memcmp(pack.data() + entry.at, "IM3\0", 4u) != 0)
            {
                continue;
            }
            const uint32_t count = std::min<uint32_t>(u32(pack, entry.at + 8u), 64u);
            for (uint32_t i = 0; i < count; ++i)
            {
                const size_t at = entry.at + 0x10u + size_t(i) * 0x40u;
                if (at + 0x40u > entry.at + entry.size)
                {
                    break;
                }
                const char *text = reinterpret_cast<const char *>(pack.data() + at);
                const std::string name(text, strnlen(text, 0x20u));
                const auto wanted = std::find_if(std::begin(kWanted), std::end(kWanted),
                                                 [&](const Wanted &one) { return name == one.name; });
                Tim tim;
                if (wanted == std::end(kWanted) ||
                    std::any_of(out.begin(), out.end(), [&](const Picture &have) { return have.name == name; }) ||
                    !readTim(pack, entry.at + u32(pack, at + 0x24u), tim))
                {
                    continue;
                }
                out.push_back(enlarge(name, tim, wanted->scale));
            }
        }
    }
    // Insectron's and Toady's icons, lit and dark, as the main menu's rows have them.
    Picture rows;
    rows.name = "menu_rows";
    rows.width = 128;
    rows.height = 32;
    rows.scale = 4;
    rows.rgba.resize(size_t(128 * 4) * size_t(32 * 4) * 4u);
    int at = 0;
    for (const auto glyph : {rg::menurowart::Glyph::Beetle, rg::menurowart::Glyph::Swords})
    {
        for (const bool lit : {true, false})
        {
            const rg::menurowart::Image icon = rg::menurowart::icon(glyph, lit, rows.scale, glyph == rg::menurowart::Glyph::Swords ? toady() : nullptr);
            for (int y = 0; y < icon.height; ++y)
            {
                for (int x = 0; x < icon.width; ++x)
                {
                    const rg::menurowart::Colour &c = icon.pixel(x, y);
                    uint8_t *to = rows.rgba.data() + (size_t(y) * 512u + size_t(at * 128 + x)) * 4u;
                    std::memcpy(to, c.data(), 3u);
                    to[3] = static_cast<uint8_t>(std::min(255, c[3] * 2));
                }
            }
            ++at;
        }
    }
    out.push_back(std::move(rows));
    return out;
}

// --- The font. The message font's first page is ASCII in this order, a letter a cell.
constexpr std::string_view kLetters =
    " !\"#$%'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[]_abcdefghijklmnopqrstuvwxyz{}";
constexpr int kAmpersandCell = 95; // after six arrows and signs
constexpr int kCellWidth = 18, kCellHeight = 22, kCellsAcross = 28;
// The row of texels the letters stand on, from a cell's top.
constexpr float kBaseline = 17.0f;
// The game draws these letters three quarters as wide as they lie in the picture, and a PS2
// pixel on a television is wider than tall (4:3 over 512 by 448).
constexpr float kPixelShape = 0.75f * (4.0f / 3.0f) / (512.0f / 448.0f);
constexpr float kUnits = 64.0f;

void put16(std::vector<uint8_t> &out, int value)
{
    out.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(value & 0xFF));
}
void put32(std::vector<uint8_t> &out, uint32_t value)
{
    put16(out, static_cast<int>(value >> 16));
    put16(out, static_cast<int>(value & 0xFFFFu));
}

// The tracer's loops turn either way; a TrueType hole has to turn against what it is in.
void orient(std::vector<rg::fonttrace::Outline> &outlines)
{
    const auto inside = [](const rg::fonttrace::Outline &loop, float x, float y) {
        bool in = false;
        for (size_t i = 0, j = loop.size() - 1u; i < loop.size(); j = i++)
        {
            if ((loop[i].y > y) != (loop[j].y > y) &&
                x < (loop[j].x - loop[i].x) * (y - loop[i].y) / (loop[j].y - loop[i].y) + loop[i].x)
            {
                in = !in;
            }
        }
        return in;
    };
    std::vector<bool> turn(outlines.size());
    for (size_t at = 0; at < outlines.size(); ++at)
    {
        const auto &loop = outlines[at];
        if (loop.empty())
        {
            continue;
        }
        float area = 0.0f;
        for (size_t i = 0, j = loop.size() - 1u; i < loop.size(); j = i++)
        {
            area += loop[j].x * loop[i].y - loop[i].x * loop[j].y;
        }
        int depth = 0;
        for (size_t other = 0; other < outlines.size(); ++other)
        {
            depth += other != at && !outlines[other].empty() && inside(outlines[other], loop[0].x, loop[0].y) ? 1 : 0;
        }
        turn[at] = (area > 0.0f) != (depth % 2 == 0);
    }
    for (size_t at = 0; at < outlines.size(); ++at)
    {
        if (turn[at])
        {
            std::reverse(outlines[at].begin(), outlines[at].end());
        }
    }
}

struct Glyph
{
    int code = 0, advance = 0;
    std::vector<rg::fonttrace::Outline> outlines; // in font units, y up
};

std::vector<uint8_t> trueType(const std::vector<Glyph> &glyphs)
{
    std::vector<uint8_t> glyf, loca, hmtx, cmap, head, hhea, maxp;
    int most = 0;
    // Glyph 0: what a missing letter would show, nothing.
    put32(loca, 0u);
    put32(loca, 0u);
    put16(hmtx, static_cast<int>(8 * kUnits));
    put16(hmtx, 0);
    for (const Glyph &glyph : glyphs)
    {
        int left = 32767, bottom = 32767, right = -32768, top = -32768;
        std::vector<std::vector<std::pair<int, int>>> contours;
        for (const auto &outline : glyph.outlines)
        {
            std::vector<std::pair<int, int>> points;
            for (const auto &point : outline)
            {
                const std::pair<int, int> at{static_cast<int>(std::lround(point.x)),
                                             static_cast<int>(std::lround(point.y))};
                if (points.empty() || points.back() != at)
                {
                    points.push_back(at);
                }
            }
            if (points.size() > 1u && points.front() == points.back())
            {
                points.pop_back();
            }
            if (points.size() < 3u)
            {
                continue;
            }
            for (const auto &[x, y] : points)
            {
                left = std::min(left, x);
                right = std::max(right, x);
                bottom = std::min(bottom, y);
                top = std::max(top, y);
            }
            contours.push_back(std::move(points));
        }
        put16(hmtx, glyph.advance);
        put16(hmtx, contours.empty() ? 0 : left);
        if (!contours.empty())
        {
            put16(glyf, static_cast<int>(contours.size()));
            put16(glyf, left);
            put16(glyf, bottom);
            put16(glyf, right);
            put16(glyf, top);
            int end = -1;
            for (const auto &points : contours)
            {
                end += static_cast<int>(points.size());
                put16(glyf, end);
            }
            most = std::max(most, end + 1);
            put16(glyf, 0); // no instructions
            glyf.insert(glyf.end(), static_cast<size_t>(end + 1), 1u); // every point on the curve
            for (const bool vertical : {false, true})
            {
                int before = 0;
                for (const auto &points : contours)
                {
                    for (const auto &[x, y] : points)
                    {
                        const int value = vertical ? y : x;
                        put16(glyf, value - before);
                        before = value;
                    }
                }
            }
            while (glyf.size() % 4u != 0u)
            {
                glyf.push_back(0u);
            }
        }
        put32(loca, static_cast<uint32_t>(glyf.size()));
    }
    const int count = static_cast<int>(glyphs.size()) + 1;
    // One format 4 segment a letter, and the closing one.
    const int segments = static_cast<int>(glyphs.size()) + 1;
    put16(cmap, 0);
    put16(cmap, 1);
    put16(cmap, 3);
    put16(cmap, 1);
    put32(cmap, 12u);
    put16(cmap, 4);
    put16(cmap, 16 + segments * 8);
    put16(cmap, 0);
    put16(cmap, segments * 2);
    int power = 1, log = 0;
    while (power * 2 <= segments)
    {
        power *= 2;
        ++log;
    }
    put16(cmap, power * 2);
    put16(cmap, log);
    put16(cmap, (segments - power) * 2);
    for (const Glyph &glyph : glyphs)
        put16(cmap, glyph.code);
    put16(cmap, 0xFFFF);
    put16(cmap, 0);
    for (const Glyph &glyph : glyphs)
        put16(cmap, glyph.code);
    put16(cmap, 0xFFFF);
    for (size_t i = 0; i < glyphs.size(); ++i)
        put16(cmap, static_cast<int>(i) + 1 - glyphs[i].code);
    put16(cmap, 1);
    for (int i = 0; i < segments; ++i)
        put16(cmap, 0);

    const int line = static_cast<int>(kCellHeight * kUnits), up = static_cast<int>(kBaseline * kUnits);
    put32(head, 0x00010000u);
    put32(head, 0x00010000u);
    put32(head, 0u);
    put32(head, 0x5F0F3CF5u);
    put16(head, 0);
    put16(head, line);
    for (int i = 0; i < 4; ++i)
        put32(head, 0u); // the dates
    put16(head, 0);
    put16(head, up - line);
    put16(head, line);
    put16(head, up);
    put16(head, 0);
    put16(head, 8);
    put16(head, 2);
    put16(head, 1); // long offsets in loca
    put16(head, 0);
    put32(hhea, 0x00010000u);
    put16(hhea, up);
    put16(hhea, up - line);
    put16(hhea, 0);
    put16(hhea, line);
    for (int i = 0; i < 11; ++i)
        put16(hhea, 0);
    put16(hhea, count);
    put32(maxp, 0x00010000u);
    put16(maxp, count);
    put16(maxp, most);
    put16(maxp, 16);
    for (int i = 0; i < 11; ++i)
        put16(maxp, i == 2 ? 1 : 0);

    const std::pair<const char *, const std::vector<uint8_t> *> tables[] = {
        {"cmap", &cmap}, {"glyf", &glyf}, {"head", &head}, {"hhea", &hhea}, {"hmtx", &hmtx}, {"loca", &loca}, {"maxp", &maxp}};
    constexpr int kTables = 7;
    std::vector<uint8_t> out;
    put32(out, 0x00010000u);
    put16(out, kTables);
    put16(out, 64);
    put16(out, 2);
    put16(out, kTables * 16 - 64);
    uint32_t at = 12u + kTables * 16u;
    for (const auto &[tag, data] : tables)
    {
        out.insert(out.end(), tag, tag + 4);
        put32(out, 0u); // nobody checks the sums
        put32(out, at);
        put32(out, static_cast<uint32_t>(data->size()));
        at += static_cast<uint32_t>((data->size() + 3u) & ~size_t(3u));
    }
    for (const auto &[tag, data] : tables)
    {
        out.insert(out.end(), data->begin(), data->end());
        while (out.size() % 4u != 0u)
        {
            out.push_back(0u);
        }
    }
    return out;
}

} // namespace

std::vector<uint8_t> font()
{
    const auto began = std::chrono::steady_clock::now();
    const auto since = [began] {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    };
    const std::vector<uint8_t> pack = rg::bestiary::readDiscFile("meswin\\fontset_main_en.pak");
    const double read = since();
    Tim page;
    for (const Entry &entry : packEntries(pack))
    {
        if (entry.name == "FontTex_normal_EN_0.tm2" && !readTim(pack, entry.at, page))
        {
            return {};
        }
    }
    if (page.width < kCellWidth * kCellsAcross || page.height < kCellHeight * 4)
    {
        return {};
    }
    std::vector<std::pair<int, int>> cells; // a letter, its cell
    for (size_t i = 0; i < kLetters.size(); ++i)
    {
        cells.emplace_back(static_cast<unsigned char>(kLetters[i]), static_cast<int>(i));
    }
    cells.emplace_back('&', kAmpersandCell);
    std::sort(cells.begin(), cells.end());
    std::vector<Glyph> glyphs;
    for (const auto &[code, cell] : cells)
    {
        std::vector<float> coverage(size_t(kCellWidth) * kCellHeight);
        const int left = cell % kCellsAcross * kCellWidth, top = cell / kCellsAcross * kCellHeight;
        for (int y = 0; y < kCellHeight; ++y)
        {
            for (int x = 0; x < kCellWidth; ++x)
            {
                const size_t from = size_t(top + y) * size_t(page.width) + size_t(left + x);
                coverage[size_t(y) * kCellWidth + size_t(x)] = page.palette[page.index[from]][3] / 255.0f;
            }
        }
        Glyph glyph;
        glyph.code = code;
        // As the game's letters drawn sharp are (sharp_letters.cpp's kRounded), a touch bolder.
        glyph.outlines = rg::fonttrace::trace(coverage, kCellWidth, kCellHeight, {-0.2f, 0.3f, 0.2f, 40.0f});
        orient(glyph.outlines);
        float first = 99.0f, last = -99.0f;
        for (const auto &outline : glyph.outlines)
        {
            for (const auto &point : outline)
            {
                first = std::min(first, point.x);
                last = std::max(last, point.x);
            }
        }
        const bool empty = glyph.outlines.empty();
        const float ink = empty ? 4.5f : last - first;
        constexpr float kGap = 2.1f;
        glyph.advance = static_cast<int>(std::lround((ink + kGap) * kPixelShape * kUnits));
        for (auto &outline : glyph.outlines)
        {
            for (auto &point : outline)
            {
                point.x = (point.x - first + kGap * 0.5f) * kPixelShape * kUnits;
                point.y = (kBaseline - point.y) * kUnits;
            }
        }
        glyphs.push_back(std::move(glyph));
    }
    std::fprintf(stderr, "[rg] menu art: the font's %zu letters read in %.0f ms, traced in %.0f\n", glyphs.size(), read,
                 since() - read);
    return trueType(glyphs);
}

const rg::menurowart::Image *toady()
{
    using namespace rg::menurowart;
    static const Image face = [] {
        // His picture in the item sheet (number 2301, the one of 40 by 40).
        constexpr int kLeft = 512, kTop = 0;
        const rg::bestiary::IconAtlas atlas = rg::bestiary::loadIconAtlas();
        if (atlas.width < kLeft + kFace || atlas.height < kTop + kFace)
        {
            return Image();
        }
        Image out(kFace, kFace);
        for (int y = 0; y < kFace; ++y)
        {
            for (int x = 0; x < kFace; ++x)
            {
                Colour &c = out.pixel(x, y);
                std::memcpy(c.data(), atlas.rgba.data() + (size_t(kTop + y) * size_t(atlas.width) + size_t(kLeft + x)) * 4u, 4u);
                c[3] = static_cast<uint8_t>((c[3] + 1) / 2);
            }
        }
        return out;
    }();
    return face.width ? &face : nullptr;
}

bool pictures(std::vector<Picture> &out)
{
    static std::future<std::vector<Picture>> making;
    static bool given = false;
    if (given)
    {
        return true;
    }
    if (!making.valid())
    {
        // The disc's index is read here, where its other readers are.
        std::vector<std::vector<uint8_t>> packs;
        packs.push_back(rg::bestiary::readDiscFile("menu\\rc\\menu_static_img2_en.pac"));
        packs.push_back(rg::bestiary::readDiscFile("menu\\rc\\main_menu_img2_en.pac"));
        making = std::async(std::launch::async, [packs = std::move(packs)] { return makePictures(packs); });
    }
    if (making.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
    {
        return false;
    }
    out = making.get();
    given = true;
    std::fprintf(stderr, "[rg] menu art: %zu of %zu pictures from the disc\n", out.size(), std::size(kWanted));
    return true;
}

} // namespace rg::menuart
