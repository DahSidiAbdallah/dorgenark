// The living world's own sums (living_logic.h) and the motion blur's (blur_logic.h).
#include "check.h"

#include "../thirdparty/dq8-gfx/src/gfx/native/blur_logic.h"
#include "../thirdparty/dq8-gfx/src/gfx/native/fire_logic.h"
#include "../thirdparty/dq8-gfx/src/gfx/native/living_logic.h"

#include <cmath>
#include <cstdio>
#include <vector>

using namespace dq8::gfx::native::logic;

namespace
{
// A floor at the height 10 with a wall round a yard of 700 by 700, for what asks where the ground is.
const auto kYard = [](float x, float z, float near, float &y) {
    y = 10.0f;
    return std::fabs(x) < 350.0f && std::fabs(z) < 350.0f && std::fabs(near - y) < 90.0f;
};
const auto kPlain = [](float, float, float, float &y) { y = 10.0f; return true; };
const auto kUnderWater = [](float, float, float, float &) { return false; }; // as GrassGround::standsAt has it
constexpr float kLight[3] = {0.6f, 0.6f, 0.7f};
constexpr uint8_t kBrown[3] = {150, 118, 72};
constexpr int kSorts = 13;
void made(int sort, const float eye[3], double t, float many, std::vector<Flyer> &out)
{
    const float feet[3] = {eye[0] + 60.0f, 10.0f, eye[2] + 60.0f};
    const std::vector<Pool> pools{{-300.0f, -300.0f, 100.0f, 250.0f, 14.0f}};
    const std::vector<Glow> glows{{{30.0f, 60.0f, 30.0f}, 150.0f, {1.0f, 0.8f, 0.4f}, true}};
    switch (sort)
    {
    case 0: steam(feet, 77u, eye, t, many, true, kLight, glows, out); break;
    case 1: moths(glows[0].at, 9u, t, many, kLight, out); break;
    case 2: bats(feet, t, many, kLight, out); break;
    case 3: flocks(eye, feet, t, many, kBrown, kLight, kYard, out); break;
    case 4: scurriers(eye, feet, t, many, kBrown, 4.0f, kLight, kYard, out); break;
    case 5: fish(pools, eye, t, many, kLight, kUnderWater, out); break;
    case 6: dragonflies(pools, eye, t, many, kLight, out); break;
    case 7: drips(eye, feet, t, many, kLight, kYard, out); break;
    case 8: sandfalls(eye, feet, t, many, kBrown, kLight, kYard, out); break;
    case 9: dustDevils(eye, feet, t, many, kBrown, kLight, kPlain, out); break;
    case 10: workSparks(eye, feet, t, many, out); break;
    case 11: adrift({72.0f, 5, 2, 0.36f, {13.0f, -11.0f, 10.0f}, 12.0f, 2.4f, 0.95f, 60.0f, 380.0f, {246, 190, 204}, kFallingLeaf, 1080u}, eye, 10.0f, t, many, kLight, out); break;
    default: adrift({75.0f, 6, 2, 0.45f, {0.0f, 0.0f, 0.0f}, 26.0f, 0.42f, 0.9f, 45.0f, 430.0f, {206, 255, 112}, kGlowing, 1070u, 1.0f, 4.0f, 60.0f}, eye, 10.0f, t, many, kOwnLight, out); break;
    }
}
} // namespace

TEST(each_region_has_something_of_its_own)
{
    for (const int block : {1101, 1126, 1137, 1139, 1155, 1505, 2115, 2145, 2160, 2182, 4012, 4505, 4507, 4763, 8510, 8639, 5502, 5118, 5309, 15107, 5406, 5412, 615, 771, 665, 3010})
        CHECK(moodOf(block).touches != 0u);
    CHECK(moodOf(-1).touches == 0u && moodOf(99999).touches == 0u && mistOf(moodOf(-1), 4) == 0.0f);
    CHECK(moodOf(5406).touches != moodOf(5412).touches);
    // Off is off; the more the higher; no animals walk through a story scene, no fireflies by day.
    const Mood &meadow = moodOf(1139), &prison = moodOf(8639);
    CHECK(touchesNow(meadow, 0, {true, true, false}) == 0u);
    CHECK((touchesNow(meadow, 3, {true, false, false}) & kFireflies) == 0u);
    CHECK((touchesNow(meadow, 3, {true, true, false}) & kFireflies) != 0u);
    CHECK((touchesNow(prison, 3, {false, false, false}) & kRats) != 0u);
    CHECK((touchesNow(prison, 3, {false, false, true}) & kRats) == 0u);
    for (int level = 1; level < 4; ++level)
        CHECK(livingMany(level) < livingMany(level + 1) && mistOf(prison, level) < mistOf(prison, level + 1));
}

TEST(what_lives_there_keeps_within_its_room)
{
    size_t seen[kSorts] = {};
    for (int step = 0; step < 240; ++step)
    {
        const double t = 4321.0 + step * 1.37;
        const float eye[3] = {40.0f * std::sin(float(step)), 50.0f, 40.0f * std::cos(float(step))};
        std::vector<Flyer> all;
        for (int sort = 0; sort < kSorts; ++sort)
        {
            const size_t from = all.size();
            made(sort, eye, t, 1.6f, all);
            seen[sort] += all.size() - from;
        }
        CHECK(all.size() <= kMostFlyers);
        for (const Flyer &f : all)
            CHECK(std::isfinite(f.at[0] + f.at[1] + f.at[2] + f.size + f.beat + f.way[0] + f.way[1]) && f.strength > 0.0f && f.strength <= 1.0f && f.size > 0.0f &&
                  f.colour[3] <= kDragonfly);
    }
    for (const size_t s : seen)
        CHECK(s > 0u);
    // Nor when there is no room left at all.
    std::vector<Flyer> full(kMostFlyers);
    const float eye[3] = {0.0f, 50.0f, 0.0f};
    for (int sort = 0; sort < kSorts; ++sort)
        for (double t = 100.0; t < 130.0; t += 0.5)
            made(sort, eye, t, 1.6f, full);
    CHECK(full.size() <= kMostFlyers + 2u);
}

TEST(nothing_that_lives_there_jumps)
{
    const float eye[3] = {0.0f, 50.0f, 0.0f};
    for (int sort = 0; sort < kSorts; ++sort)
        for (int step = 0; step < 150; ++step)
        {
            const double t = 900.0 + step * 0.473;
            std::vector<Flyer> was, now;
            made(sort, eye, t, 1.0f, was);
            made(sort, eye, t + 1.0 / 60.0, 1.0f, now);
            for (const Flyer &f : now)
            {
                if (f.strength < 0.35f || f.colour[3] == kSpark) // (a spark leaps)
                    continue;
                float nearest = 1.0e9f;
                for (const Flyer &g : was)
                    nearest = std::min(nearest, std::hypot(f.at[0] - g.at[0], f.at[1] - g.at[1], f.at[2] - g.at[2]));
                if (nearest >= 7.0f)
                    std::fprintf(stderr, "sort %d at %.2f: %.1f\n", sort, t, nearest);
                CHECK(nearest < 7.0f);
            }
        }
}

TEST(steam_comes_up_at_the_foot_of_walls)
{
    const float feet[3] = {0.0f, 10.0f, 0.0f};
    int count = 0;
    drains(feet, 1.6f, kYard, [&](const float at[3], uint32_t) {
        ++count;
        CHECK(std::max(std::fabs(at[0]), std::fabs(at[2])) > 320.0f); // by the wall
    });
    CHECK(count > 0);
    // On open ground there is none.
    drains(feet, 1.6f, [](float, float, float, float &y) { y = 0.0f; return true; }, [&](const float *, uint32_t) { CHECK(false); });
}

TEST(a_lamp_of_many_pieces_is_one)
{
    std::vector<Spot> all;
    const float warm[3] = {1.0f, 0.8f, 0.4f};
    for (int i = 0; i < 6; ++i)
    {
        const float at[3] = {100.0f + 4.0f * i, 50.0f, 0.0f};
        addSpot(all, at, 20.0f, warm, 45.0f, 10u);
    }
    CHECK(all.size() == 1u && std::fabs(all[0].size - 120.0f) < 0.1f);
    for (int i = 0; i < 40; ++i)
    {
        const float at[3] = {500.0f * i, 0.0f, 900.0f};
        addSpot(all, at, 20.0f, warm, 45.0f, 10u);
    }
    CHECK(all.size() == 10u);
    CHECK(glows(1.0f, 0.95f, 0.8f, 1.0f, 1.0f, 1.0f) && !glows(1.0f, 0.95f, 0.8f, 0.2f, 0.2f, 0.2f) && !glows(0.5f, 0.45f, 0.4f, 1.0f, 1.0f, 1.0f));
    float out[3];
    lampColour(warm, out);
    CHECK(out[0] == 1.0f && out[2] < 0.4f);
}

TEST(a_cut_is_no_motion)
{
    Seen a{{1, 0, 0, 0, -1, 0, 0, 0, 1}, {0, 0, 0}}, b = a, far = a;
    b.eye[0] = 2.0f;
    far.eye[0] = 500.0f;
    BlurWay way;
    CHECK(!way.step(a, 0.016f));       // the first: nothing before it
    const Seen *before = way.step(b, 0.016f);
    CHECK(before && before->eye[0] == 0.0f);
    before = way.step(b, 0.016f);      // drawn twice: as it was
    CHECK(before && before->eye[0] == 0.0f);
    CHECK(!way.step(b, 0.016f));       // and then it stands
    CHECK(!way.step(far, 0.016f));     // a cut
    CHECK(!way.step(a, 0.016f));
    CHECK(way.step(b, 0.016f) != nullptr);
    CHECK(!way.step(a, 0.5f));         // after a stop there is no telling
    CHECK(way.share() > 0.2f && way.share() <= 1.5f && sweep(a, b, 1000.0f) > 1.0f && sweep(a, a, 1000.0f) == 0.0f);
}
