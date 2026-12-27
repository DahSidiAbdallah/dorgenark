#pragma once

// Smaller copies of the scenery's textures (Rogue Galaxy: added; effects_mipmaps): far off, many
// texels fall into one pixel, and the picture took one of them, another at every step of the
// camera, so floors and leaves blinked. From a copy of the right size it takes their mean. The
// game's textures are numbers into a palette, which have no mean: the colours are looked up once
// here, and the draw reads those, with the GPU's own filtering in place of the shader's by hand
// (a palette is four reads and four more a tap).
//
// Halved by squares of four, never past their sides: many of the game's pictures hold several
// parts side by side, and a wider filter would mix them.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace dq8::gfx::native::logic
{

// An eighth of the size at the smallest: beyond, the parts of a sheet run into each other.
constexpr uint32_t kSmallerCopies = 3u;

inline uint32_t mipLevels(uint32_t width, uint32_t height)
{
    uint32_t levels = 1u;
    while (levels <= kSmallerCopies && std::min(width, height) >> levels >= 4u)
        ++levels;
    return levels;
}

// The colours of an Index8 picture. An index past the palette's end is its last, as the shader has it.
inline std::vector<uint8_t> colouredIn(const uint8_t *indices, size_t count, const uint8_t *palette, uint32_t entries)
{
    std::vector<uint8_t> out(count * 4u);
    uint32_t table[256] = {};
    for (uint32_t i = 0; i < 256u && entries != 0u; ++i)
        std::copy_n(palette + std::min(i, entries - 1u) * 4u, 4u, reinterpret_cast<uint8_t *>(table + i));
    for (size_t i = 0; i < count; ++i)
        std::copy_n(reinterpret_cast<const uint8_t *>(table + indices[i]), 4u, out.data() + i * 4u);
    return out;
}

// Half as wide and high: each texel the mean of four, a hole's colour not counted.
inline std::vector<uint8_t> halved(const std::vector<uint8_t> &from, uint32_t width, uint32_t height)
{
    const uint32_t w = std::max(width / 2u, 1u), h = std::max(height / 2u, 1u);
    std::vector<uint8_t> out(size_t(w) * h * 4u);
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x)
        {
            uint32_t sum[4] = {}, plain[3] = {};
            for (uint32_t k = 0; k < 4u; ++k)
            {
                const uint32_t fx = std::min(x * 2u + (k & 1u), width - 1u), fy = std::min(y * 2u + (k >> 1u), height - 1u);
                const uint8_t *t = from.data() + (size_t(fy) * width + fx) * 4u;
                for (int i = 0; i < 3; ++i)
                {
                    sum[i] += uint32_t(t[i]) * t[3];
                    plain[i] += t[i];
                }
                sum[3] += t[3];
            }
            uint8_t *to = out.data() + (size_t(y) * w + x) * 4u;
            for (int i = 0; i < 3; ++i)
                to[i] = uint8_t(sum[3] ? (sum[i] + sum[3] / 2u) / sum[3] : (plain[i] + 2u) / 4u);
            to[3] = uint8_t((sum[3] + 2u) / 4u);
        }
    return out;
}

// How much of a picture passes an alpha test of "at least `least`", its alphas times `by`.
inline float covered(const std::vector<uint8_t> &rgba, uint32_t least, float by)
{
    size_t in = 0u;
    const size_t count = rgba.size() / 4u;
    for (size_t i = 0; i < count; ++i)
        in += float(rgba[i * 4u + 3u]) * by >= float(least);
    return count ? float(in) / float(count) : 0.0f;
}

// Leaves and fences thin out as they get smaller: a smaller copy's alphas times what lets as much
// of it through the test as of the whole one, none past `most`.
inline void keepCovered(std::vector<uint8_t> &rgba, float whole, uint32_t least, uint32_t most)
{
    if (least == 0u || whole <= 0.0f || whole >= 1.0f)
        return;
    float low = 0.25f, high = 4.0f;
    for (int i = 0; i < 9; ++i)
    {
        const float middle = 0.5f * (low + high);
        (covered(rgba, least, middle) < whole ? low : high) = middle;
    }
    for (size_t i = 3u; i < rgba.size(); i += 4u)
        rgba[i] = uint8_t(std::min(std::lround(float(rgba[i]) * high), long(most)));
}

// The picture and its smaller copies, the largest first. `least`: what its alpha test lets
// through, 0 for no test; `most`: its largest alpha.
inline std::vector<std::vector<uint8_t>> withSmaller(std::vector<uint8_t> rgba, uint32_t width, uint32_t height,
                                                     uint32_t least, uint32_t most)
{
    const uint32_t levels = mipLevels(width, height);
    const float whole = least != 0u ? covered(rgba, least, 1.0f) : 1.0f;
    std::vector<std::vector<uint8_t>> out;
    out.push_back(std::move(rgba));
    std::vector<uint8_t> next;
    for (uint32_t level = 1u; level < levels; ++level)
    {
        // Each from the one before as it was averaged, not as its alphas were raised.
        next = halved(level == 1u ? out[0] : next, std::max(width >> (level - 1u), 1u), std::max(height >> (level - 1u), 1u));
        out.push_back(next);
        keepCovered(out.back(), whole, least, most);
    }
    return out;
}

// Which palettes a picture has its copies made under. The game changes some every few frames (a
// sign that blinks): each change would be a new set of copies, so such a picture gets none more.
constexpr uint32_t kMostPalettes = 12u;

} // namespace dq8::gfx::native::logic
