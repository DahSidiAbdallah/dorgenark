#pragma once

// Grass where the game's ground is painted with it (Rogue Galaxy: added; the "grass" setting;
// native_grass.cpp draws it, shaders/grass.vert). Everything is worked out from the place itself:
// a clump stands where the ground's own texture is green, in that very colour, lit by the
// corner colours the ground is lit by; not under a path laid over the ground, not in water, not
// inside a rock. The same spot has the same clump every time: nothing here is drawn by lot.
//
// Units: 20 to a metre, y up.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace dq8::gfx::native::logic
{

constexpr float kTile = 160.0f;    // a side of the squares the clumps are made in
constexpr int kTileClumps = 36;    // clumps along it: one each 4.4 units, 22 cm
constexpr uint32_t kMostClumps = uint32_t(kTileClumps * kTileClumps);
constexpr uint32_t kMostPlants = kMostClumps + 1500u; // with what climbs its walls

// A corner of the ground: in the world, its place in the texture (in texels), its colour (0x80 is 1).
struct GroundCorner
{
    float at[3];
    float uv[2];
    uint8_t colour[4];
};

// The texture of a piece, to read a colour from.
struct GroundPicture
{
    std::shared_ptr<const std::vector<uint8_t>> texels, palette; // palette: of an index picture
    uint32_t width = 0u, height = 0u, entries = 0u;
    uint8_t wrap[2] = {0, 0}; // the GS's: 0 repeat, 1 clamp, 2 region clamp, 3 region repeat
    uint16_t region[2][2] = {};
    bool alpha = true; // the texel's alpha counts

    static int wrapped(int a, int size, int mode, const uint16_t *region)
    {
        if (mode == 1)
            return std::clamp(a, 0, size - 1);
        if (mode == 2)
            a = std::clamp(a, int(region[0]), int(region[1]));
        else if (mode == 3)
            a = (a & int(region[0])) | int(region[1]);
        else
            a = ((a % size) + size) % size;
        return std::clamp(a, 0, size - 1);
    }
    // The whole picture's, of what shows of it.
    std::array<float, 3> mean() const
    {
        std::array<float, 3> sum{};
        float many = 0.0f;
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 8; ++x)
            {
                const auto t = about((float(x) + 0.5f) * float(width) / 8.0f, (float(y) + 0.5f) * float(height) / 8.0f);
                for (int i = 0; i < 3; ++i)
                    sum[i] += t[i] * t[3];
                many += t[3];
            }
        for (float &c : sum)
            c = many > 0.0f ? std::max(c / many, 0.01f) : 1.0f;
        return sum;
    }
    // The mean of nine texels about a spot, two apart: a clump has the colour of the ground there
    // and not of one dot of it. 0..1, alpha 1 at 0x80.
    std::array<float, 4> about(float u, float v) const
    {
        std::array<float, 4> sum{};
        if (!texels || width == 0u || height == 0u)
            return sum;
        for (int k = 0; k < 9; ++k)
        {
            const int x = wrapped(int(std::floor(u)) + (k % 3 - 1) * 2, int(width), wrap[0], region[0]);
            const int y = wrapped(int(std::floor(v)) + (k / 3 - 1) * 2, int(height), wrap[1], region[1]);
            const size_t at = size_t(y) * width + size_t(x);
            const uint8_t *t = nullptr;
            if (palette)
            {
                if (at >= texels->size() || entries == 0u)
                    return {};
                const size_t entry = std::min<uint32_t>((*texels)[at], entries - 1u);
                if (entry * 4u + 4u > palette->size())
                    return {};
                t = palette->data() + entry * 4u;
            }
            else
            {
                if (at * 4u + 4u > texels->size())
                    return {};
                t = texels->data() + at * 4u;
            }
            for (int i = 0; i < 3; ++i)
                sum[i] += float(t[i]) / (255.0f * 9.0f);
            sum[3] += alpha ? std::min(float(t[3]) / 128.0f, 1.0f) / 9.0f : 1.0f / 9.0f;
        }
        return sum;
    }
};

// How much a colour is grass, 0 to 1: green over blue, and not less green than red. Dry grass
// is about as red as green; sand and earth are redder, stone has as much blue.
inline float grassy(float r, float g, float b)
{
    const auto step = [](float a, float c, float x) {
        const float t = std::clamp((x - a) / (c - a), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    };
    const float red = g / std::max(r, 1.0e-3f), blue = g / std::max(b, 1.0e-3f);
    // A meadow gone golden has hardly any blue left; earth and sand keep more than half as much.
    return std::max(step(0.94f, 1.08f, red) * step(1.08f, 1.30f, blue), step(0.84f, 0.95f, red) * step(2.2f, 3.0f, blue)) * step(0.03f, 0.08f, g);
}

// A number for a spot of the ground, the same every time.
inline uint32_t spotHash(int32_t x, int32_t z, uint32_t salt = 0u)
{
    uint32_t h = uint32_t(x) * 0x8da6b343u ^ uint32_t(z) * 0xd8163841u ^ salt * 0xcb1ab31fu;
    h ^= h >> 15;
    h *= 0x2c1b3c6du;
    h ^= h >> 12;
    h *= 0x297a2d39u;
    return h ^ (h >> 15);
}
inline float spotNumber(int32_t x, int32_t z, uint32_t salt) { return float(spotHash(x, z, salt) & 0xFFFFFFu) / float(0x1000000); }

// Taller and lower patches some metres wide, 0 to 1.
inline float patches(float x, float z)
{
    const auto smooth = [](float t) { return t * t * (3.0f - 2.0f * t); };
    const float gx = x / 130.0f, gz = z / 130.0f, fx = std::floor(gx), fz = std::floor(gz);
    const int32_t ix = int32_t(fx), iz = int32_t(fz);
    const float u = smooth(gx - fx), v = smooth(gz - fz);
    const float a = spotNumber(ix, iz, 7u), b = spotNumber(ix + 1, iz, 7u), c = spotNumber(ix, iz + 1, 7u), d = spotNumber(ix + 1, iz + 1, 7u);
    return (a + (b - a) * u) * (1.0f - v) + (c + (d - c) * u) * v;
}

enum PlantKind : uint8_t
{
    kBlades = 0,
    kBroad = 1, // a plant of a few broad leaves, or a fern's fronds
    kClimber = 2, // leaves flat on a wall
    kVine = 3,    // a piece of one that hangs down it
};
constexpr float kVinePiece = 8.0f, kVineMost = 64.0f; // how long a piece is; `colour[3]` of one: how far down it begins, of this
// A clump as the shader takes it (grass.vert).
struct Clump
{
    float at[3];
    uint8_t colour[4]; // the ground's here; a: how tall, of 255
    uint8_t seed[4];   // rank: which go first as they thin out; its way round; its wind's beat; PlantKind
    int8_t normal[4];  // the ground's; [3] of what climbs: 127 when the wall is seen from that side alone
};
static_assert(sizeof(Clump) == 24u, "tightly packed, the grass shader's input");

// How much of the clumps stand at a distance, of those the level has: all near, a third at the end.
// (The shader does the same sum.)
inline float grassThere(float distance, float reach)
{
    const float t = std::clamp((distance - 200.0f) / std::max(reach - 200.0f, 1.0f), 0.0f, 1.0f);
    return 1.0f - 0.65f * t * t * (3.0f - 2.0f * t);
}
// Of a tile's clumps, which are in the order of their ranks: how many can show at all from
// `nearest` away. 1.12: a clump grows in over the last eighth.
inline uint32_t clumpsShown(uint32_t count, float level, float nearest, float reach)
{
    if (nearest >= reach)
        return 0u;
    return std::min(count, uint32_t(std::ceil(float(count) * std::min(1.12f * level * grassThere(nearest, reach), 1.0f))));
}

// The ground of the place, as its pieces are drawn: grass, and what lies over it.
class GrassGround
{
public:
    static constexpr size_t kMostTriangles = 400000u;
    static constexpr int32_t kCells = 12;

    void clear() { *this = GrassGround(); }
    bool empty() const { return !m_anyGround; }  // no ground for grass
    bool barren() const { return !m_anyGreen; } // nor a wall for leaves
    size_t triangles() const { return m_triangles.size(); }

    uint32_t picture(GroundPicture p)
    {
        m_pictures.push_back(std::move(p));
        return uint32_t(m_pictures.size() - 1u);
    }

    enum What : uint8_t
    {
        Grass, // its texture is ground with grass
        Mossy, // stone or earth with green on it: lower, and only where it is green
        Over,  // anything else of the place: where it covers the ground none grows
        Water,
        OldWall, // as Mossy, and ivy on what is steep
    };
    // `order`: a layer drawn later lies on top; one that blends lies over one that does not. `front`:
    // which side of it is ever seen, 1 the one its corners' order gives, -1 the other, 0 both.
    void add(const GroundCorner c[3], uint32_t picture, What what, bool blends, uint32_t order, int front = 0)
    {
        if (m_triangles.size() >= kMostTriangles)
            return;
        Triangle t{{c[0], c[1], c[2]}, {}, picture, order + (blends ? 0x80000000u : 0u), what, 0};
        const float *a = c[0].at;
        float e[2][3];
        for (int k = 0; k < 2; ++k)
            for (int i = 0; i < 3; ++i)
                e[k][i] = c[k + 1].at[i] - a[i];
        t.normal[0] = e[0][1] * e[1][2] - e[0][2] * e[1][1];
        t.normal[1] = e[0][2] * e[1][0] - e[0][0] * e[1][2];
        t.normal[2] = e[0][0] * e[1][1] - e[0][1] * e[1][0];
        const float length = std::sqrt(t.normal[0] * t.normal[0] + t.normal[1] * t.normal[1] + t.normal[2] * t.normal[2]);
        if (length < 0.5f)
            return;
        const float up = t.normal[1] < 0.0f ? -1.0f : 1.0f;
        t.front = up < 0.0f ? -front : front;
        for (float &n : t.normal)
            n *= up / length;
        // Too steep to stand on: what is green there climbs. Or (another thing) to cover anything.
        const bool green = what == Grass || what == Mossy || what == OldWall, steep = std::fabs(t.normal[1]) < 0.6f;
        if (std::fabs(t.normal[1]) < 0.12f && !green)
            return;
        const int32_t x0 = tileOf(std::min({c[0].at[0], c[1].at[0], c[2].at[0]})), x1 = tileOf(std::max({c[0].at[0], c[1].at[0], c[2].at[0]}));
        const int32_t z0 = tileOf(std::min({c[0].at[2], c[1].at[2], c[2].at[2]})), z1 = tileOf(std::max({c[0].at[2], c[1].at[2], c[2].at[2]}));
        if (int64_t(x1 - x0 + 1) * int64_t(z1 - z0 + 1) > 1024) // a sky
            return;
        const uint32_t index = uint32_t(m_triangles.size());
        m_triangles.push_back(t);
        m_anyGreen = m_anyGreen || green;
        m_anyGround = m_anyGround || (green && !steep);
        for (int32_t x = x0; x <= x1; ++x)
            for (int32_t z = z0; z <= z1; ++z)
            {
                Tile &tile = m_tiles[keyOf(x, z)];
                if (green)
                    (steep ? tile.walls : tile.grass).push_back(index);
                // A path or a step with green on it covers the lawn under it all the same.
                if (!green || ((what == Mossy || what == OldWall) && std::fabs(t.normal[1]) >= 0.12f))
                    tile.over.push_back(index);
                tile.changed = true;
            }
    }

    // The tiles within `reach` of a place that have grass, for the caller to go through each frame.
    // Asked one by one: with the hills far off a place has tens of thousands.
    template <typename F> void eachTile(float x, float z, float reach, const F &f)
    {
        for (int32_t tx = tileOf(x - reach); tx <= tileOf(x + reach); ++tx)
            for (int32_t tz = tileOf(z - reach); tz <= tileOf(z + reach); ++tz)
                if (const auto it = m_tiles.find(keyOf(tx, tz)); it != m_tiles.end() && !(it->second.grass.empty() && it->second.walls.empty()))
                    f(tx, tz, it->second.changed);
    }
    // How high one stands at a spot: the highest ground no more than a step over `near`, nor far under
    // it. False: none, or water over it.
    bool standsAt(float x, float z, float near, float &y) const
    {
        const auto it = m_tiles.find(keyOf(tileOf(x), tileOf(z)));
        if (it == m_tiles.end())
            return false;
        bool found = false;
        float wet = -1.0e9f;
        for (const std::vector<uint32_t> *of : {&it->second.grass, &it->second.over})
            for (const uint32_t index : *of)
            {
                const Triangle &t = m_triangles[index];
                float w[3], there;
                if (std::fabs(t.normal[1]) < 0.7f || !covers(t, x, z, w, there) || there > near + 30.0f || there < near - 90.0f)
                    continue;
                if (t.what == Water)
                    wet = std::max(wet, there);
                else if (!found || there > y)
                {
                    y = there;
                    found = true;
                }
            }
        return found && wet < y + 0.5f;
    }
    void madeAt(int32_t x, int32_t z)
    {
        if (const auto it = m_tiles.find(keyOf(x, z)); it != m_tiles.end())
            it->second.changed = false;
    }

    // The clumps of a tile, in the order they are to go in as the grass thins out.
    // `sorted` off: every spot asks every triangle, which must come to the same (the tests).
    std::vector<Clump> clumps(int32_t tx, int32_t tz, bool sorted = true) const
    {
        std::vector<Clump> out;
        const auto found = m_tiles.find(keyOf(tx, tz));
        if (found == m_tiles.end())
            return out;
        const Tile &tile = found->second;
        const float step = kTile / float(kTileClumps);
        // The tile in small squares, each with what reaches into it: a town has thousands of
        // triangles in one tile, and asking them all at every spot took longer than a frame.
        const int32_t cells = sorted ? kCells : 1;
        const float cell = kTile / float(cells), west = float(tx) * kTile, north = float(tz) * kTile;
        std::vector<std::vector<uint32_t>> grass(size_t(cells * cells)), over(size_t(cells * cells));
        const auto share = [&](const std::vector<uint32_t> &from, std::vector<std::vector<uint32_t>> &to) {
            for (const uint32_t g : from)
            {
                const GroundCorner *const c = m_triangles[g].corners;
                const auto reach = [&](int axis, float start, int32_t &first, int32_t &last) {
                    const auto [low, high] = std::minmax({c[0].at[axis], c[1].at[axis], c[2].at[axis]});
                    const float slack = 0.01f + 2.0e-4f * (high - low); // covers() takes a hair outside too
                    first = std::clamp(int32_t(std::floor((low - slack - start) / cell)), 0, cells - 1);
                    last = std::clamp(int32_t(std::floor((high + slack - start) / cell)), 0, cells - 1);
                };
                int32_t x0, x1, z0, z1;
                reach(0, west, x0, x1);
                reach(2, north, z0, z1);
                for (int32_t cz = z0; cz <= z1; ++cz)
                    for (int32_t cx = x0; cx <= x1; ++cx)
                        to[size_t(cz * cells + cx)].push_back(g);
            }
        };
        share(tile.grass, grass);
        share(tile.over, over);
        for (int32_t k = 0; k < int32_t(kMostClumps); ++k)
        {
            const int32_t lx = tx * kTileClumps + k % kTileClumps, lz = tz * kTileClumps + k / kTileClumps;
            const float x = (float(lx) + spotNumber(lx, lz, 1u)) * step, z = (float(lz) + spotNumber(lx, lz, 2u)) * step;
            float taken[4];
            int levels = 0;
            const size_t here = size_t(std::clamp(int32_t((z - north) / cell), 0, cells - 1) * cells + std::clamp(int32_t((x - west) / cell), 0, cells - 1));
            for (const uint32_t g : grass[here])
            {
                const Triangle &t = m_triangles[g];
                float w[3], y;
                if (levels == 4 || !covers(t, x, z, w, y))
                    continue;
                bool again = false; // two layers of grass are one
                for (int i = 0; i < levels; ++i)
                    again = again || std::fabs(taken[i] - y) < 4.0f;
                if (again)
                    continue;
                float c[4], texel[3];
                look(t, w, c, texel);
                const float green = greenOf(t, c, texel);
                const bool mossy = t.what == Mossy || t.what == OldWall;
                if (green < (mossy ? 0.40f : 0.25f) || (mossy && spotNumber(lx, lz, 9u) > 0.75f) || covered(over[here], t, x, y, z))
                    continue;
                taken[levels++] = y;
                Clump clump{};
                clump.at[0] = x;
                clump.at[1] = y;
                clump.at[2] = z;
                for (int i = 0; i < 3; ++i)
                {
                    clump.colour[i] = uint8_t(std::clamp(c[i], 0.0f, 1.0f) * 255.0f + 0.5f);
                    clump.normal[i] = int8_t(std::lround(t.normal[i] * 127.0f));
                }
                // Lower at the edges, where the green runs out.
                const float tall = (0.35f + 0.65f * patches(x, z)) * (0.7f + 0.3f * spotNumber(lx, lz, 3u)) * (0.45f + 0.55f * green);
                clump.colour[3] = uint8_t(std::clamp(mossy ? 0.55f * tall : tall, 0.0f, 1.0f) * 255.0f + 0.5f);
                // Here and there, most where the grass is tall, a plant with leaves; none where it is dry
                // or pale, where it stood out like a scrap of paper.
                if (green > 0.6f && c[1] > 1.1f * c[0] && c[1] > 1.35f * c[2] && spotNumber(lx, lz, 8u) < 0.012f + 0.06f * std::max(patches(z + 911.0f, x) - 0.45f, 0.0f))
                {
                    clump.seed[3] = kBroad;
                    clump.colour[3] = uint8_t(150.0f + 105.0f * spotNumber(lx, lz, 3u));
                }
                clump.seed[0] = uint8_t(spotHash(lx, lz, 4u) & 255u);
                clump.seed[1] = uint8_t(spotHash(lx, lz, 5u) & 255u);
                clump.seed[2] = uint8_t(spotHash(lx, lz, 6u) & 255u);
                out.push_back(clump);
            }
        }
        std::stable_sort(out.begin(), out.end(), [](const Clump &a, const Clump &b) { return a.seed[0] < b.seed[0]; });
        if (out.size() > kMostClumps)
            out.resize(kMostClumps);
        // Ranks spread evenly: what is left at half is half, whatever the hash gave this tile.
        for (size_t i = 0; i < out.size(); ++i)
            out[i].seed[0] = uint8_t(i * 256u / out.size());
        return out;
    }

    // What climbs the steep parts in a tile, where they are green: leaves close on the wall, and from
    // some of them a vine hanging down it. In the order they thin out in, as clumps().
    std::vector<Clump> climbers(int32_t tx, int32_t tz, size_t most = kMostPlants - kMostClumps) const
    {
        std::vector<Clump> out;
        const auto found = m_tiles.find(keyOf(tx, tz));
        if (found == m_tiles.end())
            return out;
        constexpr float step = 4.5f;
        const float low[2] = {float(tx) * kTile, float(tz) * kTile};
        std::unordered_map<uint64_t, float> taken; // two walls of one spot are one
        int asked = 0;
        std::vector<size_t> leaves; // where each begins, its vine after it
        for (const uint32_t g : found->second.walls)
        {
            const Triangle &t = m_triangles[g];
            // Spots along the wall and up it, the same whichever triangle asks.
            const int along = std::fabs(t.normal[0]) > std::fabs(t.normal[2]) ? 2 : 0, out_ = 2 - along;
            const float *const a = t.corners[0].at, *const b = t.corners[1].at, *const c = t.corners[2].at;
            // Not on a stair: feet keep it bare.
            if (t.what == OldWall && std::max({a[1], b[1], c[1]}) - std::min({a[1], b[1], c[1]}) < 14.0f)
                continue;
            const float all = (b[along] - a[along]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[along] - a[along]);
            if (std::fabs(all) < 1.0e-3f)
                continue;
            const float from = low[along == 0 ? 0 : 1], across = low[along == 0 ? 1 : 0];
            const int32_t h0 = int32_t(std::floor(std::max(std::min({a[along], b[along], c[along]}), from) / step));
            const int32_t h1 = int32_t(std::floor(std::min(std::max({a[along], b[along], c[along]}), from + kTile) / step));
            const int32_t y0 = int32_t(std::floor(std::min({a[1], b[1], c[1]}) / step));
            const int32_t y1 = std::min(int32_t(std::floor(std::max({a[1], b[1], c[1]}) / step)), y0 + 200);
            for (int32_t h = h0; h <= h1; ++h)
                for (int32_t v = y0; v <= y1; ++v)
                {
                    if (++asked > 150000) // more than any tile has: a wall behind a wall behind a wall
                        break;
                    const uint32_t salt = 50u + uint32_t(along);
                    const float ph = (float(h) + spotNumber(h, v, salt)) * step, pv = (float(v) + spotNumber(h, v, salt + 1u)) * step;
                    float w[3];
                    w[1] = ((ph - a[along]) * (c[1] - a[1]) - (pv - a[1]) * (c[along] - a[along])) / all;
                    w[2] = ((b[along] - a[along]) * (pv - a[1]) - (b[1] - a[1]) * (ph - a[along])) / all;
                    w[0] = 1.0f - w[1] - w[2];
                    if (w[0] < 0.0f || w[1] < 0.0f || w[2] < 0.0f || ph < from || ph >= from + kTile)
                        continue;
                    const float po = a[out_] * w[0] + b[out_] * w[1] + c[out_] * w[2];
                    if (po < across || po >= across + kTile)
                        continue;
                    float seen[4], texel[3];
                    look(t, w, seen, texel);
                    float green = greenOf(t, seen, texel), often = 0.35f + 0.75f * patches(ph * 1.7f, pv * 1.7f);
                    bool ivied = false;
                    if (t.what == OldWall && seen[3] > 0.5f)
                    {
                        // Ivy: patches of some metres with bare wall between, in the wall's own light.
                        const float ivy = std::clamp((patches(ph * 1.4f + 377.0f, pv * 1.4f + po * 0.7f) - 0.57f) / 0.05f, 0.0f, 1.0f);
                        if (std::max(ivy, green) >= 0.40f)
                        {
                            // Leaves of their own colour in the light the wall stands in, however dark its stone.
                            const float tone = 0.80f + 0.35f * spotNumber(h, v, salt + 9u);
                            const float kIvy[3] = {0.27f * tone * tone, 0.43f * tone, 0.15f};
                            for (int i = 0; i < 3; ++i)
                                seen[i] = (t.corners[0].colour[i] * w[0] + t.corners[1].colour[i] * w[1] + t.corners[2].colour[i] * w[2]) / 128.0f * kIvy[i];
                        }
                        if (ivy > green)
                        {
                            green = ivy;
                            often = 0.95f; // thick to its edge
                            ivied = true;
                        }
                    }
                    // Thick in places and thin between, or a wall looks papered.
                    if (green < 0.40f || spotNumber(h, v, salt + 2u) > often)
                        continue;
                    const float side = t.front < 0 ? -1.0f : 1.0f;
                    const uint64_t spot = keyOf(h * 6 + (along >> 1) + 2 * (t.front == 0 ? 0 : t.normal[out_] * side > 0.0f ? 1 : 2), v);
                    if (const auto it = taken.find(spot); it != taken.end() && std::fabs(it->second - po) < 6.0f)
                        continue;
                    taken[spot] = po;
                    Clump clump{};
                    clump.at[along] = ph;
                    clump.at[1] = pv;
                    clump.at[out_] = po;
                    for (int i = 0; i < 3; ++i)
                    {
                        clump.colour[i] = uint8_t(std::clamp(seen[i], 0.0f, 1.0f) * 255.0f + 0.5f);
                        clump.normal[i] = int8_t(std::lround(t.normal[i] * side * 127.0f));
                    }
                    clump.normal[3] = t.front != 0 ? 127 : 0;
                    clump.colour[3] = uint8_t(((ivied ? 0.78f : 0.55f) + (ivied ? 0.22f : 0.45f * green) * spotNumber(h, v, salt + 3u)) * 255.0f);
                    clump.seed[0] = uint8_t(spotHash(h, v, salt + 4u) & 255u);
                    clump.seed[1] = uint8_t(spotHash(h, v, salt + 5u) & 255u);
                    clump.seed[2] = uint8_t(spotHash(h, v, salt + 6u) & 255u);
                    clump.seed[3] = kClimber;
                    leaves.push_back(out.size());
                    out.push_back(clump);
                    if (std::fabs(t.normal[1]) < 0.45f && spotNumber(h, v, salt + 7u) < 0.045f)
                    {
                        const int pieces = 2 + int(spotHash(h, v, salt + 8u) % 4u);
                        clump.seed[3] = kVine;
                        for (int k = 0; k < pieces; ++k)
                        {
                            clump.at[1] = pv - float(k) * kVinePiece;
                            clump.colour[3] = uint8_t(float(k) * kVinePiece / kVineMost * 255.0f + 0.5f);
                            clump.seed[2] = uint8_t(k == pieces - 1 ? 255 : 0); // its end
                            out.push_back(clump);
                        }
                    }
                }
        }
        // A leaf or two alone on a bare wall, where a patch only just touches it: gone (Zerard, 2026-12-27).
        constexpr float kNear = 16.0f;
        const auto cell = [&](const float *at, int x, int y, int z) {
            const auto of = [&](float v, int by) { return uint64_t(uint32_t(int32_t(std::floor(v / kNear)) + by) & 0x1FFFFFu); };
            return of(at[0], x) << 42 | of(at[1], y) << 21 | of(at[2], z);
        };
        std::unordered_map<uint64_t, uint32_t> many;
        for (const size_t l : leaves)
            ++many[cell(out[l].at, 0, 0, 0)];
        size_t kept = 0;
        for (size_t l = 0; l < leaves.size(); ++l)
        {
            const size_t from = leaves[l], to = l + 1u < leaves.size() ? leaves[l + 1u] : out.size();
            uint32_t about = 0u;
            for (int k = 0; k < 27; ++k)
                if (const auto it = many.find(cell(out[from].at, k % 3 - 1, k / 3 % 3 - 1, k / 9 - 1)); it != many.end())
                    about += it->second;
            for (size_t i = from; about >= 5u && i < to; ++i)
                out[kept++] = out[i];
        }
        out.resize(kept);
        std::stable_sort(out.begin(), out.end(), [](const Clump &a, const Clump &b) { return a.seed[0] < b.seed[0]; });
        if (out.size() > most)
            out.resize(most);
        for (size_t i = 0; i < out.size(); ++i)
            out[i].seed[0] = uint8_t(i * 256u / out.size());
        return out;
    }
    // Both together, still in the order they thin out in.
    std::vector<Clump> plants(int32_t tx, int32_t tz) const
    {
        std::vector<Clump> ground = clumps(tx, tz), walls = climbers(tx, tz), out(ground.size() + walls.size());
        std::merge(ground.begin(), ground.end(), walls.begin(), walls.end(), out.begin(),
                   [](const Clump &a, const Clump &b) { return a.seed[0] < b.seed[0]; });
        return out;
    }

    static int32_t tileOf(float v) { return int32_t(std::floor(v / kTile)); }
    static uint64_t keyOf(int32_t x, int32_t z) { return uint64_t(uint32_t(x)) << 32 | uint64_t(uint32_t(z)); }

private:
    struct Triangle
    {
        GroundCorner corners[3];
        float normal[3];
        uint32_t picture;
        uint32_t order;
        What what;
        int front; // the side of `normal` it is seen from: 1 that one, -1 the other, 0 both
    };
    struct Tile
    {
        std::vector<uint32_t> grass, walls, over;
        bool changed = true;
    };

    // Whether a spot lies in a triangle seen from above, how near each corner, and how high there.
    static bool covers(const Triangle &t, float x, float z, float w[3], float &y)
    {
        const float *a = t.corners[0].at, *b = t.corners[1].at, *c = t.corners[2].at;
        const float all = (b[0] - a[0]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[0] - a[0]);
        if (std::fabs(all) < 1.0e-4f)
            return false;
        w[1] = ((x - a[0]) * (c[2] - a[2]) - (z - a[2]) * (c[0] - a[0])) / all;
        w[2] = ((b[0] - a[0]) * (z - a[2]) - (b[2] - a[2]) * (x - a[0])) / all;
        w[0] = 1.0f - w[1] - w[2];
        if (w[0] < -1.0e-4f || w[1] < -1.0e-4f || w[2] < -1.0e-4f)
            return false;
        y = a[1] * w[0] + b[1] * w[1] + c[1] * w[2];
        return true;
    }

    // What is seen of a triangle there: its texel times its corners' colour; a: how solid.
    // `own_`: its texel alone.
    void look(const Triangle &t, const float w[3], float c[4], float *own_ = nullptr) const
    {
        float u = 0.0f, v = 0.0f, own[4] = {};
        for (int k = 0; k < 3; ++k)
        {
            u += t.corners[k].uv[0] * w[k];
            v += t.corners[k].uv[1] * w[k];
            for (int i = 0; i < 4; ++i)
                own[i] += float(t.corners[k].colour[i]) * w[k] / 128.0f;
        }
        const std::array<float, 4> texel = m_pictures[t.picture].about(u, v);
        for (int i = 0; i < 4; ++i)
            c[i] = texel[i] * own[i];
        if (own_)
            std::copy_n(texel.begin(), 3, own_);
    }
    // How green a spot is. Moss painted on stone stays moss in a warm light; and grey stone the
    // place's light makes green is overgrown too.
    static float greenOf(const Triangle &t, const float c[4], const float texel[3])
    {
        const float lit = grassy(c[0], c[1], c[2]);
        return (t.what == Mossy || t.what == OldWall ? std::max(lit, 0.9f * grassy(texel[0], texel[1], texel[2])) : lit) * std::clamp((c[3] - 0.45f) / 0.3f, 0.0f, 1.0f);
    }

    // Whether something lies on the ground there: a layer over it, a rock standing in it, water.
    bool covered(const std::vector<uint32_t> &above, const Triangle &ground, float x, float y, float z) const
    {
        for (const uint32_t o : above)
        {
            const Triangle &t = m_triangles[o];
            float w[3], there;
            if (!covers(t, x, z, w, there))
                continue;
            const float over = there - y;
            if (t.what == Water)
            {
                if (over > -1.5f && over < 400.0f)
                    return true;
                continue;
            }
            if (over < -1.0f || over > 30.0f || (over <= 1.0f && t.order <= ground.order))
                continue;
            float c[4];
            look(t, w, c);
            if (c[3] > 0.35f)
                return true;
        }
        return false;
    }

    std::vector<GroundPicture> m_pictures;
    std::vector<Triangle> m_triangles;
    std::unordered_map<uint64_t, Tile> m_tiles;
    bool m_anyGreen = false, m_anyGround = false;
};

// Which side of a triangle is ever seen, for a program that leaves out what faces away from the
// camera: 1 the one its corners' order gives, -1 the other, 0 both. `by`: the sign of the program's
// first test (MeshDraw::facesBy; a model turned inside out has the other); `last`: its third
// corner's place in the mesh, a strip being tested the other way by turns.
inline int frontOf(int by, bool strip, uint32_t last)
{
    return strip && (last & 1u) != 0u ? by : -by;
}

// Who stands in the grass: people drawn in several pieces are one, within a stride of each other.
struct Standing
{
    float at[3]; // the feet
    float wide;  // how far round them the grass bends
};
constexpr size_t kMostStanding = 16u;
inline void addStanding(std::vector<Standing> &all, const float low[3], const float high[3])
{
    const float x = 0.5f * (low[0] + high[0]), z = 0.5f * (low[2] + high[2]);
    const float wide = std::clamp(0.5f * std::max(high[0] - low[0], high[2] - low[2]), 5.0f, 60.0f);
    for (Standing &s : all)
        if (std::hypot(s.at[0] - x, s.at[2] - z) < 14.0f && std::fabs(s.at[1] - low[1]) < 50.0f)
        {
            s.at[1] = std::min(s.at[1], low[1]);
            s.wide = std::max(s.wide, wide);
            return;
        }
    all.push_back({{x, low[1], z}, wide});
}
// The nearest to the eye, when they are more than the shader takes.
inline void nearestStanding(std::vector<Standing> &all, const float eye[3])
{
    const auto far = [&](const Standing &s) { return std::hypot(s.at[0] - eye[0], s.at[1] - eye[1], s.at[2] - eye[2]); };
    std::stable_sort(all.begin(), all.end(), [&](const Standing &a, const Standing &b) { return far(a) < far(b); });
    if (all.size() > kMostStanding)
        all.resize(kMostStanding);
}

} // namespace dq8::gfx::native::logic
