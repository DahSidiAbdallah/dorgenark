// The new look's sums: what a texture is made of (material_logic.h), its smaller copies
// (mip_logic.h), where grass stands (grass_logic.h), which fires give light (fire_logic.h) and
// what flies (life_logic.h).

#include "check.h"

#include "../thirdparty/dq8-gfx/src/gfx/native/carried_logic.h"
#include "../thirdparty/dq8-gfx/src/gfx/native/fire_logic.h"
#include "../thirdparty/dq8-gfx/src/gfx/native/grass_logic.h"
#include "../thirdparty/dq8-gfx/src/gfx/native/life_logic.h"
#include "../thirdparty/dq8-gfx/src/gfx/native/material_logic.h"
#include "../thirdparty/dq8-gfx/src/gfx/native/mip_logic.h"

#include <cmath>
#include <cstring>
#include <set>

using namespace dq8::gfx::native::logic;

namespace
{
constexpr KnownKind kList[] = {
#include "../src/texture_kinds.inc"
};
bool near(float a, float b, float by) { return std::fabs(a - b) <= by; }

GroundPicture plain(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 128)
{
    GroundPicture p;
    std::vector<uint8_t> t;
    for (int i = 0; i < 16 * 16; ++i)
        t.insert(t.end(), {r, g, b, a});
    p.texels = std::make_shared<const std::vector<uint8_t>>(std::move(t));
    p.width = p.height = 16u;
    return p;
}
// A level square from (x0, z0) to (x1, z1).
void square(GrassGround &to, float x0, float z0, float x1, float z1, float y, uint32_t picture, GrassGround::What what, bool blends = false,
            uint32_t order = 0u, uint8_t alpha = 128)
{
    const auto corner = [&](float x, float z) { return GroundCorner{{x, y, z}, {x * 0.1f, z * 0.1f}, {128, 128, 128, alpha}}; };
    const GroundCorner a[3] = {corner(x0, z0), corner(x1, z0), corner(x0, z1)}, b[3] = {corner(x0, z1), corner(x1, z0), corner(x1, z1)};
    to.add(a, picture, what, blends, order);
    to.add(b, picture, what, blends, order);
}
} // namespace

TEST(kinds_list_is_in_order_and_found)
{
    const size_t count = std::size(kList);
    CHECK(count > 100u);
    for (size_t i = 1; i < count; ++i)
        CHECK(kList[i - 1].hash < kList[i].hash);
    for (const KnownKind &k : kList)
    {
        CHECK((k.kind >= kKindGrass && k.kind <= kKindWorn) || k.kind == kKindMossy || k.kind == kKindSand || k.kind == kKindOldWall);
        CHECK(kindOf(kList, count, k.hash) == k.kind);
    }
    CHECK(kindOf(kList, count, 0u) == kKindNone);
    CHECK(kindOf(kList, count, kList[0].hash + 1u) == kKindNone || kList[1].hash == kList[0].hash + 1u);
    // Over the surface pass's own four flags, and in the 8 bits its picture has.
    CHECK((kindFlags(kKindPerson) & 15u) == 0u);
    CHECK((kindFlags(kKindPerson) | 15u) < 128u);
}

TEST(smaller_copies_keep_colour_and_holes)
{
    CHECK(mipLevels(128u, 128u) == 4u);
    CHECK(mipLevels(16u, 128u) == 3u);
    CHECK(mipLevels(4u, 4u) == 1u);
    // A checker of two greens, half of it cut out: the holes' colour (red) is nowhere in the copies.
    std::vector<uint8_t> t;
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x)
            if ((x ^ y) & 1)
                t.insert(t.end(), {255, 0, 0, 0});
            else
                t.insert(t.end(), {40, 200, 60, 128});
    const float whole = covered(t, 64u, 1.0f);
    CHECK(near(whole, 0.5f, 0.001f));
    const auto levels = withSmaller(t, 32u, 32u, 64u, 128u);
    CHECK(levels.size() == 4u);
    CHECK(levels[0] == t);
    for (size_t i = 1; i < levels.size(); ++i)
    {
        CHECK(levels[i].size() == (32u >> i) * (32u >> i) * 4u);
        CHECK(levels[i][0] == 40 && levels[i][1] == 200 && levels[i][2] == 60);
        CHECK(covered(levels[i], 64u, 1.0f) >= whole - 0.01f); // leaves do not thin out
        for (size_t k = 3; k < levels[i].size(); k += 4)
            CHECK(levels[i][k] <= 128);
    }
}

TEST(smaller_copies_without_a_test_are_the_mean)
{
    std::vector<uint8_t> t;
    for (int i = 0; i < 16 * 16; ++i)
        for (int k = 0; k < 4; ++k)
            t.push_back(k == 3 ? 128 : uint8_t((i % 16) < 8 ? 0 : 200));
    const auto levels = withSmaller(t, 16u, 16u, 0u, 128u);
    CHECK(levels.size() == 3u);
    CHECK(levels[2][0] == 0 && levels[2][4 * 3] == 200); // halves do not run into each other
}

TEST(palette_past_its_end_is_its_last)
{
    const uint8_t indices[3] = {0, 1, 200}, palette[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    const auto out = colouredIn(indices, 3u, palette, 2u);
    CHECK(out[0] == 1 && out[4] == 5 && out[8] == 5 && out[11] == 8);
}

TEST(grass_grows_on_green_ground_alone)
{
    CHECK(grassy(0.30f, 0.45f, 0.20f) > 0.9f);
    CHECK(grassy(0.40f, 0.42f, 0.22f) > 0.2f); // dry
    CHECK(grassy(0.54f, 0.51f, 0.15f) > 0.5f); // a golden meadow
    CHECK(grassy(0.50f, 0.40f, 0.28f) == 0.0f); // earth
    CHECK(grassy(0.72f, 0.62f, 0.42f) == 0.0f); // sand
    CHECK(grassy(0.45f, 0.45f, 0.45f) == 0.0f); // stone
    CHECK(grassy(0.20f, 0.35f, 0.40f) == 0.0f); // water
    GrassGround g;
    const uint32_t green = g.picture(plain(70, 110, 45)), earth = g.picture(plain(120, 95, 60));
    square(g, 0, 0, 160, 160, 10.0f, green, GrassGround::Grass);
    square(g, 160, 0, 320, 160, 10.0f, earth, GrassGround::Grass);
    const auto all = g.clumps(0, 0);
    CHECK(all.size() > kMostClumps * 95u / 100u && all.size() <= kMostClumps);
    CHECK(g.clumps(1, 0).empty());
    for (const Clump &c : all)
    {
        CHECK(c.at[0] >= 0.0f && c.at[0] <= 160.0f && near(c.at[1], 10.0f, 0.01f));
        CHECK(std::abs(int(c.colour[1]) - 110) <= 1); // the ground's own colour
        CHECK(c.normal[1] == 127);
    }
    // Ranks go up evenly, and the same place is the same every time.
    for (size_t i = 1; i < all.size(); ++i)
        CHECK(all[i - 1].seed[0] <= all[i].seed[0]);
    const auto again = g.clumps(0, 0);
    CHECK(again.size() == all.size() && again[17].at[0] == all[17].at[0] && again[17].seed[1] == all[17].seed[1]);
}

TEST(grass_keeps_off_paths_water_and_rocks)
{
    GrassGround g;
    const uint32_t green = g.picture(plain(70, 110, 45)), earth = g.picture(plain(120, 95, 60)), faint = g.picture(plain(120, 95, 60, 20));
    square(g, 0, 0, 160, 160, 0.0f, green, GrassGround::Grass, false, 5u);
    square(g, 0, 0, 40, 160, 0.0f, earth, GrassGround::Over, true, 6u);      // a path laid over it
    square(g, 40, 0, 80, 160, 0.0f, earth, GrassGround::Over, false, 2u);    // earth under it
    square(g, 80, 0, 120, 160, 60.0f, earth, GrassGround::Water, true, 9u);  // water 3 m deep
    square(g, 120, 0, 140, 160, 12.0f, earth, GrassGround::Over, false, 1u); // a rock's top close above
    square(g, 140, 0, 160, 160, 0.5f, faint, GrassGround::Over, true, 9u);   // hardly there
    int in[5] = {};
    for (const Clump &c : g.clumps(0, 0))
        ++in[c.at[0] < 40 ? 0 : c.at[0] < 80 ? 1 : c.at[0] < 120 ? 2 : c.at[0] < 140 ? 3 : 4];
    CHECK(in[0] == 0 && in[2] == 0 && in[3] == 0);
    CHECK(in[1] > 90 && in[4] > 40);
}

TEST(grass_not_on_walls_and_once_on_two_layers)
{
    GrassGround g;
    const uint32_t green = g.picture(plain(70, 110, 45));
    const GroundCorner wall[3] = {{{0, 0, 0}, {0, 0}, {128, 128, 128, 128}}, {{160, 0, 0}, {16, 0}, {128, 128, 128, 128}}, {{0, 160, 5}, {0, 16}, {128, 128, 128, 128}}};
    g.add(wall, green, GrassGround::Grass, false, 0u);
    CHECK(g.empty());
    square(g, 0, 0, 160, 160, 0.0f, green, GrassGround::Grass, false, 0u);
    const size_t one = g.clumps(0, 0).size();
    square(g, 0, 0, 160, 160, 0.0f, green, GrassGround::Grass, true, 1u);
    CHECK(g.clumps(0, 0).size() == one);
    // A square is asked for again when its ground changes, and not otherwise.
    int changed = 0;
    g.madeAt(0, 0);
    g.eachTile(0.0f, 0.0f, 900.0f, [&](int32_t x, int32_t z, bool c) { changed += x == 0 && z == 0 && c; });
    CHECK(changed == 0);
    square(g, 0, 0, 20, 20, 0.0f, green, GrassGround::Over, true, 2u);
    g.eachTile(0.0f, 0.0f, 900.0f, [&](int32_t x, int32_t z, bool c) { changed += x == 0 && z == 0 && c; });
    CHECK(changed == 1);
}

// A town's tile holds thousands of triangles; they are asked by small squares, and that may change nothing.
TEST(grass_is_the_same_asked_by_small_squares)
{
    GrassGround g;
    const uint32_t green = g.picture(plain(70, 110, 45)), earth = g.picture(plain(120, 95, 60));
    uint32_t seed = 7u;
    const auto next = [&](float most) {
        seed = seed * 1664525u + 1013904223u;
        return float(seed >> 8) / 16777216.0f * most;
    };
    for (int i = 0; i < 700; ++i)
    {
        const float x = next(560.0f) - 200.0f, z = next(560.0f) - 200.0f, wide = 4.0f + next(i % 9 ? 30.0f : 200.0f);
        const float corners[3][2] = {{x, z}, {x + wide, z + next(wide)}, {x + next(wide), z + wide}};
        GroundCorner c[3];
        for (int k = 0; k < 3; ++k)
            c[k] = {{corners[k][0], next(8.0f), corners[k][1]}, {next(16.0f), next(16.0f)}, {128, 128, 128, 128}};
        const bool grass = i % 3 == 0;
        g.add(c, grass ? green : earth, grass ? GrassGround::Grass : GrassGround::Over, i % 2 == 0, uint32_t(i));
    }
    size_t all = 0;
    for (int tx = -1; tx <= 1; ++tx)
        for (int tz = -1; tz <= 1; ++tz)
        {
            const auto quick = g.clumps(tx, tz), slow = g.clumps(tx, tz, false);
            CHECK(quick.size() == slow.size());
            CHECK(quick.empty() || std::memcmp(quick.data(), slow.data(), quick.size() * sizeof(Clump)) == 0);
            all += quick.size();
        }
    CHECK(all > 500u);
    // Gone through every frame: each near enough with grass once, none without, none far off.
    square(g, 16000, 0, 16100, 100, 0.0f, green, GrassGround::Grass);
    std::set<std::pair<int, int>> seen;
    int count = 0;
    square(g, 640, 640, 700, 700, 0.0f, earth, GrassGround::Over);
    g.eachTile(0.0f, 0.0f, 900.0f, [&](int32_t x, int32_t z, bool) { seen.insert({x, z}); ++count; });
    CHECK(count > 0 && size_t(count) == seen.size() && seen.count({4, 4}) == 0u && seen.count({100, 0}) == 0u && seen.count({0, 0}) == 1u);
}

TEST(grass_thins_out_smoothly)
{
    CHECK(clumpsShown(400u, 1.0f, 0.0f, 900.0f) == 400u);
    CHECK(clumpsShown(400u, 1.0f, 900.0f, 900.0f) == 0u);
    uint32_t before = 400u;
    for (float far = 0.0f; far < 900.0f; far += 10.0f)
    {
        const uint32_t now = clumpsShown(400u, 0.45f, far, 900.0f);
        CHECK(now <= before);
        before = now;
        // None the shader would still draw is left out: its rank under 1.12 times how many stand.
        CHECK(float(now) / 400.0f >= std::min(1.12f * 0.45f * grassThere(far, 900.0f), 1.0f) - 0.003f);
    }
}

TEST(one_person_in_pieces_stands_once)
{
    std::vector<Standing> all;
    const float low[3] = {0, 0, 0}, high[3] = {12, 34, 8}, hat[3] = {3, 30, 1}, over[3] = {9, 38, 7}, far[3] = {200, 0, 0}, there[3] = {212, 34, 8};
    addStanding(all, low, high);
    addStanding(all, hat, over);
    addStanding(all, far, there);
    CHECK(all.size() == 2u);
    CHECK(all[0].at[1] == 0.0f); // the feet, not the hat
    const float eye[3] = {200, 30, 0};
    nearestStanding(all, eye);
    CHECK(near(all[0].at[0], 206.0f, 0.1f));
}

TEST(a_sword_is_told_from_a_wall)
{
    const auto at = [](float x, float turn, float (&m)[16]) {
        const float all[16] = {std::cos(turn), 0, std::sin(turn), 0, 0, 1, 0, 0, -std::sin(turn), 0, std::cos(turn), 0, x, 0, 0, 1};
        std::copy_n(all, 16, m);
    };
    Carried c;
    float m[16];
    bool sword = false, crates = false, fence = false;
    for (uint64_t f = 1; f < 400; ++f)
    {
        // A sword on a back that breathes, at the game's own 30 steps a second.
        at(100.0f + 0.05f * std::sin(float(f / 2u) * 0.1f), 0.4f + 0.002f * std::sin(float(f / 2u) * 0.1f), m);
        sword = c.see(1u, m, f);
        // Crates side by side, that come into view now and then.
        for (int i = 0; i < 6; ++i)
            if (f / 25u % 7u >= uint64_t(i))
            {
                at(float(i) * 20.0f, 0.3f, m);
                crates = crates || c.see(2u, m, f);
            }
        for (int i = 0; i < 60; ++i)
        {
            at(float(i) * 10.0f, 0.7f, m);
            fence = fence || c.see(3u, m, f);
        }
    }
    CHECK(sword);
    CHECK(!crates);
    CHECK(!fence);
}

TEST(fires_shadows_are_looked_for_wherever_there_may_be_one)
{
    // Every way round a fire and every height of it: a spot from which the way to the fire goes
    // through a person is never passed over, and one with the person on the far side is.
    for (int turn = 0; turn < 64; ++turn)
        for (float up : {0.0f, 20.0f, 60.0f})
        {
            const float a = float(turn) * 0.0981748f, c = std::cos(a), s = std::sin(a);
            const float fire[3] = {100.0f, 10.0f + up, -50.0f}, person[2] = {100.0f + 60.0f * c, -50.0f + 60.0f * s};
            for (float behind = 2.0f; behind < 90.0f; behind += 4.0f)
            {
                const float place[3] = {100.0f + (60.0f + behind) * c, 10.0f, -50.0f + (60.0f + behind) * s};
                CHECK(mayShade(place, fire, person[0], person[1], 8.0f));
            }
            const float before[3] = {100.0f - 60.0f * c, 10.0f, -50.0f - 60.0f * s};
            CHECK(!mayShade(before, fire, person[0], person[1], 8.0f));
        }
}

TEST(fires_side_by_side_are_one_and_none_jumps)
{
    std::vector<Fire> all = {{{0, 0, 0}, 1}, {{50, 0, 0}, 1}, {{400, 0, 0}, 1}, {{0, 0, 500}, 1}, {{0, 0, -550}, 1}, {{0, 0, -5000}, 1}};
    CHECK(gathered(all).size() == 5u);
    FireLights lights;
    float about[3] = {0, 0, 0};
    lights.step(all, about, 2.0f); // on arriving: all at once
    int lit = 0;
    for (int i = 0; i < kMostFires; ++i)
        lit += lights.lights()[i].share >= 0.99f;
    CHECK(lit == 4); // and not the one 250 m off
    // Walking past more fires than there is light for: no light changes by more than a step.
    for (int k = 0; k < 40; ++k)
        all.push_back({{float(k) * 300.0f, 0, 150}, 1});
    float was[kMostFires];
    uint32_t number[kMostFires];
    for (int f = 0; f < 3000; ++f)
    {
        for (int i = 0; i < kMostFires; ++i)
        {
            was[i] = lights.lights()[i].share;
            number[i] = lights.lights()[i].number;
        }
        about[0] += 3.0f;
        lights.step(all, about, 1.0f / 30.0f);
        for (int i = 0; i < kMostFires; ++i)
        {
            const FireLights::Lit &l = lights.lights()[i];
            CHECK(std::fabs(l.share - was[i]) <= 1.0f / 30.0f + 1.0e-4f);
            CHECK(l.number == number[i] || was[i] <= 1.0f / 30.0f + 1.0e-4f); // moved only while out
        }
    }
    for (double t = 0; t < 20; t += 0.016)
    {
        CHECK(fireFlicker(t, 1u) > 0.84f && fireFlicker(t, 1u) <= 1.001f);
        CHECK(std::fabs(fireFlicker(t + 1.0 / 60.0, 1u) - fireFlicker(t, 1u)) < 0.012f);
    }
}

TEST(flyers_move_without_jumps)
{
    const float eye[3] = {100, 50, 100}, spot[3] = {140, 0, 100};
    size_t most = 0;
    for (double t = 5000.0; t < 5030.0; t += 1.0 / 60.0)
    {
        std::vector<Flyer> a, b;
        const std::vector<Standing> none;
        for (auto *to : {&a, &b})
        {
            const double at = t + (to == &b ? 1.0 / 60.0 : 0.0);
            birds(eye, 50.0f, at, 2.0f, *to);
            butterfly(spot, 12345u, eye, none, at, *to);
            motes(eye, at, 1.0f, *to);
        }
        most = std::max(most, a.size());
        CHECK(a.size() <= kMostFlyers);
        // Those there in both frames, one after another: the first ones (birds) keep their order.
        if (a.size() == b.size())
            for (size_t i = 0; i < a.size(); ++i)
                if (a[i].strength > 0.05f && b[i].strength > 0.05f)
                    CHECK(std::hypot(a[i].at[0] - b[i].at[0], a[i].at[1] - b[i].at[1], a[i].at[2] - b[i].at[2]) < 6.0f);
        for (const Flyer &f : a)
            CHECK(std::isfinite(f.at[0] + f.at[1] + f.at[2]) && f.strength <= 1.0f && f.colour[3] <= kMote);
    }
    CHECK(most > 0u);
}

TEST(every_kind_has_flags_of_its_own)
{
    for (uint8_t a = 0; a < 10; ++a)
    {
        CHECK((kindFlags(a) & 15u) == 0u && (kindFlags(a) | 15u) < 256u);
        for (uint8_t b = 0; b < a; ++b)
            CHECK(kindFlags(a) != kindFlags(b));
    }
}

TEST(leaves_climb_green_walls_alone)
{
    GrassGround g;
    const uint32_t green = g.picture(plain(70, 110, 45)), stone = g.picture(plain(120, 115, 110));
    const auto wall = [&](float x, uint32_t picture, GrassGround::What what) {
        const GroundCorner c[4] = {{{x, 0.0f, 10.0f}, {0, 0}, {128, 128, 128, 128}}, {{x, 0.0f, 150.0f}, {8, 0}, {128, 128, 128, 128}},
                                   {{x, 120.0f, 10.0f}, {0, 8}, {128, 128, 128, 128}}, {{x, 120.0f, 150.0f}, {8, 8}, {128, 128, 128, 128}}};
        const GroundCorner a[3] = {c[0], c[1], c[2]}, b[3] = {c[1], c[3], c[2]};
        g.add(a, picture, what, false, 1u);
        g.add(b, picture, what, false, 1u);
    };
    wall(50.0f, green, GrassGround::Mossy);
    wall(210.0f, stone, GrassGround::Mossy);
    wall(370.0f, green, GrassGround::Over);
    const auto all = g.climbers(0, 0);
    CHECK(all.size() > 60u && all.size() <= kMostPlants - kMostClumps);
    CHECK(g.clumps(0, 0).empty()); // no blades on it
    CHECK(g.climbers(1, 0).empty());
    CHECK(g.climbers(2, 0).empty());
    bool vine = false;
    for (size_t i = 0; i < all.size(); ++i)
    {
        const Clump &c = all[i];
        CHECK(c.seed[3] == kClimber || c.seed[3] == kVine);
        vine = vine || c.seed[3] == kVine;
        CHECK(std::fabs(c.at[0] - 50.0f) < 0.01f);
        CHECK(c.at[2] >= 10.0f && c.at[2] <= 150.0f && c.at[1] <= 120.0f && c.at[1] > -kVineMost);
        CHECK(c.colour[1] > c.colour[0] && c.colour[1] > c.colour[2]);
        CHECK(i == 0u || all[i - 1u].seed[0] <= c.seed[0]);
    }
    CHECK(vine);
    // The same asked again, and together with the ground's still in order.
    const auto again = g.climbers(0, 0);
    CHECK(again.size() == all.size() && std::memcmp(again.data(), all.data(), all.size() * sizeof(Clump)) == 0);
    square(g, 0, 0, 160, 160, 0.0f, green, GrassGround::Grass);
    const auto both = g.plants(0, 0);
    CHECK(both.size() == all.size() + g.clumps(0, 0).size() && both.size() <= kMostPlants);
    for (size_t i = 1; i < both.size(); ++i)
        CHECK(both[i - 1u].seed[0] <= both[i].seed[0]);
}

TEST(old_walls_grow_ivy_in_patches)
{
    GrassGround g;
    const uint32_t stone = g.picture(plain(120, 115, 110));
    for (int at = 0; at < 20; ++at)
    {
        const float z = float(at) * 160.0f;
        const GroundCorner c[4] = {{{50.0f, 0.0f, z}, {0, 0}, {128, 128, 128, 128}}, {{50.0f, 0.0f, z + 160.0f}, {8, 0}, {128, 128, 128, 128}},
                                   {{50.0f, 160.0f, z}, {0, 8}, {128, 128, 128, 128}}, {{50.0f, 160.0f, z + 160.0f}, {8, 8}, {128, 128, 128, 128}}};
        const GroundCorner a[3] = {c[0], c[1], c[2]}, b[3] = {c[1], c[3], c[2]};
        g.add(a, stone, GrassGround::OldWall, false, 1u);
        g.add(b, stone, GrassGround::OldWall, false, 1u);
    }
    size_t all = 0, bare = 0;
    for (int at = 0; at < 20; ++at)
    {
        const auto leaves = g.climbers(0, at);
        all += leaves.size();
        bare += leaves.size() < 60u;
        for (const Clump &c : leaves)
            CHECK(c.colour[1] > c.colour[0] && c.colour[1] > c.colour[2] && c.colour[1] < 150u); // green, no brighter than its wall
    }
    // Neither papered nor bare: between a tenth and six tenths of what a green wall grows.
    CHECK(all > 20u * 60u && all < 20u * 600u);
    CHECK(bare >= 2u && bare <= 16u);
    // None on a stair, whose steps are as steep as any wall.
    GrassGround stairs;
    const uint32_t step = stairs.picture(plain(120, 115, 110));
    for (int at = 0; at < 14; ++at)
    {
        const float x = 5.0f + float(at) * 10.0f, y = float(at) * 8.0f;
        const GroundCorner a[3] = {{{x, y, 0.0f}, {0, 0}, {128, 128, 128, 128}}, {{x, y, 160.0f}, {8, 0}, {128, 128, 128, 128}}, {{x, y + 8.0f, 0.0f}, {0, 8}, {128, 128, 128, 128}}};
        stairs.add(a, step, GrassGround::OldWall, false, 1u);
    }
    CHECK(stairs.climbers(0, 0).empty());
}

// Two leaves by themselves on a clean ledge of Zerard's (2026-12-27): a patch that only just touched it.
TEST(ivy_never_leaves_a_leaf_or_two_alone)
{
    GrassGround g;
    const uint32_t stone = g.picture(plain(120, 115, 110));
    for (int at = 0; at < 120; ++at)
    {
        const float z = float(at) * 160.0f;
        const GroundCorner a[3] = {{{50.0f, 0.0f, z}, {0, 0}, {128, 128, 128, 128}}, {{50.0f, 0.0f, z + 160.0f}, {8, 0}, {128, 128, 128, 128}}, {{50.0f, 16.0f, z}, {0, 1}, {128, 128, 128, 128}}};
        const GroundCorner b[3] = {a[1], {{50.0f, 16.0f, z + 160.0f}, {8, 1}, {128, 128, 128, 128}}, a[2]};
        g.add(a, stone, GrassGround::OldWall, false, 1u);
        g.add(b, stone, GrassGround::OldWall, false, 1u);
    }
    size_t grown = 0;
    for (int at = 0; at < 120; ++at)
    {
        const size_t leaves = g.climbers(0, at).size();
        CHECK(leaves == 0u || leaves >= 5u);
        grown += leaves > 0u;
    }
    CHECK(grown > 10u);
}

TEST(mossy_stone_grows_low_and_covers_the_lawn)
{
    GrassGround g;
    const uint32_t green = g.picture(plain(70, 110, 45)), stone = g.picture(plain(120, 115, 110));
    square(g, 0, 0, 160, 160, 0.0f, green, GrassGround::Mossy, false, 1u);
    const auto moss = g.clumps(0, 0);
    CHECK(moss.size() > kMostClumps / 2u && moss.size() < kMostClumps * 9u / 10u);
    for (const Clump &c : moss)
        CHECK(c.seed[3] == kBroad || c.colour[3] <= 141u);
    GrassGround h;
    const uint32_t lawn = h.picture(plain(70, 110, 45)), path = h.picture(plain(120, 115, 110));
    square(h, 0, 0, 160, 160, 0.0f, lawn, GrassGround::Grass, false, 1u);
    square(h, 0, 0, 160, 160, 0.5f, path, GrassGround::Mossy, false, 2u); // a bare path of that kind over it
    CHECK(h.clumps(0, 0).empty());
    (void)stone;
}

TEST(what_flies_stays_near_and_within_its_room)
{
    const float eye[3] = {1234.0f, 56.0f, -789.0f};
    const uint8_t green[3] = {70, 110, 45};
    for (int step = 0; step < 200; ++step)
    {
        const double t = 5000.0 + step * 0.37;
        std::vector<Flyer> all;
        fallingLeaves(eye, green, t, 1.8f, all);
        blownSand(eye, t, 1.8f, all);
        CHECK(!all.empty() && all.size() <= kMostFlyers);
        for (const Flyer &f : all)
        {
            CHECK(f.strength > 0.0f && f.strength <= 1.0f);
            CHECK(std::hypot(f.at[0] - eye[0], f.at[1] - eye[1], f.at[2] - eye[2]) < 480.0f);
        }
    }
}

TEST(nothing_in_the_air_jumps_while_it_is_seen)
{
    // One frame on, everything still seen well is where it was, but for a small step.
    const float eye[3] = {100.0f, 40.0f, 100.0f}, fire[3] = {0.0f, 0.0f, 0.0f};
    const uint8_t green[3] = {70, 110, 45};
    for (int step = 0; step < 300; ++step)
    {
        const double t = 777.0 + step * 0.171;
        for (int kind = 0; kind < 3; ++kind)
        {
            const auto made = [&](double at) {
                std::vector<Flyer> out;
                kind == 0 ? fallingLeaves(eye, green, at, 1.0f, out) : kind == 1 ? blownSand(eye, at, 1.0f, out) : sparks(fire, 1.0f, 7u, at, out);
                return out;
            };
            const auto was = made(t), now = made(t + 1.0 / 60.0);
            for (const Flyer &f : now)
            {
                if (f.strength < 0.2f)
                    continue;
                float nearest = 1e9f;
                for (const Flyer &g : was)
                    nearest = std::min(nearest, std::hypot(f.at[0] - g.at[0], f.at[1] - g.at[1], f.at[2] - g.at[2]));
                CHECK(nearest < 4.0f);
            }
        }
    }
}

// Behind the waterfall's cliff, which the game does not draw from there, its leaves hung in the air.
TEST(walls_know_the_side_they_are_seen_from)
{
    CHECK(frontOf(1, true, 2u) == -frontOf(1, true, 3u)); // a strip: by turns
    CHECK(frontOf(1, true, 2u) == frontOf(1, true, 4u));
    CHECK(frontOf(1, false, 2u) == frontOf(1, false, 5u)); // a list: all alike
    CHECK(frontOf(-1, true, 2u) == 1); // as the game's own cliffs were seen
    CHECK(frontOf(-1, true, 3u) == -1);
    CHECK(frontOf(-1, false, 5u) == 1);
    CHECK(frontOf(0, true, 3u) == 0); // seen from both
}

// The clumps on ground whose picture changes by night follow it by how much the picture's mean does.
TEST(grass_ground_picture_mean_goes_by_its_palette)
{
    const auto day = plain(64, 128, 32).mean(), night = plain(16, 32, 32).mean();
    for (int i = 0; i < 2; ++i)
        CHECK(near(night[size_t(i)] / day[size_t(i)], 0.25f, 0.01f));
    CHECK(near(night[2] / day[2], 1.0f, 0.01f));
    CHECK(plain(9, 9, 9, 0).mean()[0] == 1.0f); // nothing of it shows
}
