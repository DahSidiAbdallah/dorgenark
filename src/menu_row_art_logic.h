#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

// The pictures of the two rows the main menu gets (menu_rows.cpp): their icons, drawn here
// in the style of the game's own (a glassy ball, its ring lit when the row is selected), and
// their words, put together from the letters of the game's other rows. Both go into the free
// part of a picture the menu always has loaded.
namespace rg::menurowart
{

using Colour = std::array<uint8_t, 4>; // the alpha as the PS2 has it: 128 is opaque
struct Image
{
    int width = 0, height = 0;
    std::vector<Colour> at;
    Image() = default;
    Image(int w, int h) : width(w), height(h), at(size_t(w) * size_t(h), Colour{0, 0, 0, 0}) {}
    Colour &pixel(int x, int y) { return at[size_t(y) * size_t(width) + size_t(x)]; }
    const Colour &pixel(int x, int y) const { return at[size_t(y) * size_t(width) + size_t(x)]; }
};

// Where it all goes in Itm_05 (256x128), and the size of each piece.
constexpr int kSheetLeft = 66, kSheetTop = 0, kIcon = 32, kWordTop = 33, kWordHeight = 18;
constexpr int kInsectWidth = 66, kToadyWidth = 47, kLockedWidth = 46;
constexpr int kLockedTop = kWordTop + kWordHeight;
constexpr int kWidth = 4 * kIcon, kHeight = kLockedTop + kWordHeight;
constexpr int kInsectX = 0, kToadyX = 70, kLockedX = 0;
enum class Glyph
{
    Beetle,
    Swords
};

// Toady himself, as the game's item picture has him (40x40), for his row's ball; without it
// (no disc to read) the row has two crossed swords.
constexpr int kFace = 40;
// The picture's colour at a point between its texels, its alpha 0 to 1 last.
inline std::array<float, 4> sample(const Image &from, float x, float y)
{
    std::array<float, 4> out{};
    const int left = int(std::floor(x - 0.5f)), top = int(std::floor(y - 0.5f));
    const float fx = x - 0.5f - float(left), fy = y - 0.5f - float(top);
    for (int k = 0; k < 4; ++k)
    {
        const int px = left + (k & 1), py = top + (k >> 1);
        if (px < 0 || py < 0 || px >= from.width || py >= from.height)
            continue;
        const Colour &c = from.pixel(px, py);
        const float a = (k & 1 ? fx : 1.0f - fx) * (k >> 1 ? fy : 1.0f - fy) * std::min(1.0f, float(c[3]) / 128.0f);
        for (size_t i = 0; i < 3u; ++i)
            out[i] += float(c[i]) * a;
        out[3] += a;
    }
    for (size_t i = 0; i < 3u && out[3] > 0.0f; ++i)
        out[i] /= out[3];
    return out;
}

inline float segment(float x, float y, float ax, float ay, float bx, float by)
{
    const float dx = bx - ax, dy = by - ay;
    const float t = std::clamp(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
    return std::hypot(x - ax - dx * t, y - ay - dy * t);
}
inline float ellipse(float x, float y, float cx, float cy, float rx, float ry)
{
    return (std::hypot((x - cx) / rx, (y - cy) / ry) - 1.0f) * std::min(rx, ry);
}

// How far (in pixels, negative inside) a point of the 32x32 icon is from the figure.
inline float figure(Glyph glyph, float x, float y)
{
    if (glyph == Glyph::Beetle)
    {
        const float side = std::fabs(x - 15.5f) + 15.5f; // the same on both sides
        float d = ellipse(side, y, 15.5f, 19.0f, 5.6f, 6.8f);
        d = std::min(d, ellipse(side, y, 15.5f, 11.2f, 3.6f, 2.4f));
        // The jaws, curving in at their ends.
        d = std::min(d, segment(side, y, 17.2f, 10.0f, 20.0f, 7.4f) - 0.95f);
        d = std::min(d, segment(side, y, 20.0f, 7.4f, 18.6f, 4.2f) - 0.85f);
        for (int leg = 0; leg < 3; ++leg)
        {
            const float from = 15.5f + 3.2f * leg, knee = from - 2.2f + 2.0f * leg, foot = knee - 1.4f + 2.2f * leg;
            d = std::min(d, segment(side, y, 20.0f, from, 23.6f, knee) - 0.75f);
            d = std::min(d, segment(side, y, 23.6f, knee, 25.4f, foot) - 0.65f);
        }
        // The line between the wings, and the neck.
        d = std::max(d, 0.55f - segment(side, y, 15.5f, 15.6f, 15.5f, 25.0f));
        return std::max(d, 0.5f - segment(side, y, 12.0f, 13.2f, 19.0f, 13.2f));
    }
    const auto sword = [](float px, float py) {
        // Along the blade from the pommel (0) to the tip (22).
        const float ax = 7.6f, ay = 23.6f, s = 0.70710678f;
        const float along = (px - ax) * s - (py - ay) * s, off = std::fabs((px - ax) * s + (py - ay) * s);
        const float half = along > 18.5f ? 1.9f * (22.4f - along) / 3.9f : 1.9f;
        float d = std::max({off - half, 6.0f - along, along - 22.4f});
        d = std::min(d, std::max({off - 4.4f, 3.9f - along, along - 5.7f}));
        d = std::min(d, std::max({off - 1.15f, -0.6f - along, along - 4.4f}));
        return d;
    };
    const float one = sword(x, y), two = sword(31.0f - x, y);
    // The one behind stops short of the one in front.
    return std::min(one, std::max(two, 0.9f - one));
}

inline Image icon(Glyph glyph, bool lit, int scale = 1, const Image *face = nullptr)
{
    const auto mix = [](const std::array<float, 3> &a, const std::array<float, 3> &b, float t) {
        t = std::clamp(t, 0.0f, 1.0f);
        return std::array<float, 3>{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
    };
    Image out(kIcon * scale, kIcon * scale);
    const int kFine = scale > 1 ? 3 : 5;
    for (int y = 0; y < kIcon * scale; ++y)
    {
        for (int x = 0; x < kIcon * scale; ++x)
        {
            float sum[4] = {};
            for (int k = 0; k < kFine * kFine; ++k)
            {
                const float px = (x + (k % kFine + 0.5f) / kFine) / scale - 0.5f, py = (y + (k / kFine + 0.5f) / kFine) / scale - 0.5f;
                const float r = std::hypot(px - 15.0f, py - 15.0f);
                if (r > 15.0f)
                    continue;
                std::array<float, 3> c;
                // The light comes from the upper left.
                const float light = std::hypot(px - 11.0f, py - 9.5f) / 20.0f;
                if (lit)
                    c = r > 13.9f ? mix({252, 196, 82}, {226, 138, 34}, (py - 4.0f) / 24.0f)
                                  : mix({158, 222, 240}, {28, 98, 160}, light * light * 1.15f);
                else
                    c = r > 14.1f ? std::array<float, 3>{26, 34, 46} : mix({62, 118, 146}, {12, 30, 62}, light * 1.1f);
                if (face && face->width == kFace)
                {
                    // He fills the ball, his belly running out of it below.
                    constexpr float kSize = 0.74f;
                    const auto him = sample(*face, (px - 15.2f) / kSize + 21.6f, (py - 15.6f) / kSize + 21.0f);
                    if (r < 13.7f && him[3] > 0.0f)
                    {
                        std::array<float, 3> skin{him[0], him[1], him[2]};
                        if (!lit)
                            for (size_t i = 0; i < 3u; ++i)
                                skin[i] = skin[i] * 0.42f + std::array<float, 3>{8, 26, 52}[i];
                        c = mix(c, skin, him[3]);
                    }
                }
                else if (r < 13.4f)
                {
                    // The figure, with a soft shadow at its lower right.
                    const float d = figure(glyph, px, py), shade = figure(glyph, px - 0.9f, py - 0.9f);
                    if (shade < 0.0f)
                        c = mix(c, lit ? std::array<float, 3>{24, 70, 118} : std::array<float, 3>{70, 122, 148}, 0.55f);
                    if (d < 0.0f)
                        c = lit ? mix({255, 255, 255}, {206, 224, 240}, (py - 6.0f) / 20.0f) : std::array<float, 3>{14, 30, 66};
                }
                for (int i = 0; i < 3; ++i)
                    sum[i] += c[size_t(i)];
                sum[3] += 1.0f;
            }
            if (sum[3] > 0.0f)
                out.pixel(x, y) = {uint8_t(sum[0] / sum[3]), uint8_t(sum[1] / sum[3]), uint8_t(sum[2] / sum[3]),
                                   uint8_t(sum[3] * 128.0f / (kFine * kFine))};
        }
    }
    return out;
}

// A word out of the letters in topmenu_02a (256x128, a 4-bit index a texel, 0 the clearest):
// each letter's corner and width there, the line it stands on, and how far it steps back over
// the one before.
struct Letter
{
    int x, base, width, back;
};
constexpr int kLetterUp = 14, kLetterDown = 4; // above the line it stands on, and below
constexpr Letter kInsectron[] = {
    {0, 60, 6, 0}, {63, 120, 9, 0}, {31, 60, 8, 1}, {11, 60, 8, 1}, {102, 98, 8, 1},
    {110, 98, 5, 0}, {124, 98, 5, 0}, {115, 98, 8, 0}, {63, 120, 9, 0},
};
constexpr Letter kToady[] = {
    {-1, 0, 10, 0}, {115, 98, 8, 1}, {94, 98, 9, 0}, {102, 98, 6, 1}, {33, 120, 5, 1}, {129, 98, 9, 0},
};
// No row of the menu has a T, so it is drawn like the others.
constexpr const char *kLetterT[] = {
    "1222222221", "2555555552", "3677777763", "3677777763", "1344774431", "..257752..", "..257752..", "..257752..",
    "..257752..", "..257752..", "..257752..", "..257752..", "..257752..", "..367763..", "..124421..",
};

// The texels of a letter's own strokes in its cell: the largest piece of those bright enough,
// joined side to side.
constexpr uint8_t kStroke = 5u;
inline std::vector<bool> strokes(const std::vector<uint8_t> &cell, int wide)
{
    std::vector<int> piece(cell.size(), -1);
    int best = -1;
    size_t most = 0u;
    for (size_t from = 0; from < cell.size(); ++from)
    {
        // Not in the two columns outside: what is bright there is another's.
        const auto inside = [&](size_t at) { return int(at) % wide > 0 && int(at) % wide < wide - 1; };
        if (cell[from] < kStroke || piece[from] >= 0 || !inside(from))
            continue;
        std::vector<size_t> todo{from};
        piece[from] = int(from);
        size_t count = 0u;
        while (!todo.empty())
        {
            const size_t at = todo.back();
            todo.pop_back();
            ++count;
            const int x = int(at) % wide;
            const std::array<std::pair<bool, size_t>, 4> next{{{x > 0, at - 1u},
                                                               {x + 1 < wide, at + 1u},
                                                               {at >= size_t(wide), at - size_t(wide)},
                                                               {at + size_t(wide) < cell.size(), at + size_t(wide)}}};
            for (const auto &[there, to] : next)
                if (there && inside(to) && cell[to] >= kStroke && piece[to] < 0)
                {
                    piece[to] = int(from);
                    todo.push_back(to);
                }
        }
        if (count > most)
        {
            most = count;
            best = int(from);
        }
    }
    std::vector<bool> own(cell.size(), false);
    for (size_t at = 0; at < cell.size(); ++at)
        own[at] = best >= 0 && piece[at] == best;
    return own;
}

template <class Index> // Index(x, y): the texel of topmenu_02a
Image word(const Letter *letters, size_t count, int width, const std::array<Colour, 16> &palette, Index &&index)
{
    Image out(width, kWordHeight);
    std::vector<uint8_t> put(size_t(width) * size_t(kWordHeight), 0u);
    int x = 0;
    for (size_t i = 0; i < count; ++i)
    {
        const Letter &letter = letters[i];
        x -= letter.back;
        // Letters stand so close in the picture that a cell holds bits of the next ones: only
        // its own strokes are kept (the largest piece of bright texels), with the dark edge
        // round them, which may lie a texel outside.
        const int wide = letter.width + 2;
        std::vector<uint8_t> cell(size_t(wide) * size_t(kWordHeight), 0u);
        for (int dy = 0; dy < kWordHeight; ++dy)
            for (int dx = 0; dx < wide; ++dx)
            {
                const int from = dx - 1;
                int value = 0;
                if (letter.x >= 0)
                    value = letter.x + from < 0 ? 0 : index(letter.x + from, letter.base - kLetterUp + dy);
                else if (dy < int(std::size(kLetterT)) && from >= 0 && from < letter.width)
                    value = kLetterT[dy][from] == '.' ? 0 : kLetterT[dy][from] - '0';
                cell[size_t(dy) * size_t(wide) + size_t(dx)] = uint8_t(value);
            }
        const std::vector<bool> own = strokes(cell, wide);
        for (int dy = 0; dy < kWordHeight; ++dy)
            for (int dx = 0; dx < wide; ++dx)
            {
                const int to = x + dx - 1;
                const uint8_t value = cell[size_t(dy) * size_t(wide) + size_t(dx)];
                bool near = false;
                for (int k = 0; k < 9 && !near; ++k)
                {
                    const int nx = dx + k % 3 - 1, ny = dy + k / 3 - 1;
                    near = nx >= 0 && ny >= 0 && nx < wide && ny < kWordHeight && own[size_t(ny) * size_t(wide) + size_t(nx)];
                }
                if (to < 0 || to >= width || !near || (value >= kStroke && !own[size_t(dy) * size_t(wide) + size_t(dx)]))
                    continue;
                uint8_t &at = put[size_t(dy) * size_t(width) + size_t(to)];
                at = std::max(at, value);
            }
        x += letter.width;
    }
    for (size_t i = 0; i < put.size(); ++i)
        out.at[i] = put[i] ? palette[put[i]] : Colour{0, 0, 0, 0};
    return out;
}

template <class Index>
Image locked(const std::array<Colour, 16> &palette, Index &&index)
{
    Image out(kLockedWidth, kWordHeight);
    for (int n = 0; n < 3; ++n)
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 12; ++x)
                if (const int value = index(173 + x, 65 + y))
                    out.pixel(n * 16 + x, y) = palette[size_t(value)];
    return out;
}

inline void paste(Image &to, const Image &from, int x, int y)
{
    for (int dy = 0; dy < from.height; ++dy)
        for (int dx = 0; dx < from.width; ++dx)
            to.pixel(x + dx, y + dy) = from.pixel(dx, dy);
}

template <class Index>
Image sheet(const std::array<Colour, 16> &palette, Index &&index, const Image *toady = nullptr)
{
    Image out(kWidth, kHeight);
    int at = 0;
    for (const Glyph glyph : {Glyph::Beetle, Glyph::Swords})
        for (const bool lit : {true, false})
            paste(out, icon(glyph, lit, 1, glyph == Glyph::Swords ? toady : nullptr), at++ * kIcon, 0);
    paste(out, word(kInsectron, std::size(kInsectron), kInsectWidth, palette, index), kInsectX, kWordTop);
    paste(out, word(kToady, std::size(kToady), kToadyWidth, palette, index), kToadyX, kWordTop);
    paste(out, locked(palette, index), kLockedX, kLockedTop);
    return out;
}

// 256 colours serve the picture and the sheet. The picture uses them all, so its closest
// ones (counting how much of the picture they make up) become one each until `wanted` are
// free, and the sheet's colours share those.
struct Palette
{
    std::array<uint8_t, 256> remap{};   // the picture's index after
    std::array<Colour, 256> colours{};  // the palette after
    std::vector<uint8_t> sheet;         // the sheet's indices
    int worst = 0;                      // the largest step a colour of the picture moved (squared)
};

inline int distance(const Colour &a, const Colour &b)
{
    if (a[3] == 0u && b[3] == 0u)
        return 0;
    int sum = 0;
    for (int i = 0; i < 4; ++i)
    {
        // What is nearly clear hardly shows its colour.
        const int d = (i < 3 ? a[size_t(i)] * a[3] - b[size_t(i)] * b[3] : (a[3] - b[3]) * 128) / 128;
        sum += d * d;
    }
    return sum;
}

inline Palette share(const std::array<Colour, 256> &before, const std::vector<uint8_t> &picture, const Image &art, int wanted)
{
    Palette out;
    out.colours = before;
    std::array<int, 256> count{};
    for (const uint8_t index : picture)
        ++count[index];
    std::array<bool, 256> gone{};
    for (int i = 0; i < 256; ++i)
        out.remap[size_t(i)] = uint8_t(i);
    int clear = -1;
    for (int i = 0; i < 256 && clear < 0; ++i)
        if (before[size_t(i)][3] == 0u && count[size_t(i)] > 0)
            clear = i;
    std::vector<int> freed;
    while (int(freed.size()) < wanted)
    {
        int from = -1, to = -1;
        double best = 1e30;
        for (int a = 0; a < 256; ++a)
        {
            if (gone[size_t(a)] || a == clear)
                continue;
            for (int b = 0; b < 256; ++b)
            {
                if (a == b || gone[size_t(b)] || count[size_t(b)] < count[size_t(a)])
                    continue;
                if (count[size_t(b)] == count[size_t(a)] && b < a)
                    continue;
                const int step = distance(before[size_t(a)], before[size_t(b)]);
                const double cost = double(step) * step * std::sqrt(double(count[size_t(a)]));
                if (cost < best)
                {
                    best = cost;
                    from = a;
                    to = b;
                }
            }
        }
        if (from < 0)
            break;
        out.worst = std::max(out.worst, count[size_t(from)] ? distance(before[size_t(from)], before[size_t(to)]) : 0);
        gone[size_t(from)] = true;
        count[size_t(to)] += count[size_t(from)];
        freed.push_back(from);
        for (uint8_t &index : out.remap)
            if (index == from)
                index = uint8_t(to);
    }
    // The sheet's colours in groups, split where they differ most (median cut).
    std::vector<Colour> all;
    for (const Colour &c : art.at)
        if (c[3] != 0u)
            all.push_back(c);
    std::vector<std::pair<size_t, size_t>> groups;
    if (!all.empty())
        groups.push_back({0u, all.size()});
    while (groups.size() < freed.size())
    {
        size_t pick = groups.size();
        int channel = 0;
        double most = 0.0;
        for (size_t g = 0; g < groups.size(); ++g)
            for (int i = 0; i < 4; ++i)
            {
                double mean = 0.0, spread = 0.0;
                for (size_t k = groups[g].first; k < groups[g].second; ++k)
                    mean += all[k][size_t(i)];
                mean /= double(groups[g].second - groups[g].first);
                for (size_t k = groups[g].first; k < groups[g].second; ++k)
                    spread += (all[k][size_t(i)] - mean) * (all[k][size_t(i)] - mean);
                if (spread > most)
                {
                    most = spread;
                    pick = g;
                    channel = i;
                }
            }
        if (pick == groups.size())
            break;
        const auto [first, last] = groups[pick];
        std::sort(all.begin() + long(first), all.begin() + long(last),
                  [channel](const Colour &a, const Colour &b) { return a[size_t(channel)] < b[size_t(channel)]; });
        double mean = 0.0;
        for (size_t k = first; k < last; ++k)
            mean += all[k][size_t(channel)];
        mean /= double(last - first);
        size_t middle = first;
        while (middle < last && all[middle][size_t(channel)] <= mean)
            ++middle;
        middle = std::clamp(middle, first + 1u, last - 1u);
        groups[pick] = {first, middle};
        groups.push_back({middle, last});
    }
    for (size_t g = 0; g < groups.size(); ++g)
    {
        uint64_t sum[4] = {};
        for (size_t k = groups[g].first; k < groups[g].second; ++k)
            for (int i = 0; i < 4; ++i)
                sum[i] += all[k][size_t(i)];
        const uint64_t n = groups[g].second - groups[g].first;
        Colour &c = out.colours[size_t(freed[g])];
        for (int i = 0; i < 4; ++i)
            c[size_t(i)] = uint8_t((sum[i] + n / 2u) / n);
    }
    out.sheet.reserve(art.at.size());
    for (const Colour &c : art.at)
    {
        int best = clear < 0 ? 0 : clear, least = 1 << 30;
        if (c[3] != 0u)
            for (size_t g = 0; g < groups.size(); ++g)
                if (const int step = distance(c, out.colours[size_t(freed[g])]); step < least)
                {
                    least = step;
                    best = freed[g];
                }
        out.sheet.push_back(uint8_t(best));
    }
    return out;
}

// An 8-bit picture's texel in the order the PS2 keeps it, and a palette's entry.
inline size_t swizzled(int x, int y, int width)
{
    const int block = (y & ~15) * width + (x & ~15) * 2;
    const int swap = (((y + 2) >> 2) & 1) * 4;
    const int row = (((y & ~3) >> 1) + (y & 1)) & 7;
    return size_t(block + row * width * 2 + ((x + swap) & 7) * 4 + ((y >> 1) & 1) + ((x >> 2) & 2));
}
inline size_t clutEntry(size_t index)
{
    return (index & 0xE7u) | ((index & 8u) << 1) | ((index & 16u) >> 1);
}

} // namespace rg::menurowart
