#pragma once

// The scene recording's small pieces (scene_record.h), kept apart so the tests can reach them.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace dq8::gfx::record::logic
{

// How long a recording runs if Home is not pressed again: 15 seconds at 60 frames a second.
constexpr uint32_t kMostFrames = 900u;
// The effects' own pictures are taken every this many frames (4 a second).
constexpr uint32_t kPictureEvery = 15u;
// The widest a saved picture is: larger ones are shrunk by whole steps, which keeps the size of a
// recording sane and is enough to line a frame up with what was seen.
constexpr uint32_t kPictureWidest = 640u;

inline bool pictureDue(uint32_t frame)
{
    return frame % kPictureEvery == 0u;
}

// A hash of bytes (FNV-1a, 64 bits), to store each piece of geometry once.
inline uint64_t hashBytes(const void *data, size_t bytes, uint64_t seed = 0xcbf29ce484222325ull)
{
    const auto *p = static_cast<const uint8_t *>(data);
    uint64_t h = seed;
    for (size_t i = 0; i < bytes; ++i)
        h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

// The whole step by which a picture `width` wide is shrunk to at most kPictureWidest.
inline uint32_t shrinkStep(uint32_t width)
{
    uint32_t step = 1u;
    while (width / step > kPictureWidest)
        ++step;
    return step;
}

// RGBA shrunk by `step` each way, each pixel the average of its square (the edge squares may be
// smaller). `outW` and `outH` receive the new size.
inline std::vector<uint8_t> shrink(const uint8_t *rgba, uint32_t width, uint32_t height, uint32_t step,
                                   uint32_t &outW, uint32_t &outH)
{
    step = step == 0u ? 1u : step;
    outW = (width + step - 1u) / step;
    outH = (height + step - 1u) / step;
    std::vector<uint8_t> out(size_t(outW) * outH * 4u);
    for (uint32_t y = 0; y < outH; ++y)
        for (uint32_t x = 0; x < outW; ++x)
        {
            uint32_t sum[4] = {}, count = 0u;
            for (uint32_t dy = 0; dy < step && y * step + dy < height; ++dy)
                for (uint32_t dx = 0; dx < step && x * step + dx < width; ++dx)
                {
                    const uint8_t *p = rgba + (size_t(y * step + dy) * width + (x * step + dx)) * 4u;
                    for (int c = 0; c < 4; ++c)
                        sum[c] += p[c];
                    ++count;
                }
            uint8_t *q = out.data() + (size_t(y) * outW + x) * 4u;
            for (int c = 0; c < 4; ++c)
                q[c] = uint8_t((sum[c] + count / 2u) / count);
        }
    return out;
}

// A 32-bit BMP of RGBA pixels (alpha kept: the effects keep numbers in it), rows top first.
inline std::vector<uint8_t> bmp(const uint8_t *rgba, uint32_t width, uint32_t height)
{
    constexpr uint32_t kHead = 14u + 40u;
    const uint32_t pixels = width * height * 4u;
    std::vector<uint8_t> out(kHead + pixels);
    const auto put16 = [&](size_t at, uint16_t v) { std::memcpy(out.data() + at, &v, 2); };
    const auto put32 = [&](size_t at, uint32_t v) { std::memcpy(out.data() + at, &v, 4); };
    out[0] = 'B';
    out[1] = 'M';
    put32(2, kHead + pixels);
    put32(10, kHead);
    put32(14, 40u);
    put32(18, width);
    put32(22, uint32_t(-int32_t(height))); // negative: top row first
    put16(26, 1u);
    put16(28, 32u);
    put32(34, pixels);
    for (size_t i = 0; i < size_t(width) * height; ++i)
    {
        const uint8_t *p = rgba + i * 4u;
        uint8_t *q = out.data() + kHead + i * 4u;
        q[0] = p[2];
        q[1] = p[1];
        q[2] = p[0];
        q[3] = p[3];
    }
    return out;
}

// A number for the recording's JSON lines: never nan or inf, which JSON has no word for.
inline void number(std::string &out, double v)
{
    if (!std::isfinite(v))
        v = 0.0;
    char text[32];
    std::snprintf(text, sizeof(text), "%.7g", v);
    out += text;
}

inline void numbers(std::string &out, const float *v, size_t count)
{
    out += '[';
    for (size_t i = 0; i < count; ++i)
    {
        if (i)
            out += ',';
        number(out, v[i]);
    }
    out += ']';
}

inline void hex(std::string &out, uint64_t v)
{
    char text[24];
    std::snprintf(text, sizeof(text), "\"%016llx\"", static_cast<unsigned long long>(v));
    out += text;
}

} // namespace dq8::gfx::record::logic
