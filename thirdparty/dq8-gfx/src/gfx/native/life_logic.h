#pragma once

// Life in the air (Rogue Galaxy: added; "sky_life" at its highest): a few birds high over open
// places, butterflies over the grass, motes in the sun. Each one's way is worked out from the
// time and its number alone, so nothing is kept, and a picture drawn twice has them in one place.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "grass_logic.h"

namespace dq8::gfx::native::logic
{

struct Flyer
{
    float at[3];
    float size;      // half its span
    float way[2];    // which way it goes, along the ground
    float beat;      // its wings: -1 down to 1 up
    float strength;  // 0 to 1: coming in and going out
    uint8_t colour[4]; // a: what it is, FlyerKind
};
static_assert(sizeof(Flyer) == 36u, "tightly packed, the life shader's input");
enum FlyerKind : uint8_t { kBird = 0, kButterfly = 1, kMote = 2, kFallingLeaf = 3, kSandGrain = 4, kSpark = 5,
                            // The living world's (living_logic.h).
                            kPuff = 6, kGlowing = 7, kDrop = 8, kRing = 9, kLeaper = 10, kScurrier = 11, kPerched = 12, kDragonfly = 13 };
constexpr size_t kMostFlyers = 3000u;

inline float rising(float low, float high, float x)
{
    const float t = std::clamp((x - low) / (high - low), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Whose: `high` times as high over the place, and its `colour` (none: dark).
struct BirdKind
{
    float high = 1.0f, size = 1.0f;
    uint8_t colour[3] = {0, 0, 0};
};

// Flocks of three to six, each round its own part of the sky; most parts have none. `base`: a height
// that stays while the party is in the place. `many`: times how many.
inline void birds(const float eye[3], float base, double seconds, float many, std::vector<Flyer> &out, const BirdKind &kind = {})
{
    constexpr float kPart = 3400.0f;
    const int32_t cx = int32_t(std::floor(eye[0] / kPart)), cz = int32_t(std::floor(eye[2] / kPart));
    for (int32_t x = cx - 1; x <= cx + 1; ++x)
        for (int32_t z = cz - 1; z <= cz + 1; ++z)
        {
            if (spotNumber(x, z, 21u) > 0.45f * many)
                continue;
            const uint32_t count = 3u + spotHash(x, z, 22u) % 4u;
            const float turn = spotNumber(x, z, 23u) < 0.5f ? 1.0f : -1.0f, round = 500.0f + 500.0f * spotNumber(x, z, 24u);
            const float high = base + (480.0f + 420.0f * spotNumber(x, z, 25u)) * kind.high;
            const double speed = 95.0 / double(round); // 95 units a second: 17 km/h
            for (uint32_t k = 0; k < count && out.size() < kMostFlyers; ++k)
            {
                const uint32_t own = spotHash(x, z, 40u + k);
                const float late = 0.10f * float(k) + 0.05f * float(own & 255u) / 255.0f, aside = 45.0f * (float(k % 2u) - 0.5f) * float(k) * 0.6f;
                const double angle = std::fmod(seconds * speed, 6.283185307179586) * turn + double(spotNumber(x, z, 26u)) * 6.2831853 - double(late * turn);
                const float r = round + aside + 40.0f * std::sin(float(std::fmod(seconds * 0.21, 6.283185307179586)) + float(k));
                Flyer f{};
                f.at[0] = (float(x) + 0.5f) * kPart + r * float(std::cos(angle));
                f.at[1] = high + 18.0f * std::sin(float(std::fmod(seconds * 0.4, 6.283185307179586)) + float(k) * 1.9f);
                f.at[2] = (float(z) + 0.5f) * kPart + r * float(std::sin(angle));
                f.way[0] = float(-std::sin(angle)) * turn;
                f.way[1] = float(std::cos(angle)) * turn;
                f.size = (11.0f + 3.0f * float(own >> 8 & 255u) / 255.0f) * kind.size;
                // Some beats, then a glide.
                const float phase = float(std::fmod(seconds * 0.35 + double(k) * 0.37, 1.0));
                const float much = rising(0.0f, 0.08f, phase) * (1.0f - rising(0.45f, 0.60f, phase));
                f.beat = 0.18f + much * 0.75f * std::sin(float(std::fmod(seconds * 17.0 + double(k), 6.283185307179586)));
                const float far = std::hypot(f.at[0] - eye[0], f.at[1] - eye[1], f.at[2] - eye[2]);
                f.strength = 1.0f - rising(2600.0f, 3300.0f, far);
                const uint8_t dark = uint8_t(38u + (own >> 16 & 15u));
                f.colour[0] = dark;
                f.colour[1] = uint8_t(dark + 3u);
                f.colour[2] = uint8_t(dark + 10u);
                if (kind.colour[0] != 0u)
                    std::copy_n(kind.colour, 3, f.colour);
                f.colour[3] = kBird;
                if (f.strength > 0.01f)
                    out.push_back(f);
            }
        }
}

// One over a spot of tall grass, wandering a metre or so about it, higher where someone comes.
inline void butterfly(const float spot[3], uint32_t number, const float eye[3], const std::vector<Standing> &standing, double seconds,
                      std::vector<Flyer> &out)
{
    if (out.size() >= kMostFlyers)
        return;
    const auto wave = [&](double each, double by) { return float(std::sin(std::fmod(seconds * each + by * double(number % 97u), 6.283185307179586))); };
    Flyer f{};
    f.at[0] = spot[0] + 16.0f * wave(0.53, 1.7) + 7.0f * wave(1.37, 0.9);
    f.at[2] = spot[2] + 16.0f * wave(0.47, 2.3) + 7.0f * wave(1.19, 1.1);
    f.at[1] = spot[1] + 15.0f + 5.0f * wave(0.81, 0.7) + 1.8f * wave(5.3, 0.3);
    for (const Standing &s : standing)
        if (std::fabs(s.at[1] - spot[1]) < 40.0f)
            f.at[1] += 22.0f * (1.0f - rising(20.0f, 70.0f, std::hypot(s.at[0] - f.at[0], s.at[2] - f.at[2])));
    const float vx = 16.0f * 0.53f * wave(0.53, 1.7) + 0.01f, vz = 16.0f * 0.47f * wave(0.47, 2.3) + 0.01f, length = std::hypot(vx, vz);
    f.way[0] = vx / length;
    f.way[1] = vz / length;
    f.size = 2.1f + 0.6f * float(number >> 5 & 7u) / 7.0f;
    f.beat = 0.35f + 0.6f * wave(26.0, 1.3);
    const float far = std::hypot(f.at[0] - eye[0], f.at[1] - eye[1], f.at[2] - eye[2]);
    f.strength = rising(12.0f, 30.0f, far) * (1.0f - rising(330.0f, 460.0f, far));
    static constexpr uint8_t kColours[4][3] = {{240, 238, 226}, {244, 210, 92}, {236, 142, 60}, {150, 184, 232}};
    std::copy_n(kColours[number % 4u], 3, f.colour);
    f.colour[3] = kButterfly;
    if (f.strength > 0.01f)
        out.push_back(f);
}

// Motes in the sun, one to a block of air of 3 m, some blocks none.
inline void motes(const float eye[3], double seconds, float many, std::vector<Flyer> &out)
{
    constexpr float kBlock = 40.0f;
    const int32_t c[3] = {int32_t(std::floor(eye[0] / kBlock)), int32_t(std::floor(eye[1] / kBlock)), int32_t(std::floor(eye[2] / kBlock))};
    for (int32_t x = c[0] - 4; x <= c[0] + 4; ++x)
        for (int32_t y = c[1] - 2; y <= c[1] + 2; ++y)
            for (int32_t z = c[2] - 4; z <= c[2] + 4; ++z)
            {
                const uint32_t own = spotHash(x, z, 100u + uint32_t(y) * 31u);
                if (float(own & 255u) / 255.0f > 0.40f * many || out.size() >= kMostFlyers)
                    continue;
                const auto wave = [&](double each, uint32_t by) {
                    return float(std::sin(std::fmod(seconds * each + double(own >> by & 63u), 6.283185307179586)));
                };
                Flyer f{};
                f.at[0] = (float(x) + 0.5f) * kBlock + 24.0f * wave(0.11, 8u);
                f.at[1] = (float(y) + 0.5f) * kBlock + 20.0f * wave(0.07, 14u);
                f.at[2] = (float(z) + 0.5f) * kBlock + 24.0f * wave(0.09, 20u);
                const float far = std::hypot(f.at[0] - eye[0], f.at[1] - eye[1], f.at[2] - eye[2]);
                f.size = 0.11f;
                f.way[0] = 1.0f;
                f.strength = 0.42f * rising(20.0f, 50.0f, far) * (1.0f - rising(110.0f, 175.0f, far));
                f.colour[0] = 255;
                f.colour[1] = 246;
                f.colour[2] = 220;
                f.colour[3] = kMote;
                out.push_back(f); // an unseen one too: each keeps its place in the row
            }
}

// Leaves coming down, one to a column of air 6 m wide, some columns none: each falls 10 m, swaying
// and turning, and starts over, out of sight at both ends. `colour`: the green of the place.
inline void fallingLeaves(const float eye[3], const uint8_t colour[3], double seconds, float many, std::vector<Flyer> &out)
{
    constexpr float kColumn = 75.0f, kFall = 200.0f;
    const int32_t cx = int32_t(std::floor(eye[0] / kColumn)), cz = int32_t(std::floor(eye[2] / kColumn));
    for (int32_t x = cx - 6; x <= cx + 6; ++x)
        for (int32_t z = cz - 6; z <= cz + 6; ++z)
        {
            const uint32_t own = spotHash(x, z, 300u);
            if (float(own & 255u) / 255.0f > 0.42f * many || out.size() >= kMostFlyers)
                continue;
            const auto wave = [&](double each, uint32_t by) { return float(std::sin(std::fmod(seconds * each + double(own >> by & 63u), 6.283185307179586))); };
            const float gone = float(std::fmod(seconds / (13.0 + double(own >> 8 & 7u)) + double(own >> 12 & 255u) / 255.0, 1.0));
            Flyer f{};
            f.at[0] = (float(x) + spotNumber(x, z, 301u)) * kColumn + 14.0f * wave(1.1, 8u) + 40.0f * gone;
            // In the 10 m about the eye, whatever its height.
            f.at[1] = float(own >> 4 & 255u) - kFall * gone;
            f.at[1] += kFall * std::floor((eye[1] + 0.5f * kFall - f.at[1]) / kFall) + 3.0f * wave(2.2, 8u);
            f.at[2] = (float(z) + spotNumber(x, z, 302u)) * kColumn + 14.0f * wave(0.9, 14u) + 30.0f * gone;
            const double turn = std::fmod(seconds * 1.7 + double(own >> 20 & 63u), 6.283185307179586);
            f.way[0] = float(std::cos(turn));
            f.way[1] = float(std::sin(turn));
            f.beat = 0.8f * wave(2.6, 20u);
            f.size = 1.9f + 0.9f * float(own >> 24 & 7u) / 7.0f;
            const float far = std::hypot(f.at[0] - eye[0], f.at[1] - eye[1], f.at[2] - eye[2]);
            f.strength = rising(0.0f, 0.06f, gone) * (1.0f - rising(0.90f, 1.0f, gone)) * rising(25.0f, 60.0f, far) * (1.0f - rising(360.0f, 470.0f, far)) *
                         (1.0f - rising(65.0f, 95.0f, std::fabs(f.at[1] - eye[1])));
            // One in three is dry.
            const bool dry = own >> 27 == 0u || (own >> 27) % 3u == 0u;
            f.colour[0] = uint8_t(std::min(int(colour[0]) + (dry ? 70 : 20), 235));
            f.colour[1] = uint8_t(std::min(int(colour[1]) + (dry ? 25 : 25), 235));
            f.colour[2] = uint8_t(int(colour[2]) * 4 / 5);
            f.colour[3] = kFallingLeaf;
            if (f.strength > 0.01f)
                out.push_back(f);
        }
}

// Sand in the wind, one short streak to a block of air of 2 m, coming in gusts.
inline void blownSand(const float eye[3], double seconds, float many, std::vector<Flyer> &out)
{
    constexpr float kBlock = 44.0f, kSpeed = 95.0f;
    const float wind[2] = {0.8f, 0.6f};
    // The blocks go with the wind, and start over far behind.
    const double gone = std::fmod(seconds * double(kSpeed), double(kBlock) * 4096.0);
    const float from[3] = {eye[0] - wind[0] * float(gone), eye[1] - 22.0f, eye[2] - wind[1] * float(gone)};
    const int32_t c[3] = {int32_t(std::floor(from[0] / kBlock)), int32_t(std::floor(from[1] / kBlock)), int32_t(std::floor(from[2] / kBlock))};
    const float gust = 0.35f + 0.65f * rising(-0.5f, 0.9f, float(std::sin(std::fmod(seconds * 0.43, 6.283185307179586)) + 0.5 * std::sin(std::fmod(seconds * 0.97, 6.283185307179586))));
    for (int32_t x = c[0] - 5; x <= c[0] + 5; ++x)
        for (int32_t y = c[1] - 2; y <= c[1] + 2; ++y)
            for (int32_t z = c[2] - 5; z <= c[2] + 5; ++z)
            {
                const uint32_t own = spotHash(x, z, 400u + uint32_t(y) * 37u);
                if (float(own & 255u) / 255.0f > 0.55f * many || out.size() >= kMostFlyers)
                    continue;
                Flyer f{};
                f.at[0] = (float(x) + float(own >> 8 & 255u) / 255.0f) * kBlock + wind[0] * float(gone);
                f.at[1] = (float(y) + float(own >> 16 & 255u) / 255.0f) * kBlock + 22.0f + 4.0f * float(std::sin(std::fmod(seconds * 1.9 + double(own >> 24), 6.283185307179586)));
                f.at[2] = (float(z) + float(own >> 24) / 255.0f) * kBlock + wind[1] * float(gone);
                f.way[0] = wind[0];
                f.way[1] = wind[1];
                f.size = 0.10f;
                const float far = std::hypot(f.at[0] - eye[0], f.at[1] - eye[1], f.at[2] - eye[2]);
                f.strength = 0.42f * gust * rising(18.0f, 45.0f, far) * (1.0f - rising(150.0f, 215.0f, far));
                f.colour[0] = 236;
                f.colour[1] = 208;
                f.colour[2] = 150;
                f.colour[3] = kSandGrain;
                if (f.strength > 0.01f)
                    out.push_back(f);
            }
}

// Sparks over a fire: each goes up winding, dims and starts over. `much`: 1 a torch.
inline void sparks(const float fire[3], float much, uint32_t which, double seconds, std::vector<Flyer> &out)
{
    const int count = int(std::clamp(9.0f * much, 0.0f, 26.0f));
    for (int k = 0; k < count && out.size() < kMostFlyers; ++k)
    {
        const uint32_t own = spotHash(int32_t(which), k, 500u);
        const double life = 1.5 + 1.6 * double(own & 255u) / 255.0, turns = seconds / life + double(own >> 8 & 255u) / 255.0;
        const float gone = float(turns - std::floor(turns));
        // Another way each time round.
        const uint32_t now = spotHash(int32_t(std::fmod(std::floor(turns), 65536.0)), k, 501u + which);
        const float way = 6.2831853f * float(now & 255u) / 255.0f, out_ = 5.0f * float(now >> 8 & 255u) / 255.0f;
        Flyer f{};
        f.at[0] = fire[0] + std::cos(way) * (out_ + 9.0f * gone) + 2.5f * std::sin(gone * 9.0f + way);
        f.at[1] = fire[1] + 2.0f + (34.0f + 30.0f * float(now >> 16 & 255u) / 255.0f) * gone * std::sqrt(std::clamp(much, 0.6f, 1.8f));
        f.at[2] = fire[2] + std::sin(way) * (out_ + 9.0f * gone) + 2.5f * std::cos(gone * 8.0f + way);
        f.way[0] = 1.0f;
        f.size = 0.16f + 0.10f * float(now >> 24 & 7u) / 7.0f;
        f.strength = 0.95f * rising(0.0f, 0.08f, gone) * (1.0f - rising(0.45f, 1.0f, gone));
        f.colour[0] = 255;
        f.colour[1] = uint8_t(205.0f - 100.0f * gone);
        f.colour[2] = uint8_t(110.0f - 80.0f * gone);
        f.colour[3] = kSpark;
        if (f.strength > 0.01f)
            out.push_back(f);
    }
}

} // namespace dq8::gfx::native::logic
