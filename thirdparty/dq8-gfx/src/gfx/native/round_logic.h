#pragma once

// Rounder Shapes (Rogue Galaxy: added; "rounder_shapes"): what is made of few flat triangles, an arm of
// five sides, a tree trunk of six, bulges softly between its own corners. The corners stay the
// game's; each triangle becomes 4 (or 9) whose new corners lie on the curve the surface's way
// at the old ones asks for (Vlachos' PN triangles, 2001). An edge that lies between two things, at
// the end of a sheet or at a sharp turn stays straight, so nothing opens and a box stays a box.
//
// A run's vertices are strips or lists, so a triangle is always the vertices i, i+1 and i+2: the
// new corners stand at places known from i alone, past the run's own (roundedAt).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "native_records.h"

namespace dq8::gfx::native::logic
{
// "rounder_shapes", 0 off, 1 Low to 4 Ultra: into how many parts an edge is cut.
constexpr int peopleParts(int level) { return level <= 0 ? 1 : level <= 2 ? 2 : 3; }
constexpr int worldParts(int level) { return level <= 1 ? 1 : level <= 3 ? 2 : 3; }

// How many new corners a run of `own` vertices gets, one after the other: `own` for each place on
// the edges i to i+1 and i to i+2, and for a triangle's middle.
constexpr uint32_t roundedMore(uint32_t own, int parts) { return parts == 2 ? own * 2u : parts == 3 ? own * 5u : 0u; }

// The new corner a part of the way from vertex a to b (at most two apart): `step` of `parts`.
constexpr uint32_t roundedAt(uint32_t a, uint32_t b, uint32_t step, uint32_t parts, uint32_t own)
{
    const uint32_t low = a < b ? a : b, apart = a < b ? b - a : a - b;
    const uint32_t from = a < b ? step : parts - step; // counted from the lower one
    return own + ((apart - 1u) * (parts - 1u) + (from - 1u)) * own + low;
}
constexpr uint32_t roundedMiddle(uint32_t low, uint32_t own) { return own * 5u + low; }

// The triangle a, b, c as its small ones, the same way round: `to` gets 12 or 27 indices, `first`
// added. Returns how many; one that is not three vertices in a row, whole.
inline uint32_t roundedTriangle(uint32_t a, uint32_t b, uint32_t c, int parts, uint32_t own, uint32_t first, uint32_t *to)
{
    const uint32_t low = std::min({a, b, c}), high = std::max({a, b, c});
    if (parts < 2 || high - low != 2u || a == b || b == c || a == c || high >= own)
    {
        to[0] = first + a, to[1] = first + b, to[2] = first + c;
        return 3u;
    }
    const auto put = [&](std::initializer_list<uint32_t> all) {
        uint32_t n = 0u;
        for (const uint32_t v : all)
            to[n++] = first + v;
        return n;
    };
    if (parts == 2)
    {
        const uint32_t ab = roundedAt(a, b, 1u, 2u, own), bc = roundedAt(b, c, 1u, 2u, own), ca = roundedAt(c, a, 1u, 2u, own);
        return put({a, ab, ca, ab, b, bc, ca, bc, c, ab, bc, ca});
    }
    const auto at = [&](uint32_t p, uint32_t q, uint32_t step) { return roundedAt(p, q, step, 3u, own); };
    const uint32_t ab1 = at(a, b, 1u), ab2 = at(a, b, 2u), bc1 = at(b, c, 1u), bc2 = at(b, c, 2u), ca1 = at(c, a, 1u),
                   ca2 = at(c, a, 2u), m = roundedMiddle(low, own);
    return put({a, ab1, ca2, ab1, m, ca2, ab1, ab2, m, ab2, bc1, m, ab2, b, bc1,
                ca2, m, ca1, m, bc2, ca1, m, bc1, bc2, ca1, bc2, c});
}

// Whether every corner of a run is somewhere: the game now and then leaves one that is not a number.
inline bool placed(const KeptVertices &run)
{
    for (const Vertex &v : run.vertices)
        for (const float x : v.position)
            if (!(std::fabs(x) < 1.0e7f))
                return false;
    return true;
}

// What else is there about a run, in its own space: what bulged must not come out through a strap,
// a plate or a poster that lies on it.
class RoundNear;
constexpr float kBall = 12.5f; // the largest ball that is rounded all over, in RoundWish::most: 1.5 m of 12 cm

struct RoundWish
{
    int parts = 2;
    float most = 1.0e9f;  // the farthest a new corner may leave the flat, in the run's units
    // Of the place itself: only what is round about an upright axis (a trunk, a pillar) bulges, and
    // nothing that lies level: feet stand on it, and grass.
    bool scenery = false;
    float up[3] = {0.0f, 1.0f, 0.0f}; // with scenery: the world's up in the run's space
    const RoundNear *near = nullptr;
};

// The new corners of a run, for roundedAt's places. `bones` stays empty when the run has none.
struct Rounded
{
    std::vector<Vertex> vertices;
    std::vector<VertexBones> bones;
    // The surface's way at every corner, the run's own first, smooth across soft edges (packWay).
    std::vector<uint32_t> ways;
    uint32_t curved = 0u, edges = 0u; // for the log
};

namespace rounding
{
using V3 = std::array<float, 3>;
inline V3 sub(const V3 &a, const V3 &b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline V3 cross(const V3 &a, const V3 &b)
{
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
inline float dot(const V3 &a, const V3 &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline float length(const V3 &a) { return std::sqrt(dot(a, a)); }
inline float ramp(float from, float to, float x)
{
    const float t = std::clamp((x - from) / (to - from), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
struct PlaceKey
{
    uint32_t word[13];
    bool operator==(const PlaceKey &o) const { return std::memcmp(word, o.word, sizeof(word)) == 0; }
};
struct PlaceHash
{
    size_t operator()(const PlaceKey &k) const
    {
        uint64_t h = 1469598103934665603ull;
        for (const uint32_t w : k.word)
            h = (h ^ w) * 1099511628211ull;
        return size_t(h ^ (h >> 29));
    }
};
// The bones of a corner between two: both ends' weights in their shares, the four largest kept.
inline VertexBones between(const VertexBones &a, const VertexBones &b, float share)
{
    std::array<std::pair<float, uint8_t>, 8> all{};
    size_t n = 0u;
    float whole = 0.0f;
    const auto add = [&](const VertexBones &v, float much) {
        for (int i = 0; i < 4; ++i)
        {
            const float w = v.weight[i] * much;
            if (w <= 0.0f)
                continue;
            whole += w;
            size_t at = 0u;
            while (at < n && all[at].second != v.at[i])
                ++at;
            if (at == n)
                all[n++] = {0.0f, v.at[i]};
            all[at].first += w;
        }
    };
    add(a, 1.0f - share);
    add(b, share);
    std::sort(all.begin(), all.begin() + n, [](const auto &x, const auto &y) { return x.first != y.first ? x.first > y.first : x.second < y.second; });
    n = std::min<size_t>(n, 4u);
    float kept = 0.0f;
    for (size_t i = 0; i < n; ++i)
        kept += all[i].first;
    VertexBones out;
    for (size_t i = 0; i < n; ++i)
    {
        out.at[i] = all[i].second;
        out.weight[i] = kept > 0.0f ? all[i].first * whole / kept : 0.0f;
    }
    for (int i = 0; i < 3; ++i)
        out.normal[i] = a.normal[i] * (1.0f - share) + b.normal[i] * share;
    return out;
}
} // namespace rounding

// A way and how far it holds, as four signed bytes: 0 none, the triangle's own way counts there.
inline uint32_t packWay(const float way[3], float holds)
{
    const auto byte = [](float x) { return uint32_t(uint8_t(int8_t(std::lround(std::clamp(x, -1.0f, 1.0f) * 127.0f)))); };
    return holds <= 0.0f ? 0u : byte(way[0]) | byte(way[1]) << 8 | byte(way[2]) << 16 | byte(holds) << 24;
}
inline void unpackWay(uint32_t packed, float to[4])
{
    for (int k = 0; k < 4; ++k)
        to[k] = std::max(float(int8_t(uint8_t(packed >> (8 * k)))) / 127.0f, -1.0f);
}
// The way at a spot of the triangle a, b, c, by its corners' (what the camera's edge cuts).
inline uint32_t wayWithin(const float at[3], const Vertex *const corner[3], const uint32_t ways[3])
{
    rounding::V3 p[3];
    for (int i = 0; i < 3; ++i)
        p[i] = {corner[i]->position[0], corner[i]->position[1], corner[i]->position[2]};
    using namespace rounding;
    const V3 x{at[0], at[1], at[2]}, n = cross(sub(p[1], p[0]), sub(p[2], p[0]));
    const float whole = dot(n, n);
    if (!(whole > 0.0f))
        return ways[0];
    float share[3];
    for (int i = 0; i < 3; ++i)
        share[i] = std::clamp(dot(cross(sub(p[(i + 1) % 3], x), sub(p[(i + 2) % 3], x)), n) / whole, 0.0f, 1.0f);
    float sum[4]{};
    for (int i = 0; i < 3; ++i)
    {
        float w[4];
        unpackWay(ways[i], w);
        for (int k = 0; k < 4; ++k)
            sum[k] += share[i] * w[k];
    }
    return packWay(sum, sum[3]);
}

class RoundNear
{
  public:
    using V3 = rounding::V3;
    // Every triangle of `run` that comes near the box `least` to `most`.
    void add(const KeptVertices &run, bool strip, const V3 &least, const V3 &most)
    {
        const std::vector<Vertex> &v = run.vertices;
        const auto at = [&](uint32_t i) { return V3{v[i].position[0], v[i].position[1], v[i].position[2]}; };
        for (size_t p = 0; p < run.pieces.size(); ++p)
        {
            const uint32_t to = p + 1u < run.pieces.size() ? run.pieces[p + 1u].first : uint32_t(v.size());
            for (uint32_t k = run.pieces[p].first + 2u; k < to; k += strip ? 1u : 3u)
            {
                const std::array<V3, 3> t{at(k - 2u), at(k - 1u), at(k)};
                bool in = true;
                for (int i = 0; i < 3 && in; ++i)
                    in = std::max({t[0][i], t[1][i], t[2][i]}) >= least[i] && std::min({t[0][i], t[1][i], t[2][i]}) <= most[i];
                if (in && t[0] != t[1] && t[1] != t[2] && t[0] != t[2])
                    m_triangles.push_back(t);
            }
        }
    }
    // Once all are in. `cell`: about an edge long.
    void ready(float cell)
    {
        m_size = std::max(cell, 1.0e-3f);
        for (uint32_t t = 0; t < m_triangles.size(); ++t)
        {
            int32_t a[3], b[3];
            box(m_triangles[t], a, b);
            if (int64_t(b[0] - a[0] + 1) * (b[1] - a[1] + 1) * (b[2] - a[2] + 1) > 512)
            {
                m_large.push_back(t);
                continue;
            }
            for (int32_t x = a[0]; x <= b[0]; ++x)
                for (int32_t y = a[1]; y <= b[1]; ++y)
                    for (int32_t z = a[2]; z <= b[2]; ++z)
                        m_cells[key(x, y, z)].push_back(t);
        }
    }
    // Whether something not joined to the edge a-b lies between `from` and `to`.
    bool between(const V3 &from, const V3 &to, const V3 &a, const V3 &b) const
    {
        int32_t lo[3], hi[3];
        box({from, to, to}, lo, hi);
        for (const uint32_t t : m_large)
            if (hit(m_triangles[t], from, to, a, b))
                return true;
        for (int32_t x = lo[0]; x <= hi[0]; ++x)
            for (int32_t y = lo[1]; y <= hi[1]; ++y)
                for (int32_t z = lo[2]; z <= hi[2]; ++z)
                    if (const auto it = m_cells.find(key(x, y, z)); it != m_cells.end())
                        for (const uint32_t t : it->second)
                            if (hit(m_triangles[t], from, to, a, b))
                                return true;
        return false;
    }
    // Whether another triangle than the one whose third corner is `c` has the edge a-b: what goes on there
    // keeps its line, and so must this.
    bool shared(const V3 &a, const V3 &b, const V3 &c) const
    {
        const auto has = [&](const std::array<V3, 3> &t) {
            const auto is = [&](const V3 &p) { return std::find(t.begin(), t.end(), p) != t.end(); };
            return is(a) && is(b) && !is(c);
        };
        for (const uint32_t t : m_large)
            if (has(m_triangles[t]))
                return true;
        int32_t lo[3], hi[3];
        box({a, a, a}, lo, hi);
        const auto it = m_cells.find(key(lo[0], lo[1], lo[2]));
        return it != m_cells.end() && std::any_of(it->second.begin(), it->second.end(), [&](uint32_t t) { return has(m_triangles[t]); });
    }
    // The small ball the triangle is a part of, no larger across than `across`: its corners on a sphere,
    // every side about as far from the middle, and most of the way round (what never faces the player is
    // often left out). The game's lists end where they are full, and leave a ball in two.
    bool ball(const std::array<V3, 3> &from, float across, V3 &middle) const
    {
        using namespace rounding;
        std::vector<std::array<V3, 3>> all{from};
        V3 least = from[0], most = from[0];
        const auto same = [](const std::array<V3, 3> &a, const std::array<V3, 3> &b) {
            return std::all_of(a.begin(), a.end(), [&](const V3 &p) { return std::find(b.begin(), b.end(), p) != b.end(); });
        };
        for (size_t n = 0; n < all.size(); ++n)
        {
            const std::array<V3, 3> t = all[n];
            for (const V3 &p : t)
                for (int k = 0; k < 3; ++k)
                {
                    least[k] = std::min(least[k], p[k]);
                    most[k] = std::max(most[k], p[k]);
                }
            for (int k = 0; k < 3; ++k)
                if (most[k] - least[k] > across)
                    return false;
            for (int e = 0; e < 3; ++e)
            {
                const V3 &a = t[size_t(e)], &b = t[size_t((e + 1) % 3)];
                const std::array<V3, 3> *other = nullptr;
                const auto look = [&](uint32_t i) {
                    const auto &o = m_triangles[i];
                    if (std::find(o.begin(), o.end(), a) == o.end() || std::find(o.begin(), o.end(), b) == o.end() || same(t, o))
                        return true;
                    if (other && !same(*other, o))
                        return false; // three sides meet there
                    other = &o;
                    return true;
                };
                int32_t lo[3], hi[3];
                box({a, a, a}, lo, hi);
                const auto cell = m_cells.find(key(lo[0], lo[1], lo[2]));
                if (!std::all_of(m_large.begin(), m_large.end(), look) ||
                    (cell != m_cells.end() && !std::all_of(cell->second.begin(), cell->second.end(), look)))
                    return false;
                if (other && std::none_of(all.begin(), all.end(), [&](const auto &had) { return same(had, *other); }))
                    all.push_back(*other);
            }
            if (all.size() > 200u)
                return false;
        }
        if (all.size() < 20u)
            return false;
        // The sphere nearest to all corners: |p|^2 = 2 m.p + d, from the first corner on.
        double sums[4][5] = {};
        for (const auto &t : all)
            for (const V3 &p : t)
            {
                const V3 q = sub(p, from[0]);
                const double row[5] = {2.0 * q[0], 2.0 * q[1], 2.0 * q[2], 1.0, double(dot(q, q))};
                for (int i = 0; i < 4; ++i)
                    for (int k = 0; k < 5; ++k)
                        sums[i][k] += row[i] * row[k];
            }
        for (int i = 0; i < 4; ++i)
        {
            int best = i;
            for (int k = i + 1; k < 4; ++k)
                if (std::fabs(sums[k][i]) > std::fabs(sums[best][i]))
                    best = k;
            std::swap(sums[i], sums[best]);
            if (std::fabs(sums[i][i]) < 1.0e-9)
                return false; // all in one plane
            for (int k = 0; k < 4; ++k)
                if (k != i)
                    for (int j = 4; j >= i; --j)
                        sums[k][j] -= sums[k][i] / sums[i][i] * sums[i][j];
        }
        for (int k = 0; k < 3; ++k)
            middle[k] = from[0][k] + float(sums[k][4] / sums[k][k]);
        float inner = 1.0e30f, outer = 0.0f, nearest = 1.0e30f, skin = 0.0f;
        for (const auto &t : all)
        {
            const V3 lean = cross(sub(t[1], t[0]), sub(t[2], t[0]));
            skin += 0.5f * length(lean);
            inner = std::min(inner, std::fabs(dot(sub(t[0], middle), lean)) / std::max(length(lean), 1.0e-12f));
            for (const V3 &p : t)
            {
                const float far = length(sub(p, middle));
                outer = std::max(outer, far);
                nearest = std::min(nearest, far);
            }
        }
        // (The airship bay's balls have 0.78, 0.94 and 0.48; a cube 0.58, the nearest other thing there 0.42.)
        return inner > 0.72f * outer && nearest > 0.90f * outer && skin > 0.42f * 12.566f * outer * outer;
    }

  private:
    void box(const std::array<V3, 3> &t, int32_t lo[3], int32_t hi[3]) const
    {
        for (int i = 0; i < 3; ++i)
        {
            lo[i] = int32_t(std::floor(std::min({t[0][i], t[1][i], t[2][i]}) / m_size));
            hi[i] = int32_t(std::floor(std::max({t[0][i], t[1][i], t[2][i]}) / m_size));
        }
    }
    static uint64_t key(int32_t x, int32_t y, int32_t z)
    {
        return (uint64_t(uint32_t(x)) & 0x1FFFFFu) << 42 | (uint64_t(uint32_t(y)) & 0x1FFFFFu) << 21 | (uint64_t(uint32_t(z)) & 0x1FFFFFu);
    }
    static bool hit(const std::array<V3, 3> &t, const V3 &from, const V3 &to, const V3 &a, const V3 &b)
    {
        using namespace rounding;
        for (const V3 &c : t)
            if (c == a || c == b)
                return false; // the same surface, or another coat of it, which bulges as this does
        const V3 way = sub(to, from), e1 = sub(t[1], t[0]), e2 = sub(t[2], t[0]), p = cross(way, e2);
        const float det = dot(e1, p);
        if (std::fabs(det) < 1.0e-12f)
            return false;
        const V3 s = sub(from, t[0]), q = cross(s, e1);
        const float u = dot(s, p) / det, v = dot(way, q) / det, on = dot(e2, q) / det;
        return u >= -0.01f && v >= -0.01f && u + v <= 1.01f && on >= 0.0f && on <= 1.0f;
    }
    float m_size = 1.0f;
    std::vector<std::array<V3, 3>> m_triangles;
    std::vector<uint32_t> m_large;
    std::unordered_map<uint64_t, std::vector<uint32_t>> m_cells;
};

inline Rounded roundOff(const KeptVertices &run, bool strip, const RoundWish &wish)
{
    using namespace rounding;
    const std::vector<Vertex> &v = run.vertices;
    const uint32_t own = uint32_t(v.size());
    const bool boned = run.bones.size() == v.size() && !v.empty();
    Rounded out;
    if (own < 3u || !placed(run) || !std::isfinite(wish.up[0] + wish.up[1] + wish.up[2] + wish.most))
        return out;

    // Corners at one place that move with the same bones are one corner.
    std::vector<uint32_t> place(own);
    std::vector<V3> at;
    {
        std::unordered_map<PlaceKey, uint32_t, PlaceHash> seen;
        seen.reserve(own * 2u);
        for (uint32_t i = 0; i < own; ++i)
        {
            PlaceKey key{};
            for (int k = 0; k < 3; ++k)
            {
                const float p = v[i].position[k] + 0.0f; // no minus nought
                std::memcpy(&key.word[k], &p, 4u);
            }
            if (boned)
            {
                std::memcpy(&key.word[3], run.bones[i].at, 4u);
                std::memcpy(&key.word[4], run.bones[i].weight, 16u);
            }
            const auto [it, added] = seen.try_emplace(key, uint32_t(at.size()));
            if (added)
                at.push_back({v[i].position[0], v[i].position[1], v[i].position[2]});
            place[i] = it->second;
        }
    }

    // The triangles, each place's three once.
    struct Triangle
    {
        uint32_t p[3];
        V3 way;
        bool level = false;
        int32_t part = -1;
    };
    std::vector<Triangle> triangles;
    triangles.reserve(own);
    struct Edge
    {
        uint32_t with[2] = {~0u, ~0u};
        uint32_t count = 0u;
    };
    std::unordered_map<uint64_t, Edge> edges;
    edges.reserve(own * 3u);
    const auto edgeKey = [](uint32_t a, uint32_t b) { return a < b ? uint64_t(a) << 32 | b : uint64_t(b) << 32 | a; };
    {
        std::unordered_set<uint64_t> seen;
        seen.reserve(own * 2u);
        for (size_t p = 0; p < run.pieces.size(); ++p)
        {
            const uint32_t from = run.pieces[p].first, to = p + 1u < run.pieces.size() ? run.pieces[p + 1u].first : own;
            for (uint32_t k = from + 2u; k < to; k += strip ? 1u : 3u)
            {
                uint32_t a = place[k - 2u], b = place[k - 1u], c = place[k];
                if (a == b || b == c || a == c)
                    continue;
                const V3 lean = cross(sub(at[b], at[a]), sub(at[c], at[a]));
                const float size = length(lean);
                if (!(size > 1.0e-9f))
                    continue;
                uint32_t s[3] = {a, b, c};
                std::sort(s, s + 3);
                if (!seen.insert(uint64_t(s[0]) << 42 ^ uint64_t(s[1]) << 21 ^ s[2]).second)
                    continue; // the back of a sheet
                Triangle t{{a, b, c}, {lean[0] / size, lean[1] / size, lean[2] / size}};
                t.level = wish.scenery && std::fabs(t.way[0] * wish.up[0] + t.way[1] * wish.up[1] + t.way[2] * wish.up[2]) > 0.64f;
                const uint32_t mine = uint32_t(triangles.size());
                triangles.push_back(t);
                for (int e = 0; e < 3; ++e)
                {
                    Edge &edge = edges[edgeKey(t.p[e], t.p[(e + 1) % 3])];
                    if (edge.count < 2u)
                        edge.with[edge.count] = mine;
                    ++edge.count;
                }
            }
        }
    }

    // Which way each faces is only known by its neighbours: a strip turns by turns, and some of the
    // game's things are drawn from both sides. All that hang together are turned alike; a whole part
    // turned about changes nothing below.
    std::vector<uint32_t> next;
    int32_t parts = 0;
    for (uint32_t t = 0; t < triangles.size(); ++t)
    {
        if (triangles[t].part >= 0)
            continue;
        triangles[t].part = parts;
        next.assign(1u, t);
        while (!next.empty())
        {
            const Triangle here = triangles[next.back()];
            const uint32_t mine = next.back();
            next.pop_back();
            for (int e = 0; e < 3; ++e)
            {
                const uint32_t a = here.p[e], b = here.p[(e + 1) % 3];
                const Edge &edge = edges[edgeKey(a, b)];
                if (edge.count != 2u)
                    continue;
                Triangle &other = triangles[edge.with[0] == mine ? edge.with[1] : edge.with[0]];
                if (other.part >= 0)
                    continue;
                other.part = parts;
                // Alike when it runs along the edge the other way.
                for (int f = 0; f < 3; ++f)
                    if (other.p[f] == a && other.p[(f + 1) % 3] == b)
                    {
                        std::swap(other.p[0], other.p[1]);
                        other.way = {-other.way[0], -other.way[1], -other.way[2]};
                        break;
                    }
                next.push_back(edge.with[0] == mine ? edge.with[1] : edge.with[0]);
            }
        }
        ++parts;
    }

    // Of the place: which parts are round about an upright axis. Their sides look every way, in five
    // steps or more, and none takes much more than its share; a block's bevelled corners do not
    // make it round.
    std::vector<uint8_t> stays(size_t(parts), uint8_t(0));
    if (wish.scenery)
    {
        constexpr int kWays = 48; // of 7.5 degrees
        const V3 up{wish.up[0], wish.up[1], wish.up[2]};
        V3 x = cross(up, std::fabs(up[0]) < 0.8f ? V3{1.0f, 0.0f, 0.0f} : V3{0.0f, 0.0f, 1.0f});
        const float size = std::max(length(x), 1.0e-6f);
        x = {x[0] / size, x[1] / size, x[2] / size};
        const V3 z = cross(up, x);
        std::vector<std::array<float, kWays>> looks(size_t(parts), std::array<float, kWays>{});
        for (const Triangle &t : triangles)
            if (!t.level)
            {
                const V3 lean = cross(sub(at[t.p[1]], at[t.p[0]]), sub(at[t.p[2]], at[t.p[0]]));
                const float turned = std::atan2(dot(t.way, z), dot(t.way, x)); // in no number at all for a side that looks nowhere
                if (!std::isfinite(turned))
                    continue;
                const int way = int((turned / 6.2831853f + 1.0f) * float(kWays)) % kWays;
                looks[size_t(t.part)][size_t(way)] += length(lean);
            }
        for (size_t part = 0; part < size_t(parts); ++part)
        {
            const auto &l = looks[part];
            float whole = 0.0f, squares = 0.0f;
            int sides = 0, gap = 0, widest = 0;
            for (const float a : l)
                whole += a;
            // Neighbouring ways are one side.
            float side = 0.0f;
            int from = 0;
            while (from < kWays && l[size_t(from)] > 0.002f * whole)
                ++from;
            for (int i = 0; i <= kWays; ++i)
            {
                const float a = i < kWays ? l[size_t((from + i) % kWays)] : 0.0f;
                if (a > 0.002f * whole)
                {
                    side += a;
                    gap = 0;
                    continue;
                }
                widest = std::max(widest, ++gap);
                if (side > 0.0f)
                {
                    ++sides;
                    squares += side * side;
                }
                side = 0.0f;
            }
            const float even = squares > 0.0f ? whole * whole / squares : 0.0f;
            // (A surface so finely turned that its ways run together is round as it is.)
            stays[part] = !(sides >= 5 && widest * 360 / kWays < 80 && even >= 0.68f * float(sides));
        }
    }

    // Of the place too: small balls. No foot stands on one, and all of it bends, what looks up and down as
    // well, by its middle alone: what the next run has of it bends alike.
    std::vector<uint8_t> ball(size_t(parts), uint8_t(0));
    std::vector<V3> middles(size_t(parts), V3{});
    if (wish.scenery && wish.near)
    {
        std::vector<uint8_t> asked(size_t(parts), uint8_t(0));
        for (const Triangle &t : triangles)
            if (const size_t part = size_t(t.part); !asked[part])
            {
                asked[part] = 1u;
                ball[part] = wish.near->ball({at[t.p[0]], at[t.p[1]], at[t.p[2]]}, kBall * wish.most, middles[part]);
                if (ball[part])
                    stays[part] = 0u;
            }
    }

    // The surface's way at each corner of each part, by the angles that meet there; none where the
    // part ends, which has no other side to lean on.
    struct Lean
    {
        V3 way{};
        bool end = false;
        // On the open rim of something round: out from its middle, and how softly the rim turns there.
        V3 out{};
        float rim = 0.0f;
    };
    std::unordered_map<uint64_t, Lean> leans;
    leans.reserve(at.size() * 2u);
    const auto leanKey = [](uint32_t p, int32_t part) { return uint64_t(p) << 32 | uint32_t(part); };
    for (const Triangle &t : triangles)
        for (int i = 0; i < 3; ++i)
        {
            const uint32_t p = t.p[i], q = t.p[(i + 1) % 3], r = t.p[(i + 2) % 3];
            const V3 a = sub(at[q], at[p]), b = sub(at[r], at[p]);
            const float angle = std::acos(std::clamp(dot(a, b) / std::max(length(a) * length(b), 1.0e-12f), -1.0f, 1.0f));
            Lean &l = leans[leanKey(p, t.part)];
            for (int k = 0; k < 3; ++k)
                l.way[k] += t.way[k] * angle;
            l.end = l.end || edges[edgeKey(p, q)].count != 2u || edges[edgeKey(p, r)].count != 2u;
        }
    for (auto &[key, l] : leans)
    {
        const float size = length(l.way);
        if (size > 1.0e-4f)
            for (float &x : l.way)
                x /= size;
        else
            l.end = true;
    }

    for (auto &[key, l] : leans)
        if (const size_t part = uint32_t(key); ball[part])
        {
            const V3 from = sub(at[uint32_t(key >> 32)], middles[part]);
            const float size = std::max(length(from), 1.0e-12f);
            l.way = {from[0] / size, from[1] / size, from[2] / size};
            l.end = false;
            l.rim = 1.0f;
        }

    // The open ends of what is round: a pillar in one piece has no corner but on its rims, and was as flat
    // as before. A rim is bent by its own corners alone.
    if (wish.scenery)
    {
        const V3 up{wish.up[0], wish.up[1], wish.up[2]};
        struct Rim
        {
            uint32_t to[2] = {0u, 0u};
            int count = 0;
        };
        std::unordered_map<uint64_t, Rim> rims;
        for (const auto &[key, edge] : edges)
        {
            if (edge.count != 1u)
                continue;
            const Triangle &t = triangles[edge.with[0]];
            if (t.level || stays[size_t(t.part)] || ball[size_t(t.part)])
                continue;
            const uint32_t a = uint32_t(key >> 32), b = uint32_t(key);
            const uint32_t c = t.p[0] != a && t.p[0] != b ? t.p[0] : t.p[1] != a && t.p[1] != b ? t.p[1] : t.p[2];
            const bool goesOn = wish.near && wish.near->shared(at[a], at[b], at[c]);
            for (const auto &[p, q] : {std::pair(a, b), std::pair(b, a)})
            {
                Rim &rim = rims[leanKey(p, t.part)];
                if (rim.count < 2)
                    rim.to[rim.count] = q;
                rim.count += goesOn ? 3 : 1;
            }
        }
        const auto level = [&](const V3 &d) { // its level part, of length 1; none where it climbs
            const float climbs = dot(d, up);
            const V3 l{d[0] - climbs * up[0], d[1] - climbs * up[1], d[2] - climbs * up[2]};
            const float size = length(l);
            return size > 0.8f * length(d) && size > 0.0f ? V3{l[0] / size, l[1] / size, l[2] / size} : V3{};
        };
        for (const auto &[key, rim] : rims)
        {
            if (rim.count != 2)
                continue;
            Lean &l = leans[key];
            const V3 &here = at[uint32_t(key >> 32)];
            const V3 in = level(sub(here, at[rim.to[0]])), on = level(sub(at[rim.to[1]], here));
            V3 out_ = cross(up, V3{in[0] + on[0], in[1] + on[1], in[2] + on[2]});
            const float size = length(out_), side = dot(out_, l.way);
            if (size < 0.5f || std::fabs(side) < 0.5f * size)
                continue;
            for (int k = 0; k < 3; ++k)
                l.out[k] = out_[k] / (side < 0.0f ? -size : size);
            l.rim = ramp(0.09f, 0.50f, dot(in, on));
        }
    }

    // How far each corner's way holds: not at all where a sharp turn meets it.
    std::unordered_map<uint64_t, float> holds;
    holds.reserve(leans.size());
    std::vector<int32_t> partAt(own, -1);
    for (const auto &[key, edge] : edges)
    {
        if (edge.count != 2u)
            continue;
        const Triangle &s = triangles[edge.with[0]], &t = triangles[edge.with[1]];
        const float soft = s.part == t.part ? ramp(0.35f, 0.75f, dot(s.way, t.way)) : 0.0f;
        for (const uint32_t p : {uint32_t(key >> 32), uint32_t(key)})
            for (const int32_t part : {s.part, t.part})
            {
                const auto [it, added] = holds.try_emplace(leanKey(p, part), soft);
                if (!added)
                    it->second = std::min(it->second, soft);
            }
    }
    for (const auto &[key, l] : leans)
        if (ball[uint32_t(key)])
            holds[key] = 1.0f;
    out.ways.assign(size_t(own) + roundedMore(own, wish.parts), 0u);
    {
        std::unordered_map<uint32_t, int32_t> first; // the part a place is of (of the first triangle there)
        for (const Triangle &t : triangles)
            for (const uint32_t p : t.p)
                first.try_emplace(p, t.part);
        for (uint32_t i = 0; i < own; ++i)
            if (const auto part = first.find(place[i]); part != first.end())
            {
                const uint64_t key = leanKey(place[i], part->second);
                const V3 &way = leans[key].way;
                const auto h = holds.find(key);
                if (length(way) > 0.5f && h != holds.end())
                    out.ways[i] = packWay(way.data(), h->second);
            }
    }
    if (wish.parts < 2)
        return out;
    const auto wayOf = [&](std::initializer_list<std::pair<uint32_t, float>> from) {
        float sum[4]{};
        for (const auto &[i, share] : from)
        {
            float w[4];
            unpackWay(out.ways[i], w);
            const float turned = w[0] * sum[0] + w[1] * sum[1] + w[2] * sum[2] < 0.0f ? -share : share;
            for (int k = 0; k < 3; ++k)
                sum[k] += w[k] * turned;
            sum[3] += w[3] * share;
        }
        const float size = std::sqrt(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]);
        for (int k = 0; k < 3; ++k)
            sum[k] /= std::max(size, 1.0e-6f);
        return packWay(sum, sum[3]);
    };

    // What an edge's two inner points of the curve leave its straight line by.
    struct Curve
    {
        V3 nearA{}, nearB{}; // a the place of the lower number
        bool bends = false;
    };
    std::unordered_map<uint64_t, Curve> curves;
    curves.reserve(edges.size());
    for (const auto &[key, edge] : edges)
    {
        Curve &c = curves[key];
        ++out.edges;
        if (edge.count != 2u && edge.count != 1u)
            continue;
        const Triangle &s = triangles[edge.with[0]], &t = triangles[edge.with[edge.count - 1u]];
        if (s.part != t.part || ((s.level || t.level) && !ball[size_t(s.part)]) || stays[size_t(s.part)])
            continue;
        const uint32_t a = uint32_t(key >> 32), b = uint32_t(key);
        const Lean &la = leans[leanKey(a, s.part)], &lb = leans[leanKey(b, s.part)];
        // Soft up to 60 degrees, a corner from 85 on.
        const float soft = ball[size_t(s.part)] ? 1.0f : edge.count == 1u ? std::min(la.rim, lb.rim) : ramp(0.09f, 0.50f, dot(s.way, t.way));
        if (soft <= 0.0f)
            continue;
        const V3 along = sub(at[b], at[a]);
        const float far = length(along);
        const auto bend = [&](const Lean &l, float side, V3 &to) {
            if (l.end && l.rim <= 0.0f)
                return;
            const V3 &way = l.end ? l.out : l.way;
            // Never past a fifth of the edge.
            const float w = std::clamp(side * dot(along, way), -0.6f * far, 0.6f * far) * soft / 3.0f;
            for (int k = 0; k < 3; ++k)
                to[k] = -w * way[k];
        };
        bend(la, 1.0f, c.nearA);
        bend(lb, -1.0f, c.nearB);
        const float leaves = std::max(length(c.nearA), length(c.nearB));
        if (leaves > wish.most)
            for (int k = 0; k < 3; ++k)
            {
                c.nearA[k] *= wish.most / leaves;
                c.nearB[k] *= wish.most / leaves;
            }
        c.bends = leaves > 1.0e-3f * far;
        for (int step = 1; c.bends && wish.near && step < 4; ++step)
        {
            const float on = 0.25f * float(step), u = 1.0f - on;
            V3 from, to;
            for (int k = 0; k < 3; ++k)
            {
                const float flat = at[a][k] * u + at[b][k] * on, out_ = 3.0f * u * on * (u * c.nearA[k] + on * c.nearB[k]);
                from[k] = flat - 0.4f * out_;
                to[k] = flat + 1.6f * out_;
            }
            if (wish.near->between(from, to, at[a], at[b]))
                c = Curve{};
        }
        out.curved += c.bends;
    }

    // The new corners.
    out.vertices.resize(roundedMore(own, wish.parts));
    if (boned)
        out.bones.resize(out.vertices.size());
    const auto mix = [&](const Vertex &a, const Vertex &b, float share, Vertex &to) {
        const float rest = 1.0f - share;
        for (int k = 0; k < 2; ++k)
            to.uv[k] = a.uv[k] * rest + b.uv[k] * share;
        for (int k = 0; k < 4; ++k)
            to.color[k] = a.color[k] * rest + b.color[k] * share;
        to.fog = a.fog * rest + b.fog * share;
    };
    for (size_t p = 0; p < run.pieces.size(); ++p)
    {
        const uint32_t from = run.pieces[p].first, to = p + 1u < run.pieces.size() ? run.pieces[p + 1u].first : own;
        for (uint32_t i = from; i < to; ++i)
            for (uint32_t apart = 1u; apart <= 2u; ++apart)
            {
                const uint32_t j = i + apart;
                if (j >= to)
                {
                    for (uint32_t step = 1u; step < uint32_t(wish.parts); ++step)
                        out.vertices[roundedAt(i, j, step, uint32_t(wish.parts), own) - own] = v[i];
                    continue;
                }
                const auto it = curves.find(edgeKey(place[i], place[j]));
                for (uint32_t step = 1u; step < uint32_t(wish.parts); ++step)
                {
                    const uint32_t slot = roundedAt(i, j, step, uint32_t(wish.parts), own) - own;
                    Vertex &made = out.vertices[slot];
                    // A straight edge has none: its corner stands there, and a flat triangle is drawn as
                    // it was, to the bit. Cut in four it would no longer meet the depth of what lies on it.
                    if (it == curves.end() || !it->second.bends)
                    {
                        const uint32_t nearest = 2u * step <= uint32_t(wish.parts) ? i : j;
                        made = v[nearest];
                        out.ways[own + slot] = out.ways[nearest];
                        if (boned)
                            out.bones[slot] = run.bones[nearest];
                        continue;
                    }
                    const float share = float(step) / float(wish.parts);
                    mix(v[i], v[j], share, made);
                    out.ways[own + slot] = wayOf({{i, 1.0f - share}, {j, share}});
                    // The place and the bones by the edge alone, whichever triangle asks: to the bit.
                    const bool turned = place[i] > place[j];
                    const uint32_t a = turned ? j : i, b = turned ? i : j;
                    const uint32_t steps = turned ? uint32_t(wish.parts) - step : step;
                    const float t = float(steps) / float(wish.parts), u = 1.0f - t;
                    for (int k = 0; k < 3; ++k)
                    {
                        made.position[k] = v[a].position[k] * u + v[b].position[k] * t +
                                           3.0f * u * t * (u * it->second.nearA[k] + t * it->second.nearB[k]);
                    }
                    if (boned)
                        out.bones[slot] = between(run.bones[a], run.bones[b], t);
                }
            }
        if (wish.parts != 3)
            continue;
        for (uint32_t i = from; i < to; ++i)
        {
            const uint32_t slot = roundedMiddle(i, own) - own;
            Vertex &made = out.vertices[slot];
            made = v[i];
            out.ways[own + slot] = out.ways[i];
            if (boned)
                out.bones[slot] = run.bones[i];
            if (i + 2u >= to)
                continue;
            bool bends = false;
            for (const auto &[a, b] : {std::pair(i, i + 1u), std::pair(i + 1u, i + 2u), std::pair(i, i + 2u)})
                if (const auto it = curves.find(edgeKey(place[a], place[b])); it != curves.end())
                    bends = bends || it->second.bends;
            if (!bends)
                continue;
            Vertex half;
            mix(v[i], v[i + 1u], 0.5f, half);
            mix(half, v[i + 2u], 1.0f / 3.0f, made);
            out.ways[own + slot] = wayOf({{i, 1.0f / 3.0f}, {i + 1u, 1.0f / 3.0f}, {i + 2u, 1.0f / 3.0f}});
            V3 leaves{};
            for (const auto &[a, b] : {std::pair(i, i + 1u), std::pair(i + 1u, i + 2u), std::pair(i, i + 2u)})
                if (const auto it = curves.find(edgeKey(place[a], place[b])); it != curves.end())
                    for (int k = 0; k < 3; ++k)
                        leaves[k] += (it->second.nearA[k] + it->second.nearB[k]) / 6.0f;
            for (int k = 0; k < 3; ++k)
                made.position[k] = (v[i].position[k] + v[i + 1u].position[k] + v[i + 2u].position[k]) / 3.0f + leaves[k];
            if (boned)
                out.bones[slot] = between(between(run.bones[i], run.bones[i + 1u], 0.5f), run.bones[i + 2u], 1.0f / 3.0f);
        }
    }
    return out;
}
} // namespace dq8::gfx::native::logic
