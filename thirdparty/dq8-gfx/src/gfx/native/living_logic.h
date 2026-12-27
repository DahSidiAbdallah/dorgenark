#pragma once

// The living world (Rogue Galaxy: added; "living_world"): what each region and dungeon has of its
// own in the air, on its ground and in its light. Steam over Vedan's grates, wisps in the labyrinth,
// gulls and jumping fish at Salgin. moodOf() is the list; the rest are the ways of what it names,
// each worked out from the time and its number alone, as in life_logic.h. All of it goes with the
// one wind, and what gives no light of its own takes the place's.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "life_logic.h"

namespace dq8::gfx::native::logic
{

enum Touch : uint32_t
{
    kGulls = 1u << 0,
    kFish = 1u << 1,
    kDustDevils = 1u << 2,
    kLizards = 1u << 3,
    kSandfall = 1u << 4,
    kFluff = 1u << 5,
    kWisps = 1u << 6,      // cold lights that wander, and light who is near
    kFireflies = 1u << 7,  // at night, or where no sun comes
    kDragonflies = 1u << 8,
    kSpray = 1u << 9,
    kPollen = 1u << 10,
    kEmbers = 1u << 11,
    kBats = 1u << 12,
    kPetals = 1u << 13,
    kPigeons = 1u << 14,   // on the ground, and up when someone comes
    kSteam = 1u << 15,
    kWorkSparks = 1u << 16,
    kDrips = 1u << 17,
    kRats = 1u << 18,
    kCrows = 1u << 19,
    kPaper = 1u << 20,
    kMoths = 1u << 21,     // about the lamps
    kGlowSpecks = 1u << 22,
    kSpores = 1u << 23,
    kDust = 1u << 24,      // motes in the place's own colour, `dust`
    kDoves = 1u << 25,
};

struct Mood
{
    int from, to;        // the blocks of the map it is for
    uint32_t touches;
    uint8_t dust[3];
    float mist;          // how thick it lies on the floor
    uint8_t mistColour[3];
    float tint[3];       // what its light is times
};

// The first that holds a block is its; the last is for all others.
inline constexpr Mood kMoods[] = {
    {113, 113, kDust | kMoths, {255, 236, 200}, 0.0f, {}, {1.0f, 1.0f, 1.0f}},
    // Rosa: Salgin, its port and shops.
    {1101, 1122, kGulls | kFish | kDust, {255, 238, 200}, 0.0f, {}, {1.02f, 1.0f, 0.98f}},
    {1123, 1136, kDustDevils | kLizards, {}, 0.0f, {}, {1.02f, 1.0f, 0.97f}},
    {1137, 1137, kSandfall | kLizards | kDust, {240, 210, 150}, 0.16f, {196, 160, 108}, {1.03f, 1.0f, 0.96f}},
    {1301, 1301, kSandfall | kLizards | kDust, {240, 210, 150}, 0.16f, {196, 160, 108}, {1.03f, 1.0f, 0.96f}},
    {1139, 1139, kFluff | kFireflies, {}, 0.0f, {}, {1.0f, 1.01f, 0.98f}},
    {1140, 1166, kWisps | kGlowSpecks | kBats, {150, 160, 255}, 0.55f, {118, 116, 178}, {0.97f, 0.97f, 1.05f}},
    {1507, 1509, kDust | kMoths, {255, 240, 205}, 0.0f, {}, {1.02f, 1.0f, 0.97f}},
    {1500, 1600, kDust | kMoths, {255, 232, 186}, 0.0f, {}, {1.02f, 1.0f, 0.97f}},
    // Juraika: the waterfalls, the jungle king's forest and castle, the jungle.
    {2144, 2151, kSpray | kDragonflies, {}, 0.20f, {190, 206, 212}, {0.99f, 1.0f, 1.01f}},
    {2154, 2173, kPollen | kFireflies, {226, 236, 150}, 0.10f, {150, 176, 138}, {1.0f, 1.01f, 0.98f}},
    {2176, 2186, kEmbers | kBats | kDust, {214, 190, 160}, 0.32f, {128, 104, 86}, {1.04f, 0.99f, 0.94f}},
    {2193, 2194, kSpray | kDragonflies, {}, 0.20f, {190, 206, 212}, {0.99f, 1.0f, 1.01f}},
    {2507, 2507, kSpray | kDragonflies, {}, 0.20f, {190, 206, 212}, {0.99f, 1.0f, 1.01f}},
    {2101, 2188, kDragonflies | kFireflies, {}, 0.12f, {148, 174, 140}, {1.0f, 1.01f, 0.98f}},
    {2501, 2505, kDragonflies | kFireflies | kMoths, {}, 0.0f, {}, {1.02f, 1.0f, 0.97f}},
    // Zerard: its streets, the prison, the factory and the airship bay, the towers.
    {4011, 4024, kPetals | kPigeons, {}, 0.0f, {}, {0.99f, 1.0f, 1.02f}},
    {4100, 4104, kPetals | kPigeons, {}, 0.0f, {}, {0.99f, 1.0f, 1.02f}},
    {4503, 4503, kSteam | kWorkSparks | kDust, {206, 214, 224}, 0.10f, {150, 156, 166}, {0.99f, 1.0f, 1.02f}},
    {4505, 4506, kDrips | kRats | kBats, {}, 0.35f, {96, 112, 118}, {0.97f, 1.0f, 1.02f}},
    {4507, 4509, kSteam | kWorkSparks | kDust, {214, 218, 226}, 0.0f, {}, {0.99f, 1.0f, 1.02f}},
    {4516, 4517, kDrips | kRats | kBats, {}, 0.35f, {96, 112, 118}, {0.97f, 1.0f, 1.02f}},
    {4518, 4600, kSteam | kWorkSparks | kDust, {206, 214, 224}, 0.10f, {150, 156, 166}, {0.99f, 1.0f, 1.02f}},
    {4761, 4764, kSteam | kWorkSparks | kDust, {206, 214, 224}, 0.10f, {150, 156, 166}, {0.99f, 1.0f, 1.02f}},
    {4501, 4504, kDust | kMoths, {255, 240, 210}, 0.0f, {}, {1.02f, 1.0f, 0.97f}},
    {8600, 8799, kDrips | kRats | kBats, {}, 0.35f, {96, 112, 118}, {0.97f, 1.0f, 1.02f}},
    {8502, 8534, kCrows | kDust, {255, 246, 222}, 0.14f, {186, 178, 150}, {1.01f, 1.0f, 0.98f}},
    // Vedan: the airport, Myna and its shops, the coal mine, the ruins under it.
    {5502, 5504, kSteam | kMoths | kPaper, {}, 0.0f, {}, {0.99f, 1.01f, 0.99f}},
    {5102, 5121, kSteam | kMoths | kPaper | kRats, {}, 0.10f, {112, 132, 122}, {0.98f, 1.01f, 1.0f}},
    {5301, 5310, kDust | kMoths, {230, 214, 186}, 0.0f, {}, {1.01f, 1.0f, 0.98f}},
    {15104, 15119, kDust | kBats | kDrips | kMoths, {150, 140, 128}, 0.25f, {92, 82, 72}, {1.03f, 1.0f, 0.95f}},
    {5401, 5407, kEmbers | kSandfall | kRats, {}, 0.30f, {112, 98, 82}, {1.03f, 1.0f, 0.95f}},
    {5408, 5416, kDrips | kGlowSpecks | kBats, {110, 240, 226}, 0.50f, {82, 122, 126}, {0.95f, 1.0f, 1.05f}},
    // Mariglenn: the forest, the castle and its town, the ruins.
    {611, 618, kPollen | kFireflies | kFluff, {244, 232, 150}, 0.10f, {176, 190, 150}, {1.01f, 1.01f, 0.98f}},
    {771, 776, kDust | kPetals | kDoves, {255, 226, 150}, 0.0f, {}, {1.02f, 1.0f, 0.98f}},
    {623, 681, kSpores | kCrows, {}, 0.25f, {134, 88, 84}, {1.03f, 0.98f, 0.96f}},
    {3010, 3199, kDust, {190, 214, 255}, 0.10f, {150, 166, 190}, {0.99f, 1.0f, 1.01f}},
    {0, 0, 0u, {}, 0.0f, {}, {1.0f, 1.0f, 1.0f}},
};
inline const Mood &moodOf(int block)
{
    for (const Mood &m : kMoods)
        if (block >= m.from && block <= m.to)
            return m;
    return kMoods[sizeof(kMoods) / sizeof(kMoods[0]) - 1u];
}

// What of a mood is there now: some only under the open sky by day or by night, animals not in a
// story scene, and the more the higher the setting (1 Low to 4 Ultra).
struct Hour
{
    bool open = false;  // under the open sky
    bool night = false; // and no sun
    bool scene = false; // a story scene
};
inline uint32_t touchesNow(const Mood &m, int level, const Hour &now)
{
    if (level <= 0)
        return 0u;
    uint32_t out = m.touches;
    const uint32_t animals = kGulls | kFish | kLizards | kBats | kPigeons | kDoves | kRats | kCrows | kDragonflies;
    if (!now.open)
        out &= ~(kGulls | kDustDevils | kFluff | kPetals | kPigeons | kDoves | kCrows | kPaper);
    if (now.open && !now.night)
        out &= ~uint32_t(kFireflies | kMoths);
    if (now.open)
        out &= ~kDust; // the sun's own motes are there (life_logic.h)
    if (now.night)
        out &= ~(kGulls | kPigeons | kDoves | kCrows | kLizards | kDragonflies | kFluff);
    if (now.scene)
        out &= ~animals;
    if (level < 2)
        out &= ~(animals | kSteam | kWorkSparks | kDrips | kSandfall | kDustDevils | kMoths);
    if (level < 3)
        out &= ~uint32_t(kWisps);
    return out;
}
inline float livingMany(int level) { return level <= 1 ? 0.6f : level == 2 ? 0.8f : level == 3 ? 1.0f : 1.6f; }
inline float mistOf(const Mood &m, int level) { return level <= 1 ? 0.0f : m.mist * (level == 2 ? 0.7f : level == 3 ? 1.0f : 1.15f); }

// The one wind: which way, and how strongly now (blownSand's gusts).
inline constexpr float kWindWay[2] = {0.8f, 0.6f};
inline double turnsOf(double x) { return std::fmod(x, 6.283185307179586); }
inline float gustNow(double seconds)
{
    return 0.35f + 0.65f * rising(-0.5f, 0.9f, float(std::sin(turnsOf(seconds * 0.43)) + 0.5 * std::sin(turnsOf(seconds * 0.97))));
}
inline float part(uint32_t h, uint32_t by) { return float(h >> by & 255u) / 255.0f; }
inline uint8_t shadeOf(float c, float light) { return uint8_t(std::clamp(c * light, 0.0f, 255.0f)); }
inline void paint(Flyer &f, float r, float g, float b, const float light[3], FlyerKind kind)
{
    f.colour[0] = shadeOf(r, light[0]);
    f.colour[1] = shadeOf(g, light[1]);
    f.colour[2] = shadeOf(b, light[2]);
    f.colour[3] = kind;
}
inline constexpr float kOwnLight[3] = {1.0f, 1.0f, 1.0f}; // of what glows

// Small things all through the air about the eye, one to some of its blocks, going one way together.
struct Drift
{
    float block;         // a block's side
    int across, up;      // how many each way
    float share;         // of the blocks have one
    float move[3];       // units a second
    float sway;
    float size, strength;
    float near, far;     // where it comes in and where it is gone
    uint8_t colour[3];
    FlyerKind kind;
    uint32_t salt;
    float blink = 0.0f;  // 1: comes and goes, as a firefly
    float low = 0.0f, high = 0.0f; // over the feet, where not both 0
};
inline void adrift(const Drift &d, const float eye[3], float feet, double seconds, float many, const float light[3], std::vector<Flyer> &out)
{
    // The blocks go with it, and start over far behind.
    float gone[3], from[3];
    int32_t c[3];
    for (int i = 0; i < 3; ++i)
    {
        gone[i] = float(std::fmod(seconds * double(d.move[i]), double(d.block) * 4096.0));
        from[i] = eye[i] - gone[i];
        c[i] = int32_t(std::floor(from[i] / d.block));
    }
    for (int32_t x = c[0] - d.across; x <= c[0] + d.across; ++x)
        for (int32_t y = c[1] - d.up; y <= c[1] + d.up; ++y)
            for (int32_t z = c[2] - d.across; z <= c[2] + d.across; ++z)
            {
                const uint32_t own = spotHash(x, z, d.salt + uint32_t(y) * 41u), more = spotHash(z, x, d.salt + 7u + uint32_t(y) * 43u);
                if (part(own, 0u) > d.share * many || out.size() >= kMostFlyers)
                    continue;
                const auto wave = [&](double each, uint32_t by) { return float(std::sin(turnsOf(seconds * each + double(own >> by & 63u)))); };
                Flyer f{};
                f.at[0] = (float(x) + part(own, 8u)) * d.block + gone[0] + d.sway * wave(0.61, 8u);
                f.at[1] = (float(y) + part(own, 16u)) * d.block + gone[1] + 0.6f * d.sway * wave(0.83, 14u);
                f.at[2] = (float(z) + part(own, 24u)) * d.block + gone[2] + d.sway * wave(0.53, 20u);
                const float far = std::hypot(f.at[0] - eye[0], f.at[1] - eye[1], f.at[2] - eye[2]);
                f.strength = d.strength * rising(0.4f * d.near, d.near, far) * (1.0f - rising(0.65f * d.far, d.far, far));
                if (d.low != 0.0f || d.high != 0.0f)
                    f.strength *= rising(d.low - 8.0f, d.low + 4.0f, f.at[1] - feet) * (1.0f - rising(d.high - 10.0f, d.high + 15.0f, f.at[1] - feet));
                // The blocks at the rim come in and go out unseen, the high and low ones too.
                f.strength *= 1.0f - rising((float(d.up) - 0.4f) * d.block, float(d.up) * d.block, std::fabs(f.at[1] - eye[1]));
                if (d.blink > 0.0f)
                    f.strength *= 1.0f - d.blink * (1.0f - rising(0.1f, 0.9f, wave(0.9 + 1.1 * double(part(more, 0u)), 4u)));
                if (f.strength <= 0.01f)
                    continue;
                f.size = d.size * (0.7f + 0.6f * part(more, 8u));
                if (d.kind == kFallingLeaf)
                {
                    const double turn = turnsOf(seconds * 1.6 + double(more >> 16 & 63u));
                    f.way[0] = float(std::cos(turn));
                    f.way[1] = float(std::sin(turn));
                    f.beat = 0.8f * wave(2.4, 20u);
                }
                else
                {
                    f.way[0] = kWindWay[0];
                    f.way[1] = kWindWay[1];
                }
                const float tone = 0.86f + 0.14f * part(more, 24u);
                paint(f, d.colour[0] * tone, d.colour[1] * tone, d.colour[2] * tone, light, d.kind);
                out.push_back(f);
            }
}

// A lamp or a fire near by: what lights the steam and draws the moths.
struct Glow
{
    float at[3];
    float reach;
    float colour[3]; // 0 to 1, times how bright it is now
    bool lamp = false;
};
// The place's light with that of what burns near a spot.
inline void lightAt(const float at[3], const float light[3], const std::vector<Glow> &glows, float out[3])
{
    std::copy_n(light, 3, out);
    for (const Glow &g : glows)
    {
        const float fall = std::clamp(1.0f - std::hypot(at[0] - g.at[0], at[1] - g.at[1], at[2] - g.at[2]) / std::max(g.reach, 1.0f), 0.0f, 1.0f);
        for (int i = 0; i < 3; ++i)
            out[i] += 0.9f * fall * fall * g.colour[i];
    }
}

// A lamp or a grate of the place, found by its picture: pieces side by side are one.
enum GlowKind : uint8_t { kGlowNone = 0, kGlowLamp = 1, kGlowGrate = 2 };
struct Spot
{
    float at[3];
    float size;      // its area
    float colour[3]; // of a lamp
};
inline void addSpot(std::vector<Spot> &all, const float at[3], float area, const float *colour, float within, size_t most)
{
    for (Spot &s : all)
        if (std::fabs(s.at[0] - at[0]) < within && std::fabs(s.at[1] - at[1]) < within && std::fabs(s.at[2] - at[2]) < within)
        {
            const float by = area / std::max(s.size + area, 1.0e-3f);
            for (int i = 0; i < 3; ++i)
            {
                s.at[i] += (at[i] - s.at[i]) * by;
                if (colour)
                    s.colour[i] += (colour[i] - s.colour[i]) * by;
            }
            s.size += area;
            return;
        }
    if (all.size() < most)
        all.push_back({{at[0], at[1], at[2]}, area, {colour ? colour[0] : 0.0f, colour ? colour[1] : 0.0f, colour ? colour[2] : 0.0f}});
}
// Whether a spot of a lamp's picture shines: bright itself, and the game's own light on it bright.
inline bool glows(float r, float g, float b, float lightR, float lightG, float lightB)
{
    const float bright = 0.3f * r + 0.59f * g + 0.11f * b, most = std::max({r, g, b}), lit = std::max({lightR, lightG, lightB});
    return lit > 0.45f && (bright > 0.70f || (most > 0.90f && most - std::min({r, g, b}) > 0.45f));
}

// Steam from a grate: soft puffs, each growing and thinning as it rises and leans with the wind.
// It breathes: hardly any for a while, then more. `open`: whether the wind gets there.
inline void steam(const float spot[3], uint32_t which, const float eye[3], double seconds, float many, bool open, const float light[3],
                  const std::vector<Glow> &glows, std::vector<Flyer> &out)
{
    const float far = std::hypot(spot[0] - eye[0], spot[1] - eye[1], spot[2] - eye[2]);
    const float here = 1.0f - rising(700.0f, 1000.0f, far);
    if (here <= 0.0f)
        return;
    const float breath = 0.40f + 0.60f * rising(-0.5f, 0.6f, float(std::sin(turnsOf(seconds * 0.31 + double(which % 61u)))));
    const float lean = open ? 16.0f * gustNow(seconds) : 3.0f;
    const int count = std::clamp(int(7.0f * many), 4, 11);
    for (int k = 0; k < count && out.size() < kMostFlyers; ++k)
    {
        const double life = 3.4, turns = seconds / life + double(k) / double(count) + double(which % 97u) * 0.131;
        const float gone = float(turns - std::floor(turns));
        const uint32_t now = spotHash(int32_t(std::fmod(std::floor(turns), 65536.0)), k, 700u + which);
        Flyer f{};
        f.at[0] = spot[0] + 5.0f * (part(now, 0u) - 0.5f) + lean * gone * gone * kWindWay[0] + 4.0f * gone * (part(now, 8u) - 0.5f);
        f.at[1] = spot[1] + 1.5f + 46.0f * gone * (1.0f - 0.25f * gone);
        f.at[2] = spot[2] + 5.0f * (part(now, 16u) - 0.5f) + lean * gone * gone * kWindWay[1] + 4.0f * gone * (part(now, 24u) - 0.5f);
        f.size = 4.0f + 14.0f * std::sqrt(gone);
        f.way[0] = part(now, 4u); // which bit of the noise it is, and its turning
        f.way[1] = part(now, 12u);
        f.beat = 0.7f * gone;
        f.strength = 0.50f * here * breath * rising(0.0f, 0.12f, gone) * (1.0f - rising(0.35f, 1.0f, gone));
        float lit[3];
        lightAt(f.at, light, glows, lit);
        paint(f, 206.0f, 210.0f, 214.0f, lit, kPuff);
        if (f.strength > 0.004f)
            out.push_back(f);
    }
}

// Where else it comes up: here and there along the foot of a wall, as from a drain, which is where
// the ground ends or steps to one side and goes on to the other. Always at the same spots.
template <typename Ground, typename Each> inline void drains(const float feet[3], float many, const Ground &ground, Each &&each)
{
    constexpr float kPart = 230.0f, kAside = 26.0f;
    const int32_t cx = int32_t(std::floor(feet[0] / kPart)), cz = int32_t(std::floor(feet[2] / kPart));
    for (int32_t x = cx - 3; x <= cx + 3; ++x)
        for (int32_t z = cz - 3; z <= cz + 3; ++z)
        {
            // A few tries a part: the first at a wall is it.
            const uint32_t own = spotHash(x, z, 960u);
            if (part(own, 0u) > 0.60f * many)
                continue;
            for (int k = 0; k < 6; ++k)
            {
                const uint32_t at = spotHash(x, z, 961u + uint32_t(k));
                float spot[3] = {(float(x) + part(at, 0u)) * kPart, 0.0f, (float(z) + part(at, 8u)) * kPart}, aside = 0.0f;
                if (!ground(spot[0], spot[2], feet[1], spot[1]))
                    continue;
                int stands = 0;
                for (int way = 0; way < 4; ++way)
                    stands += ground(spot[0] + (way == 0 ? kAside : way == 1 ? -kAside : 0.0f), spot[2] + (way == 2 ? kAside : way == 3 ? -kAside : 0.0f), spot[1], aside) &&
                              std::fabs(aside - spot[1]) < 6.0f;
                if (stands != 2 && stands != 3)
                    continue;
                each(spot, own & 0xFFFFu);
                break;
            }
        }
}

// Moths about a lamp, in loops that never close.
inline void moths(const float lamp[3], uint32_t which, double seconds, float many, const float light[3], std::vector<Flyer> &out)
{
    const int count = std::clamp(int(2.4f * many + 0.5f * float(which & 1u)), 1, 5);
    for (int k = 0; k < count && out.size() < kMostFlyers; ++k)
    {
        const uint32_t own = spotHash(int32_t(which), k, 720u);
        const auto wave = [&](double each, uint32_t by) { return float(std::sin(turnsOf(seconds * each + double(own >> by & 63u)))); };
        const float round = 9.0f + 6.0f * wave(0.7, 3u);
        const double angle = turnsOf(seconds * (2.1 + 0.9 * double(part(own, 0u))) * (own & 1u ? 1.0 : -1.0) + double(own >> 9 & 63u));
        Flyer f{};
        f.at[0] = lamp[0] + round * float(std::cos(angle)) + 2.0f * wave(5.1, 5u);
        f.at[1] = lamp[1] + 5.0f * wave(1.3, 11u) + 2.0f * wave(4.3, 17u);
        f.at[2] = lamp[2] + round * float(std::sin(angle)) + 2.0f * wave(4.7, 23u);
        const float turn = own & 1u ? 1.0f : -1.0f;
        f.way[0] = -float(std::sin(angle)) * turn;
        f.way[1] = float(std::cos(angle)) * turn;
        f.size = 1.1f + 0.4f * part(own, 16u);
        f.beat = 0.2f + 0.75f * wave(31.0, 2u);
        f.strength = 0.9f;
        paint(f, 206.0f, 192.0f, 164.0f, light, kButterfly);
        out.push_back(f);
    }
}

// The wisps: where each is. One wanders its own part of the maze and fades out before the next is as near.
struct Wisp
{
    float at[3];
    float bright;
};
inline void wisps(const float feet[3], double seconds, std::vector<Wisp> &out)
{
    constexpr float kPart = 420.0f;
    const int32_t cx = int32_t(std::floor(feet[0] / kPart)), cz = int32_t(std::floor(feet[2] / kPart));
    for (int32_t x = cx - 1; x <= cx + 1; ++x)
        for (int32_t z = cz - 1; z <= cz + 1; ++z)
        {
            const uint32_t own = spotHash(x, z, 740u);
            const auto wave = [&](double each, uint32_t by) { return float(std::sin(turnsOf(seconds * each + double(own >> by & 63u)))); };
            Wisp w{};
            w.at[0] = (float(x) + 0.5f) * kPart + 110.0f * wave(0.13, 0u) + 30.0f * wave(0.41, 6u);
            w.at[1] = feet[1] + 34.0f + 12.0f * wave(0.33, 12u) + 3.0f * wave(1.9, 18u);
            w.at[2] = (float(z) + 0.5f) * kPart + 110.0f * wave(0.11, 18u) + 30.0f * wave(0.37, 24u);
            const float far = std::hypot(w.at[0] - feet[0], w.at[2] - feet[2]);
            // Shy: dimmer where someone comes close.
            w.bright = (1.0f - rising(380.0f, 520.0f, far)) * (0.35f + 0.65f * rising(30.0f, 110.0f, far)) * (0.72f + 0.28f * wave(0.9, 9u));
            if (w.bright > 0.02f)
                out.push_back(w);
        }
    std::sort(out.begin(), out.end(), [](const Wisp &a, const Wisp &b) { return a.bright > b.bright; });
}
inline constexpr float kWispColour[3] = {0.52f, 0.62f, 1.0f};

// Bats: a loose handful round and round over the party's heads, each on a way of its own.
inline void bats(const float feet[3], double seconds, float many, const float light[3], std::vector<Flyer> &out)
{
    // They come by for a while, then are gone for longer.
    const float there = rising(0.15f, 0.5f, float(std::sin(turnsOf(seconds * 0.17)) + 0.4 * std::sin(turnsOf(seconds * 0.071 + 1.0))));
    const int count = std::clamp(int(5.0f * many), 2, 8);
    for (int k = 0; k < count && there > 0.01f && out.size() < kMostFlyers; ++k)
    {
        const uint32_t own = spotHash(k, 3, 760u);
        const auto wave = [&](double each, uint32_t by) { return float(std::sin(turnsOf(seconds * each + double(own >> by & 63u)))); };
        // Round a spot that stays while the party walks: a corner of a wide net.
        constexpr float kNet = 360.0f;
        const float middle[2] = {std::round(feet[0] / kNet) * kNet, std::round(feet[2] / kNet) * kNet};
        const float round = 95.0f + 60.0f * part(own, 0u) + 18.0f * wave(1.3, 5u);
        const double speed = 1.1 + 0.5 * double(part(own, 8u)), angle = turnsOf(seconds * speed + double(own >> 9 & 63u));
        Flyer f{};
        f.at[0] = middle[0] + round * float(std::cos(angle)) + 8.0f * wave(3.1, 11u);
        f.at[1] = feet[1] + 66.0f + 26.0f * part(own, 16u) + 9.0f * wave(2.3, 17u);
        f.at[2] = middle[1] + round * float(std::sin(angle)) + 8.0f * wave(2.7, 23u);
        f.way[0] = -float(std::sin(angle));
        f.way[1] = float(std::cos(angle));
        f.size = 4.2f + 1.2f * part(own, 24u);
        f.beat = 0.15f + 0.8f * wave(24.0, 2u);
        // Fades where the net's corner changes, half way to the next.
        const float aside = std::max(std::fabs(feet[0] - middle[0]), std::fabs(feet[2] - middle[1]));
        f.strength = there * (1.0f - rising(0.36f * kNet, 0.48f * kNet, aside));
        paint(f, 46.0f, 40.0f, 44.0f, light, kBird);
        if (f.strength > 0.01f)
            out.push_back(f);
    }
}

// `ground`(x, z, near, y): the height of what one stands on there, about as high as `near`.
// Pigeons (or doves, or crows) pecking in little groups; when someone comes they go up and away,
// and are back once the place is quiet.
template <typename Ground>
inline void flocks(const float eye[3], const float feet[3], double seconds, float many, const uint8_t colour[3], const float light[3], const Ground &ground,
                   std::vector<Flyer> &out)
{
    constexpr float kPart = 330.0f;
    const int32_t cx = int32_t(std::floor(feet[0] / kPart)), cz = int32_t(std::floor(feet[2] / kPart));
    for (int32_t x = cx - 2; x <= cx + 2; ++x)
        for (int32_t z = cz - 2; z <= cz + 2; ++z)
        {
            if (spotNumber(x, z, 780u) > 0.42f * many)
                continue;
            const float home[2] = {(float(x) + 0.15f + 0.7f * spotNumber(x, z, 781u)) * kPart, (float(z) + 0.15f + 0.7f * spotNumber(x, z, 782u)) * kPart};
            const uint32_t count = 3u + spotHash(x, z, 783u) % 4u;
            for (uint32_t k = 0; k < count && out.size() < kMostFlyers; ++k)
            {
                const uint32_t own = spotHash(x, z, 790u + k);
                // A few steps now and then, between pecks.
                const double step = seconds * 0.21 + double(part(own, 0u)) * 9.0;
                const auto spot = [&](double which, int salt) { return 26.0f * (part(spotHash(int32_t(std::fmod(which, 4096.0)), int32_t(k), own ^ uint32_t(salt)), 4u) - 0.5f); };
                const float along = rising(0.0f, 0.22f, float(step - std::floor(step)));
                const float a[2] = {spot(std::floor(step), 1), spot(std::floor(step), 2)}, b[2] = {spot(std::floor(step) + 1.0, 1), spot(std::floor(step) + 1.0, 2)};
                Flyer f{};
                f.at[0] = home[0] + 30.0f * (part(own, 8u) - 0.5f) + a[0] + (b[0] - a[0]) * along;
                f.at[2] = home[1] + 30.0f * (part(own, 16u) - 0.5f) + a[1] + (b[1] - a[1]) * along;
                const float off[2] = {f.at[0] - feet[0], f.at[2] - feet[2]}, near = std::hypot(off[0], off[1]);
                const float up = 1.0f - rising(70.0f + 20.0f * part(own, 24u), 165.0f + 20.0f * part(own, 24u), near);
                float y = 0.0f;
                if (up >= 0.995f || !ground(f.at[0], f.at[2], feet[1], y))
                    continue;
                float way[2] = {b[0] - a[0], b[1] - a[1]};
                const float length = std::max(std::hypot(way[0], way[1]), 1.0e-3f);
                const float away[2] = {off[0] / std::max(near, 1.0f), off[1] / std::max(near, 1.0f)};
                for (int i = 0; i < 2; ++i)
                    f.way[i] = up > 0.02f ? away[i] : way[i] / length;
                f.at[0] += away[0] * up * 150.0f;
                f.at[1] = y + up * 115.0f;
                f.at[2] += away[1] * up * 150.0f;
                const float far = std::hypot(f.at[0] - eye[0], f.at[1] - eye[1], f.at[2] - eye[2]);
                f.strength = (1.0f - rising(0.72f, 0.99f, up)) * (1.0f - rising(420.0f, 560.0f, far));
                f.size = up > 0.02f ? 6.0f : 3.1f;
                const float peck = float(std::sin(turnsOf(seconds * 5.0 + double(own & 63u)))) * rising(0.2f, 0.7f, float(std::sin(turnsOf(seconds * 0.7 + double(own >> 6 & 63u)))));
                f.beat = up > 0.02f ? 0.2f + 0.8f * float(std::sin(turnsOf(seconds * 27.0 + double(k)))) : std::max(peck, 0.0f);
                const float tone = 0.8f + 0.35f * part(own, 20u);
                paint(f, colour[0] * tone, colour[1] * tone, colour[2] * tone, light, up > 0.02f ? kBird : kPerched);
                if (f.strength > 0.01f)
                    out.push_back(f);
            }
        }
}

// Lizards or rats: still for a while, then a dash along the ground; gone before anyone is near.
template <typename Ground>
inline void scurriers(const float eye[3], const float feet[3], double seconds, float many, const uint8_t colour[3], float size, const float light[3],
                      const Ground &ground, std::vector<Flyer> &out)
{
    constexpr float kPart = 260.0f;
    const int32_t cx = int32_t(std::floor(feet[0] / kPart)), cz = int32_t(std::floor(feet[2] / kPart));
    for (int32_t x = cx - 2; x <= cx + 2; ++x)
        for (int32_t z = cz - 2; z <= cz + 2; ++z)
        {
            if (spotNumber(x, z, 800u) > 0.40f * many || out.size() >= kMostFlyers)
                continue;
            const uint32_t own = spotHash(x, z, 801u);
            const double turns = seconds / (7.0 + 5.0 * double(part(own, 0u))) + double(part(own, 8u));
            const auto end = [&](double which, int axis) {
                return (float(axis ? z : x) + 0.5f + 0.42f * (2.0f * part(spotHash(int32_t(std::fmod(which, 4096.0)), axis, own), 8u) - 1.0f)) * kPart;
            };
            const double whole = std::floor(turns);
            const float gone = float(turns - whole), a[2] = {end(whole, 0), end(whole, 1)}, b[2] = {end(whole + 1.0, 0), end(whole + 1.0, 1)};
            const float way[2] = {b[0] - a[0], b[1] - a[1]}, length = std::max(std::hypot(way[0], way[1]), 1.0f);
            // In dashes: three to a way, each over in a moment.
            const float legs = gone * 3.0f, leg = std::min(std::floor(legs), 2.0f), along = (leg + rising(0.0f, 0.22f, legs - leg)) / 3.0f;
            Flyer f{};
            const float wriggle = float(std::sin(turnsOf(seconds * 24.0)));
            const bool runs = legs - leg < 0.22f;
            f.at[0] = a[0] + way[0] * along;
            f.at[2] = a[1] + way[1] * along;
            f.way[0] = way[0] / length;
            f.way[1] = way[1] / length;
            const float near = std::hypot(f.at[0] - feet[0], f.at[2] - feet[2]);
            float y = 0.0f;
            const float far = std::hypot(f.at[0] - eye[0], feet[1] - eye[1], f.at[2] - eye[2]);
            f.strength = rising(60.0f, 95.0f, near) * (1.0f - rising(360.0f, 480.0f, far)) * rising(0.0f, 0.03f, gone) * (1.0f - rising(0.97f, 1.0f, gone));
            if (f.strength <= 0.01f || !ground(f.at[0], f.at[2], feet[1], y))
                continue;
            f.at[1] = y + 0.25f * size;
            f.size = size;
            f.beat = runs ? 0.5f * wriggle : 0.0f;
            const float tone = 0.8f + 0.35f * part(own, 16u);
            paint(f, colour[0] * tone, colour[1] * tone, colour[2] * tone, light, kScurrier);
            out.push_back(f);
        }
}

struct Pool
{
    float x0, z0, x1, z1, y;
};
inline bool inPool(const Pool &p, float x, float z, float by) { return x > p.x0 + by && x < p.x1 - by && z > p.z0 + by && z < p.z1 - by; }

inline void ring(const float at[3], float size, float strength, const float light[3], std::vector<Flyer> &out)
{
    if (strength <= 0.01f || out.size() >= kMostFlyers)
        return;
    Flyer f{};
    std::copy_n(at, 3, f.at);
    f.size = size;
    f.strength = strength;
    paint(f, 226.0f, 236.0f, 240.0f, light, kRing);
    out.push_back(f);
}

// Fish that jump, each a bow over the water with a ring where it leaves and where it falls.
// `ground`: what stands in the water there (true: no fish).
template <typename Ground>
inline void fish(const std::vector<Pool> &pools, const float eye[3], double seconds, float many, const float light[3], const Ground &ground, std::vector<Flyer> &out)
{
    const int count = std::clamp(int(5.0f * many), 2, 8);
    for (int k = 0; k < count; ++k)
    {
        const double turns = seconds / (6.0 + 1.3 * double(k)) + double(k) * 0.37, whole = std::floor(turns);
        const float now = float(turns - whole) * (6.0f + 1.3f * float(k)); // seconds into this turn
        if (now > 2.6f)
            continue;
        // Somewhere on the water within sight, on a net that does not go with the camera.
        const uint32_t own = spotHash(int32_t(std::fmod(whole, 4096.0)), k, 820u);
        constexpr float kPart = 500.0f;
        const float x = (std::floor(eye[0] / kPart) + 2.6f * (part(own, 0u) - 0.5f) + 0.5f) * kPart, z = (std::floor(eye[2] / kPart) + 2.6f * (part(own, 8u) - 0.5f) + 0.5f) * kPart;
        const Pool *in = nullptr;
        for (const Pool &p : pools)
            if (inPool(p, x, z, 60.0f) && std::fabs(p.y - eye[1]) < 500.0f)
                in = &p;
        float y = 0.0f;
        if (!in || out.size() + 3u > kMostFlyers || ground(x, z, in->y + 12.0f, y))
            continue;
        const float angle = 6.2831853f * part(own, 16u), way[2] = {std::cos(angle), std::sin(angle)};
        constexpr float kJump = 0.8f, kLong = 34.0f, kHigh = 15.0f;
        const float t = std::clamp(now / kJump, 0.0f, 1.0f);
        if (now < kJump)
        {
            Flyer f{};
            f.at[0] = x + way[0] * kLong * (t - 0.5f);
            f.at[1] = in->y + kHigh * 4.0f * t * (1.0f - t) - 1.0f;
            f.at[2] = z + way[1] * kLong * (t - 0.5f);
            f.way[0] = way[0];
            f.way[1] = way[1];
            f.beat = (1.0f - 2.0f * t) * 1.35f; // nose up, then down
            f.size = 4.6f + 2.0f * part(own, 24u);
            f.strength = rising(0.0f, 0.06f, t) * (1.0f - rising(0.94f, 1.0f, t));
            paint(f, 150.0f, 172.0f, 188.0f, light, kLeaper);
            if (f.strength > 0.01f)
                out.push_back(f);
        }
        for (int end = 0; end < 2; ++end)
        {
            const float since = now - float(end) * kJump, at[3] = {x + way[0] * kLong * (float(end) - 0.5f), in->y + 0.3f, z + way[1] * kLong * (float(end) - 0.5f)};
            if (since > 0.0f)
                ring(at, 2.0f + 13.0f * std::sqrt(since / 1.8f), 0.5f * (1.0f - rising(0.3f, 1.8f, since)), light, out);
        }
    }
}

// Dragonflies over the water's edge: they hang in the air, then are elsewhere at once.
inline void dragonflies(const std::vector<Pool> &pools, const float eye[3], double seconds, float many, const float light[3], std::vector<Flyer> &out)
{
    constexpr float kPart = 180.0f;
    const int32_t cx = int32_t(std::floor(eye[0] / kPart)), cz = int32_t(std::floor(eye[2] / kPart));
    for (int32_t x = cx - 2; x <= cx + 2; ++x)
        for (int32_t z = cz - 2; z <= cz + 2; ++z)
        {
            const uint32_t own = spotHash(x, z, 840u);
            if (part(own, 0u) > 0.40f * many || out.size() >= kMostFlyers)
                continue;
            const double turns = seconds / 2.3 + double(part(own, 8u)) * 7.0, whole = std::floor(turns);
            const auto end = [&](double which, int axis) { return 60.0f * (part(spotHash(int32_t(std::fmod(which, 4096.0)), axis, own), 8u) - 0.5f); };
            const float along = rising(0.0f, 0.20f, float(turns - whole));
            float a[3], b[3];
            for (int i = 0; i < 3; ++i)
            {
                a[i] = end(whole, i);
                b[i] = end(whole + 1.0, i);
            }
            Flyer f{};
            f.at[0] = (float(x) + 0.5f) * kPart + a[0] + (b[0] - a[0]) * along;
            f.at[2] = (float(z) + 0.5f) * kPart + a[2] + (b[2] - a[2]) * along;
            const Pool *in = nullptr;
            for (const Pool &p : pools)
                if (inPool(p, (float(x) + 0.5f) * kPart, (float(z) + 0.5f) * kPart, 0.0f) && std::fabs(p.y - eye[1]) < 300.0f)
                    in = &p;
            if (!in)
                continue;
            f.at[1] = in->y + 17.0f + 0.25f * (a[1] + (b[1] - a[1]) * along) + 0.8f * float(std::sin(turnsOf(seconds * 3.0 + double(own & 63u))));
            const float length = std::max(std::hypot(b[0] - a[0], b[2] - a[2]), 1.0f);
            f.way[0] = (b[0] - a[0]) / length;
            f.way[1] = (b[2] - a[2]) / length;
            f.size = 2.8f;
            f.beat = 0.12f * float(std::sin(turnsOf(seconds * 41.0)));
            const float far = std::hypot(f.at[0] - eye[0], f.at[1] - eye[1], f.at[2] - eye[2]);
            f.strength = 0.9f * rising(15.0f, 40.0f, far) * (1.0f - rising(260.0f, 340.0f, far));
            const bool red = (own >> 20 & 3u) == 0u;
            paint(f, red ? 206.0f : 70.0f, red ? 78.0f : 170.0f, red ? 60.0f : 214.0f, light, kDragonfly);
            if (f.strength > 0.01f)
                out.push_back(f);
        }
}

// Water that drips from above: a drop, and the ring it makes.
template <typename Ground>
inline void drips(const float eye[3], const float feet[3], double seconds, float many, const float light[3], const Ground &ground, std::vector<Flyer> &out)
{
    constexpr float kPart = 105.0f, kFrom = 130.0f, kPull = 196.0f;
    const int32_t cx = int32_t(std::floor(eye[0] / kPart)), cz = int32_t(std::floor(eye[2] / kPart));
    for (int32_t x = cx - 3; x <= cx + 3; ++x)
        for (int32_t z = cz - 3; z <= cz + 3; ++z)
        {
            const uint32_t own = spotHash(x, z, 860u);
            if (part(own, 0u) > 0.34f * many || out.size() + 2u > kMostFlyers)
                continue;
            const double each = 2.4 + 3.6 * double(part(own, 8u)), turns = seconds / each + double(part(own, 16u));
            const float since = float((turns - std::floor(turns)) * each);
            const float at[2] = {(float(x) + 0.1f + 0.8f * part(own, 12u)) * kPart, (float(z) + 0.1f + 0.8f * part(own, 20u)) * kPart};
            float y = 0.0f;
            if (since > 2.2f || !ground(at[0], at[1], feet[1], y))
                continue;
            const float falls = std::sqrt(2.0f * kFrom / kPull);
            const float far = std::hypot(at[0] - eye[0], y - eye[1], at[1] - eye[2]), here = rising(20.0f, 45.0f, far) * (1.0f - rising(240.0f, 330.0f, far));
            if (since < falls)
            {
                Flyer f{};
                f.at[0] = at[0];
                f.at[1] = y + kFrom - 0.5f * kPull * since * since;
                f.at[2] = at[1];
                f.size = 0.28f;
                f.beat = 2.0f + 0.035f * kPull * since; // how long a streak
                f.strength = 0.6f * here * rising(0.0f, 0.15f, since);
                paint(f, 214.0f, 228.0f, 236.0f, light, kDrop);
                if (f.strength > 0.01f)
                    out.push_back(f);
            }
            else
            {
                const float spot[3] = {at[0], y + 0.35f, at[1]}, wide = since - falls;
                ring(spot, 0.6f + 5.0f * std::sqrt(wide), 0.45f * here * (1.0f - rising(0.1f, 0.9f, wide)), light, out);
            }
        }
}

// Sand running from the ceiling in thin threads, and a little dust where it lands.
template <typename Ground>
inline void sandfalls(const float eye[3], const float feet[3], double seconds, float many, const uint8_t colour[3], const float light[3], const Ground &ground,
                      std::vector<Flyer> &out)
{
    constexpr float kPart = 330.0f, kFrom = 190.0f, kPull = 150.0f;
    const float falls = std::sqrt(2.0f * kFrom / kPull);
    const int32_t cx = int32_t(std::floor(eye[0] / kPart)), cz = int32_t(std::floor(eye[2] / kPart));
    for (int32_t x = cx - 1; x <= cx + 1; ++x)
        for (int32_t z = cz - 1; z <= cz + 1; ++z)
        {
            const uint32_t own = spotHash(x, z, 880u);
            if (part(own, 0u) > 0.55f * many)
                continue;
            const float at[2] = {(float(x) + 0.1f + 0.8f * part(own, 8u)) * kPart, (float(z) + 0.1f + 0.8f * part(own, 16u)) * kPart};
            float y = 0.0f;
            if (!ground(at[0], at[1], feet[1], y))
                continue;
            const float runs = rising(-0.3f, 0.3f, float(std::sin(turnsOf(seconds * 0.23 + double(own >> 24 & 63u)))));
            const float far = std::hypot(at[0] - eye[0], at[1] - eye[2]), here = runs * rising(25.0f, 60.0f, far) * (1.0f - rising(400.0f, 500.0f, far));
            if (here <= 0.01f)
                continue;
            for (int k = 0; k < 22 && out.size() < kMostFlyers; ++k)
            {
                const double turns = seconds / double(falls) + double(k) / 22.0;
                const float since = float(turns - std::floor(turns)) * falls;
                const uint32_t now = spotHash(int32_t(std::fmod(std::floor(turns), 4096.0)), k, own);
                Flyer f{};
                f.at[0] = at[0] + 1.6f * (part(now, 0u) - 0.5f);
                f.at[1] = y + kFrom - 0.5f * kPull * since * since;
                f.at[2] = at[1] + 1.6f * (part(now, 8u) - 0.5f);
                f.size = 0.22f;
                f.beat = 2.5f + 0.06f * kPull * since;
                f.strength = 0.42f * here * rising(0.0f, 0.2f, since);
                paint(f, colour[0], colour[1], colour[2], light, kDrop);
                if (f.strength > 0.01f)
                    out.push_back(f);
            }
            for (int k = 0; k < 3 && out.size() < kMostFlyers; ++k)
            {
                const double turns = seconds / 2.2 + double(k) / 3.0;
                const float gone = float(turns - std::floor(turns));
                Flyer f{};
                f.at[0] = at[0];
                f.at[1] = y + 2.0f + 5.0f * gone;
                f.at[2] = at[1];
                f.size = 3.0f + 9.0f * gone;
                f.way[0] = part(own, uint32_t(k) * 4u);
                f.way[1] = part(own, uint32_t(k) * 4u + 8u);
                f.strength = 0.16f * here * rising(0.0f, 0.2f, gone) * (1.0f - rising(0.3f, 1.0f, gone));
                paint(f, colour[0], colour[1], colour[2], light, kPuff);
                if (f.strength > 0.004f)
                    out.push_back(f);
            }
        }
}

// A dust devil far out on the sand, wandering with the wind; now and then one.
template <typename Ground>
inline void dustDevils(const float eye[3], const float feet[3], double seconds, float many, const uint8_t colour[3], const float light[3], const Ground &ground,
                       std::vector<Flyer> &out)
{
    constexpr float kPart = 1700.0f;
    const int32_t cx = int32_t(std::floor(eye[0] / kPart)), cz = int32_t(std::floor(eye[2] / kPart));
    for (int32_t x = cx - 1; x <= cx + 1; ++x)
        for (int32_t z = cz - 1; z <= cz + 1; ++z)
        {
            const uint32_t own = spotHash(x, z, 900u);
            const double turns = seconds / 46.0 + double(part(own, 0u));
            const float gone = float(turns - std::floor(turns));
            const uint32_t now = spotHash(int32_t(std::fmod(std::floor(turns), 4096.0)), 5, own);
            if (part(now, 0u) > 0.6f * many)
                continue;
            const float at[2] = {(float(x) + part(now, 8u)) * kPart + 420.0f * (gone - 0.5f) * kWindWay[0] + 40.0f * float(std::sin(turnsOf(seconds * 0.5))),
                                 (float(z) + part(now, 16u)) * kPart + 420.0f * (gone - 0.5f) * kWindWay[1] + 40.0f * float(std::cos(turnsOf(seconds * 0.4)))};
            const float far = std::hypot(at[0] - eye[0], at[1] - eye[2]);
            const float here = rising(0.0f, 0.15f, gone) * (1.0f - rising(0.8f, 1.0f, gone)) * rising(160.0f, 320.0f, far) * (1.0f - rising(1500.0f, 1900.0f, far));
            float y = 0.0f;
            if (here <= 0.01f || !ground(at[0], at[1], feet[1], y))
                continue;
            for (int k = 0; k < 34 && out.size() < kMostFlyers; ++k)
            {
                const uint32_t each = spotHash(k, 7, own);
                const double rise = seconds / (3.0 + 2.0 * double(part(each, 0u))) + double(part(each, 8u));
                const float up = float(rise - std::floor(rise)), round = 6.0f + 26.0f * up * (0.7f + 0.6f * part(each, 16u));
                const double angle = turnsOf(6.2831853 * (3.0 * double(up) + double(part(each, 24u))) + seconds * 3.1);
                Flyer f{};
                f.at[0] = at[0] + round * float(std::cos(angle)) + 14.0f * up * float(std::sin(turnsOf(seconds * 0.9 + 2.0 * double(up))));
                f.at[1] = y + 2.0f + 135.0f * up;
                f.at[2] = at[1] + round * float(std::sin(angle));
                f.size = 9.0f + 13.0f * up;
                f.way[0] = part(each, 4u);
                f.way[1] = part(each, 12u);
                f.beat = 2.0f * up;
                f.strength = 0.15f * here * rising(0.0f, 0.1f, up) * (1.0f - rising(0.6f, 1.0f, up));
                paint(f, colour[0], colour[1], colour[2], light, kPuff);
                if (f.strength > 0.004f)
                    out.push_back(f);
            }
        }
}

// Someone welds up there: now and then a handful of sparks comes down and goes out.
inline void workSparks(const float eye[3], const float feet[3], double seconds, float many, std::vector<Flyer> &out)
{
    constexpr float kPart = 460.0f;
    const int32_t cx = int32_t(std::floor(eye[0] / kPart)), cz = int32_t(std::floor(eye[2] / kPart));
    for (int32_t x = cx - 1; x <= cx + 1; ++x)
        for (int32_t z = cz - 1; z <= cz + 1; ++z)
        {
            const uint32_t own = spotHash(x, z, 920u);
            if (part(own, 0u) > 0.7f * many)
                continue;
            const double each = 6.0 + 6.0 * double(part(own, 8u)), turns = seconds / each + double(part(own, 16u));
            const float since = float((turns - std::floor(turns)) * each);
            if (since > 2.4f)
                continue;
            const uint32_t now = spotHash(int32_t(std::fmod(std::floor(turns), 4096.0)), 9, own);
            const float from[3] = {(float(x) + part(now, 0u)) * kPart, feet[1] + 95.0f + 40.0f * part(now, 8u), (float(z) + part(now, 16u)) * kPart};
            const float far = std::hypot(from[0] - eye[0], from[2] - eye[2]), here = rising(50.0f, 110.0f, far) * (1.0f - rising(480.0f, 640.0f, far));
            for (int k = 0; k < 16 && here > 0.01f && out.size() < kMostFlyers; ++k)
            {
                const uint32_t one = spotHash(k, 11, now);
                const float t = since - 0.9f * part(one, 0u);
                if (t <= 0.0f || t > 1.4f)
                    continue;
                const float angle = 6.2831853f * part(one, 8u), out_ = 26.0f * part(one, 16u);
                Flyer f{};
                f.at[0] = from[0] + std::cos(angle) * out_ * t;
                f.at[1] = from[1] + 22.0f * part(one, 24u) * t - 98.0f * t * t;
                f.at[2] = from[2] + std::sin(angle) * out_ * t;
                f.way[0] = 1.0f;
                f.size = 0.24f;
                f.strength = here * (1.0f - rising(0.6f, 1.4f, t));
                f.colour[0] = 255;
                f.colour[1] = uint8_t(228.0f - 80.0f * t);
                f.colour[2] = uint8_t(170.0f - 100.0f * t);
                f.colour[3] = kSpark;
                if (f.strength > 0.01f)
                    out.push_back(f);
            }
        }
}

} // namespace dq8::gfx::native::logic
