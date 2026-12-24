#pragma once

// What the sun's effects remember of a place, whatever the camera looks at (Rogue Galaxy:
// added; effects_place_memory, effects_roof_sticks). Everything here used to be worked out
// from what the frame drew, which follows the camera: turning it changed the shadows.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace dq8::gfx::native::logic
{

constexpr float kFarOff = 4000.0f; // 200 m: another part of the world

// Whether what is kept of the place is let go: the party is on another planet, the camera is
// suddenly 200 m off, or 20 m off with the game in another area. Not for a camera cut within
// a place, nor after a menu. `place`: planet and area in one number (planet << 16 | area).
inline bool anotherPlace(uint32_t before, uint32_t now, float moved)
{
    return (before >> 16) != (now >> 16) || moved > kFarOff || (before != now && moved > 400.0f);
}

// The ceilings and walls seen in this place: triangles in the world, by what they lie over. Only
// of what is solid: a lattice or an awning with holes shades, but it is no roof.
class CeilingMemory
{
public:
    static constexpr float kCell = 200.0f;
    static constexpr size_t kMost = 600000u; // kept triangles, all cells
    static constexpr uint32_t kSteady = 4u;  // frames on end: not a person walking

    void clear()
    {
        m_cells.clear();
        m_seen.clear();
        m_count = 0u;
    }

    // Whether a draw's triangles are wanted now: drawn alike for kSteady frames, and not taken
    // before. `key` is its shape and place.
    bool wants(uint64_t key, uint64_t frame)
    {
        Seen &s = m_seen[key];
        if (s.taken)
        {
            s.last = frame;
            return false;
        }
        s.frames = s.last + 1u >= frame ? s.frames + 1u : 1u;
        s.last = frame;
        if (s.frames < kSteady)
            return false;
        s.taken = true;
        return true;
    }

    // What only passed by (people, whose shape is new every frame) is forgotten.
    void sweep(uint64_t frame)
    {
        std::erase_if(m_seen, [&](const auto &it) { return !it.second.taken && it.second.last + 2u < frame; });
    }

    void add(const float a[3], const float b[3], const float c[3])
    {
        const float x1 = b[0] - a[0], y1 = b[1] - a[1], z1 = b[2] - a[2];
        const float x2 = c[0] - a[0], y2 = c[1] - a[1], z2 = c[2] - a[2];
        const float nx = y1 * z2 - z1 * y2, ny = z1 * x2 - x1 * z2, nz = x1 * y2 - y1 * x2;
        const float all = nx * nx + ny * ny + nz * nz;
        if (all < 1.0f || m_count >= kMost) // a sliver
            return;
        // Level enough to be a ceiling, or else a wall.
        const bool wall = std::fabs(ny) < 1.0f || ny * ny < 0.04f * all;
        const auto cell = [](float v) { return static_cast<int32_t>(std::floor(v / kCell)); };
        const int32_t left = cell(std::min({a[0], b[0], c[0]})), right = cell(std::max({a[0], b[0], c[0]}));
        const int32_t near = cell(std::min({a[2], b[2], c[2]})), far = cell(std::max({a[2], b[2], c[2]}));
        if (int64_t(right - left + 1) * int64_t(far - near + 1) > 1024) // a sky, not a ceiling
            return;
        const Triangle t{a[0], a[1], a[2], b[0], b[1], b[2], c[0], c[1], c[2]};
        for (int32_t x = left; x <= right; ++x)
            for (int32_t z = near; z <= far; ++z)
            {
                Cell &cell_ = m_cells[keyOf(x, z)];
                (wall ? cell_.walls : cell_.ceilings).push_back(t);
                ++m_count;
            }
    }

    // Full: what is far from here is let go, and is seen again on the way back.
    void makeRoom(const float at[3])
    {
        if (m_count < kMost * 9u / 10u)
            return;
        const int32_t x = static_cast<int32_t>(std::floor(at[0] / kCell)), z = static_cast<int32_t>(std::floor(at[2] / kCell));
        for (auto it = m_cells.begin(); it != m_cells.end();)
        {
            const int32_t cx = static_cast<int32_t>(static_cast<uint32_t>(it->first >> 32)), cz = static_cast<int32_t>(static_cast<uint32_t>(it->first));
            if (std::abs(cx - x) <= 10 && std::abs(cz - z) <= 10)
            {
                ++it;
                continue;
            }
            m_count -= it->second.ceilings.size() + it->second.walls.size();
            it = m_cells.erase(it);
        }
        m_seen.clear(); // taken again when seen: a doubled ceiling is the same ceiling
        if (m_count >= kMost * 9u / 10u)
            clear();
    }

    // How far over `at` the lowest ceiling is, more than a metre up; 0: none.
    float over(const float at[3]) const
    {
        const auto cell = m_cells.find(keyOf(static_cast<int32_t>(std::floor(at[0] / kCell)), static_cast<int32_t>(std::floor(at[2] / kCell))));
        float lowest = 0.0f;
        if (cell == m_cells.end())
            return lowest;
        for (const Triangle &t : cell->second.ceilings)
        {
            const float ax = t[0] - at[0], az = t[2] - at[2], bx = t[3] - at[0], bz = t[5] - at[2], cx = t[6] - at[0], cz = t[8] - at[2];
            const float s0 = ax * bz - az * bx, s1 = bx * cz - bz * cx, s2 = cx * az - cz * ax, all = s0 + s1 + s2;
            if (std::fabs(all) < 1.0f || !((s0 >= 0 && s1 >= 0 && s2 >= 0) || (s0 <= 0 && s1 <= 0 && s2 <= 0)))
                continue;
            const float high = (s1 * t[1] + s2 * t[4] + s0 * t[7]) / all - at[1];
            if (high > 20.0f && (lowest == 0.0f || high < lowest))
                lowest = high;
        }
        return lowest;
    }

    // Whether there is ground below `at`, to 10 m down: the place it is in has been drawn.
    bool floorUnder(const float at[3]) const
    {
        const float low[3] = {at[0], at[1] - 220.0f, at[2]};
        const float high = over(low);
        return high > 0.0f && high < 230.0f;
    }

    // Whether a wall stands between two places of the same height: what is over the far one says
    // nothing of the room the near one is in.
    bool walled(const float from[3], const float to[3]) const
    {
        const auto cell = [](float v) { return static_cast<int32_t>(std::floor(v / kCell)); };
        const float dx = to[0] - from[0], dz = to[2] - from[2], y = from[1];
        for (int32_t x = cell(std::min(from[0], to[0])); x <= cell(std::max(from[0], to[0])); ++x)
            for (int32_t z = cell(std::min(from[2], to[2])); z <= cell(std::max(from[2], to[2])); ++z)
            {
                const auto at = m_cells.find(keyOf(x, z));
                if (at == m_cells.end())
                    continue;
                for (const Triangle &t : at->second.walls)
                    if (crosses(t, from, dx, dz, y))
                        return true;
            }
        return false;
    }

    size_t size() const { return m_count; }

private:
    using Triangle = std::array<float, 9>;
    struct Seen
    {
        uint64_t last = 0u;
        uint32_t frames = 0u;
        bool taken = false;
    };
    struct Cell
    {
        std::vector<Triangle> ceilings, walls;
    };
    // The triangle cut level at `y` is a line; whether the way from `from` by dx, dz meets it.
    static bool crosses(const Triangle &t, const float from[3], float dx, float dz, float y)
    {
        float cut[2][2];
        int found = 0;
        for (int i = 0; i < 3 && found < 2; ++i)
        {
            const float *a = &t[size_t(i) * 3u], *b = &t[size_t((i + 1) % 3) * 3u];
            if ((a[1] > y) == (b[1] > y))
                continue;
            const float s = (y - a[1]) / (b[1] - a[1]);
            cut[found][0] = a[0] + (b[0] - a[0]) * s - from[0];
            cut[found++][1] = a[2] + (b[2] - a[2]) * s - from[2];
        }
        if (found < 2)
            return false;
        const float ex = cut[1][0] - cut[0][0], ez = cut[1][1] - cut[0][1], area = dx * ez - dz * ex;
        if (std::fabs(area) < 1.0e-3f)
            return false;
        const float along = (cut[0][0] * ez - cut[0][1] * ex) / area, across = (cut[0][0] * dz - cut[0][1] * dx) / area;
        return along >= 0.0f && along <= 1.0f && across >= 0.0f && across <= 1.0f;
    }
    static uint64_t keyOf(int32_t x, int32_t z)
    {
        return uint64_t(static_cast<uint32_t>(x)) << 32 | static_cast<uint32_t>(z);
    }
    std::unordered_map<uint64_t, Cell> m_cells;
    std::unordered_map<uint64_t, Seen> m_seen;
    size_t m_count = 0u;
};

// Whether the party is under a roof, from nine places about the leader (the last straight above):
// `covered` have a ceiling, `walled` have none but lie behind a wall. `was`: the answer before;
// between the two it stands, or a doorway would blink the sun.
inline bool underRoof(int covered, int walled, bool above, bool was)
{
    const int told = covered + (above ? walled : 0); // a room smaller than the nine places
    return told >= 7 || (was && covered > (above ? 2 : 4));
}

// Salgin's torn cloths high over the plaza, by their picture (128 x 256 palette indices, the
// game's own bytes). They sway, so they are kept another way than the rest; with
// effects_cloth_shadow = 0 they cast nothing.
constexpr uint64_t kHighCloth = 0x215363649787f99eull;

// What a kept caster is known by, of one of its corners (x, y, z, u, v): all of it, or its uv
// alone for what sways and is never twice in the same place.
template <typename Mix> inline void mixCorner(const float *corner, bool sways, Mix mix)
{
    mix(corner + (sways ? 3 : 0), sways ? size_t(8) : size_t(20));
}

inline uint64_t pictureHash(const uint8_t *bytes, size_t count)
{
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < count; ++i)
        h = (h ^ bytes[i]) * 0x100000001b3ull;
    return h;
}

} // namespace dq8::gfx::native::logic
