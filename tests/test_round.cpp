// Rounder Shapes and the surface's smooth way (thirdparty/dq8-gfx/src/gfx/native/round_logic.h).

#include "check.h"

#include "../thirdparty/dq8-gfx/src/gfx/native/round_logic.h"

#include <cmath>
#include <cstring>
#include <set>

using namespace dq8::gfx::native;
using namespace dq8::gfx::native::logic;

namespace
{
Vertex corner(float x, float y, float z)
{
    Vertex v;
    v.position[0] = x, v.position[1] = y, v.position[2] = z;
    return v;
}
// An upright column of `sides`, 10 across and 40 high in two halves, its sides alone, as a list of triangles.
KeptVertices column(int sides)
{
    KeptVertices run;
    run.pieces.push_back({0u});
    const auto at = [&](int i, float y) {
        const float a = 6.2831853f * float(i % sides) / float(sides);
        return corner(5.0f * std::cos(a), y, 5.0f * std::sin(a));
    };
    for (const float y : {0.0f, 20.0f})
        for (int i = 0; i < sides; ++i)
            for (const Vertex &v : {at(i, y), at(i, y + 20.0f), at(i + 1, y), at(i + 1, y), at(i, y + 20.0f), at(i + 1, y + 20.0f)})
                run.vertices.push_back(v);
    return run;
}
float across(const Vertex &v) { return std::hypot(v.position[0], v.position[2]); }
bool aCorner(const KeptVertices &run, const Vertex &v)
{
    for (const Vertex &own : run.vertices)
        if (std::memcmp(own.position, v.position, sizeof(v.position)) == 0)
            return true;
    return false;
}
RoundWish ofThePlace(int parts)
{
    RoundWish wish;
    wish.parts = parts;
    wish.scenery = true;
    return wish;
}
} // namespace

TEST(round_every_new_corner_has_its_own_place)
{
    constexpr uint32_t own = 7u;
    for (const uint32_t parts : {2u, 3u})
    {
        std::set<uint32_t> places;
        for (uint32_t i = 0; i < own; ++i)
        {
            for (uint32_t apart = 1u; apart <= 2u; ++apart)
                for (uint32_t step = 1u; step < parts; ++step)
                {
                    const uint32_t at = roundedAt(i, i + apart, step, parts, own);
                    CHECK(at == roundedAt(i + apart, i, parts - step, parts, own));
                    places.insert(at);
                }
            if (parts == 3u)
                places.insert(roundedMiddle(i, own));
        }
        CHECK(places.size() == roundedMore(own, int(parts)));
        CHECK(*places.begin() == own && *places.rbegin() == own + roundedMore(own, int(parts)) - 1u);
    }
}

TEST(round_a_flat_triangle_is_drawn_as_it_was)
{
    // Cut up, its depth would no longer be the one of a window or a poster that lies on it (the
    // red airship's bay, 2026-12-26). Whichever way round it is asked for.
    KeptVertices run;
    run.pieces.push_back({0u});
    run.vertices = {corner(0, 0, 0), corner(9, 1, 0), corner(2, 7, 3)};
    for (const int parts : {2, 3})
    {
        RoundWish wish;
        wish.parts = parts;
        const Rounded made = roundOff(run, false, wish);
        for (const Vertex &v : made.vertices)
            CHECK(aCorner(run, v));
        const uint32_t orders[6][3] = {{0, 1, 2}, {1, 2, 0}, {2, 0, 1}, {0, 2, 1}, {2, 1, 0}, {1, 0, 2}};
        for (const auto &o : orders)
        {
            uint32_t to[27];
            const uint32_t count = roundedTriangle(o[0], o[1], o[2], parts, 3u, 0u, to);
            CHECK(count == (parts == 2 ? 12u : 27u));
            const auto which = [&](uint32_t i) {
                const Vertex &v = i < 3u ? run.vertices[i] : made.vertices[i - 3u];
                for (uint32_t k = 0; k < 3u; ++k)
                    if (std::memcmp(run.vertices[k].position, v.position, sizeof(v.position)) == 0)
                        return k;
                return 9u;
            };
            int whole = 0;
            for (uint32_t t = 0; t < count; t += 3u)
            {
                const uint32_t a = which(to[t]), b = which(to[t + 1u]), c = which(to[t + 2u]);
                if (a == b || b == c || a == c)
                    continue;
                ++whole;
                // The same way round as asked.
                CHECK((a == o[0] && b == o[1] && c == o[2]) || (a == o[1] && b == o[2] && c == o[0]) || (a == o[2] && b == o[0] && c == o[1]));
            }
            CHECK(whole == 1);
        }
    }
}

TEST(round_a_box_stays_a_box)
{
    const KeptVertices box = column(4);
    for (const int parts : {2, 3})
    {
        const Rounded made = roundOff(box, false, ofThePlace(parts));
        CHECK(made.curved == 0u);
        for (const Vertex &v : made.vertices)
            CHECK(aCorner(box, v));
    }
}

TEST(round_a_pillar_gets_rounder_and_no_wider)
{
    const KeptVertices pillar = column(8);
    for (const int parts : {2, 3})
    {
        const Rounded made = roundOff(pillar, false, ofThePlace(parts));
        CHECK(made.curved > 0u);
        const float flat = 5.0f * std::cos(3.14159265f / 8.0f);
        float least = 100.0f, most = 0.0f;
        for (const Vertex &v : made.vertices)
        {
            // The ends are open and stay the game's: something else may stand there.
            if (v.position[1] == 20.0f)
                least = std::min(least, across(v));
            most = std::max(most, across(v));
        }
        CHECK(least > flat + 0.1f);
        CHECK(most < 5.0f * 1.02f);
    }
}

TEST(round_nothing_comes_out_through_what_lies_on_it)
{
    const KeptVertices pillar = column(8);
    // A plate on each side, a hair before it.
    KeptVertices plates = column(8);
    for (Vertex &v : plates.vertices)
        v.position[0] *= 1.002f, v.position[2] *= 1.002f;
    RoundNear near;
    const rounding::V3 least{-6.0f, -1.0f, -6.0f}, most{6.0f, 41.0f, 6.0f};
    near.add(pillar, false, least, most);
    near.add(plates, false, least, most);
    near.ready(5.0f);
    RoundWish wish = ofThePlace(3);
    wish.near = &near;
    CHECK(roundOff(pillar, false, wish).curved == 0u);
}

TEST(round_the_smooth_way_goes_round_a_pillar_and_not_a_box)
{
    RoundWish wish;
    wish.parts = 1; // the ways alone
    const KeptVertices pillar = column(8);
    const Rounded round = roundOff(pillar, false, wish);
    CHECK(round.vertices.empty() && round.ways.size() == pillar.vertices.size());
    for (size_t i = 0; i < round.ways.size(); ++i)
    {
        float w[4];
        unpackWay(round.ways[i], w);
        const Vertex &v = pillar.vertices[i];
        CHECK(std::fabs(w[0] * v.position[0] + w[2] * v.position[2]) > 0.97f * 5.0f);
        CHECK(w[3] > 0.3f);
    }
    for (const uint32_t way : roundOff(column(4), false, wish).ways)
        CHECK(way == 0u);
}

TEST(round_a_way_is_kept_in_four_bytes)
{
    const float way[3] = {0.6f, -0.8f, 0.0f};
    float back[4];
    unpackWay(packWay(way, 1.0f), back);
    CHECK(std::fabs(back[0] - 0.6f) < 0.01f && std::fabs(back[1] + 0.8f) < 0.01f && back[2] == 0.0f && back[3] == 1.0f);
    CHECK(packWay(way, 0.0f) == 0u);
    // Where the camera's edge cuts a triangle: between its corners' own.
    const Vertex a = corner(0, 0, 0), b = corner(4, 0, 0), c = corner(0, 4, 0);
    const Vertex *const corners[3] = {&a, &b, &c};
    const float x[3] = {1, 0, 0}, z[3] = {0, 0, 1}, half[3] = {2, 0, 0};
    const uint32_t ways[3] = {packWay(x, 1.0f), packWay(z, 1.0f), packWay(z, 1.0f)};
    CHECK(wayWithin(a.position, corners, ways) == ways[0]);
    unpackWay(wayWithin(half, corners, ways), back);
    CHECK(std::fabs(back[0] - 0.5f) < 0.02f && std::fabs(back[2] - 0.5f) < 0.02f);
}

// A corner that was no number told which way its side looks by a step outside the list of ways, and
// what lay beside the list in memory was written over: the game stopped a while later.
TEST(round_leaves_a_run_with_a_corner_nowhere_alone)
{
    for (const float nowhere : {std::nanf(""), INFINITY, 1.0e30f})
    {
        KeptVertices run = column(8);
        run.vertices[7].position[1] = nowhere;
        CHECK(!placed(run) && placed(column(8)));
        CHECK(roundOff(run, false, ofThePlace(3)).vertices.empty());
    }
    RoundWish tilted = ofThePlace(3);
    tilted.up[0] = std::nanf("");
    CHECK(roundOff(column(8), false, tilted).vertices.empty());
}

// A pillar in one piece has no corners but on its two open rims, and stayed as flat as it was.
TEST(round_a_pillar_in_one_piece_gets_round_where_nothing_goes_on)
{
    KeptVertices pillar = column(8);
    pillar.vertices.resize(8u * 6u); // its lower half alone: 0 to 20
    KeptVertices above = column(8);
    above.vertices.erase(above.vertices.begin(), above.vertices.begin() + 8 * 6);
    const float flat = 5.0f * std::cos(3.14159265f / 8.0f);
    const auto least = [&](const Rounded &made, float y) {
        float all = 100.0f;
        for (const Vertex &v : made.vertices)
            if (std::fabs(v.position[1] - y) < 0.01f)
                all = std::min(all, across(v));
        return all;
    };
    const Rounded alone = roundOff(pillar, false, ofThePlace(2));
    CHECK(least(alone, 0.0f) > flat + 0.1f && least(alone, 20.0f) > flat + 0.1f);
    for (const Vertex &v : alone.vertices)
        CHECK(across(v) < 5.0f * 1.02f);
    // With another piece on its upper rim, that one keeps its line.
    RoundNear near;
    const rounding::V3 low{-6.0f, -1.0f, -6.0f}, high{6.0f, 41.0f, 6.0f};
    near.add(pillar, false, low, high);
    near.add(above, false, low, high);
    near.ready(5.0f);
    RoundWish wish = ofThePlace(2);
    wish.near = &near;
    const Rounded under = roundOff(pillar, false, wish);
    CHECK(least(under, 0.0f) > flat + 0.1f);
    for (const Vertex &v : under.vertices)
        if (v.position[1] == 20.0f)
            CHECK(aCorner(pillar, v));
}

// The balls on the airship bay's chains (2026-12-26): eight sides, and what looks up of them is not to stand on.
TEST(round_a_small_ball_is_round_all_over_and_a_bevelled_block_is_not)
{
    const auto lathe = [](std::initializer_list<std::pair<float, float>> rings, int sides, float turned) {
        KeptVertices run;
        run.pieces.push_back({0u});
        const std::vector<std::pair<float, float>> r(rings);
        const auto at = [&](size_t ring, int i) {
            const float a = 6.2831853f * (float(i % sides) + turned) / float(sides);
            return r[ring].first == 0.0f ? corner(0, r[ring].second, 0) : corner(r[ring].first * std::cos(a), r[ring].second, r[ring].first * std::sin(a));
        };
        for (size_t k = 0; k + 1u < r.size(); ++k)
            for (int i = 0; i < sides; ++i)
                for (const Vertex &v : {at(k, i), at(k + 1u, i), at(k, i + 1), at(k, i + 1), at(k + 1u, i), at(k + 1u, i + 1)})
                    run.vertices.push_back(v);
        return run;
    };
    RoundWish wish = ofThePlace(2);
    wish.most = 2.4f;
    const float c = 5.0f * std::sqrt(0.5f);
    const KeptVertices ball = lathe({{0, -5}, {c, -c}, {5, 0}, {c, c}, {0, 5}}, 8, 0.0f);
    float least = 100.0f, most = 0.0f;
    const auto from = [](const Vertex &v) { return std::hypot(v.position[0], v.position[1], v.position[2]); };
    const auto among = [](const std::vector<const KeptVertices *> &all, RoundNear &to) {
        for (const KeptVertices *run : all)
            to.add(*run, false, {-50.0f, -50.0f, -50.0f}, {50.0f, 50.0f, 50.0f});
        to.ready(4.0f);
    };
    // In two runs, as the game's lists have it, the second with a few of its sides.
    KeptVertices first = ball, rest = ball;
    first.vertices.resize(40u * 3u);
    rest.vertices.erase(rest.vertices.begin(), rest.vertices.begin() + 40 * 3);
    RoundNear near;
    among({&first, &rest}, near);
    wish.near = &near;
    uint32_t curved = 0u;
    for (const KeptVertices *run : {&first, &rest})
    {
        const Rounded made = roundOff(*run, false, wish);
        curved += made.curved;
        for (const Vertex &v : made.vertices)
        {
            least = std::min(least, from(v));
            most = std::max(most, from(v));
        }
    }
    CHECK(least > 4.75f && most < 5.1f); // its flat sides came to 4.6
    // Its back left out, as those balls have it: round all the same, its open edge too.
    KeptVertices front;
    front.pieces.push_back({0u});
    for (size_t t = 0; t + 2u < ball.vertices.size(); t += 3u)
        if (ball.vertices[t].position[2] + ball.vertices[t + 1u].position[2] + ball.vertices[t + 2u].position[2] > -9.0f)
            front.vertices.insert(front.vertices.end(), ball.vertices.begin() + ptrdiff_t(t), ball.vertices.begin() + ptrdiff_t(t + 3u));
    CHECK(front.vertices.size() < ball.vertices.size());
    RoundNear open;
    among({&front}, open);
    wish.near = &open;
    const Rounded half = roundOff(front, false, wish);
    CHECK(half.curved == half.edges && half.curved > 0u);
    const KeptVertices block = lathe({{0, -5}, {4, -5}, {5, -4}, {5, 4}, {4, 5}, {0, 5}}, 4, 0.5f);
    RoundNear alone;
    among({&block}, alone);
    wish.near = &alone;
    CHECK(roundOff(block, false, wish).curved == 0u);
    RoundNear whole;
    among({&ball}, whole);
    wish.near = &whole;
    wish.most = 0.5f; // as large as a house: a dome one may stand on
    CHECK(roundOff(ball, false, wish).curved < curved);
}
