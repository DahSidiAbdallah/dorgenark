#include "check.h"

#include "../thirdparty/dq8-gfx/src/gfx/native/place_logic.h"

using namespace dq8::gfx::native::logic;

namespace
{
constexpr uint32_t kSalgin = 2u << 16 | 210u, kSalginNext = 2u << 16 | 240u, kZerard = 4u << 16 | 430u;

// A level square of `half` each way about x, z at the height y.
void square(CeilingMemory &m, float x, float y, float z, float half)
{
    const float a[3] = {x - half, y, z - half}, b[3] = {x + half, y, z - half};
    const float c[3] = {x + half, y, z + half}, d[3] = {x - half, y, z + half};
    m.add(a, b, c);
    m.add(a, c, d);
}
} // namespace

// A hall whose door opens on a garden: the garden keeps its sun, the hall has none, and neither has
// what nothing is known of.
TEST(place_roof_map_tells_the_hall_from_the_garden)
{
    CeilingMemory m;
    square(m, 0.0f, 0.0f, 0.0f, 2000.0f);     // the ground, in the hall and out
    square(m, -1000.0f, 300.0f, 0.0f, 1000.0f); // the hall's roof, over x -2000 to 0
    RoofMap map;
    const float at[3] = {-300.0f, 40.0f, 0.0f};
    const auto here = [&](const std::vector<float> &shown, float x, float z) {
        const int sx = int(std::floor(x / RoofMap::kSpot)), sz = int(std::floor(z / RoofMap::kSpot));
        return shown[size_t(sz & (RoofMap::kSide - 1)) * RoofMap::kSide + size_t(sx & (RoofMap::kSide - 1))];
    };
    CHECK(!underSky(0.0f, here(map.shown(at[1]), 500.0f, 0.0f))); // not looked at yet
    CHECK(map.open() == 0);
    map.look(m, at, 127 * 127);
    const std::vector<float> &shown = map.shown(at[1]);
    CHECK(underSky(0.0f, here(shown, 500.0f, 0.0f)));
    CHECK(!underSky(0.0f, here(shown, -500.0f, 0.0f)));
    CHECK(underSky(300.0f, here(shown, -500.0f, 0.0f)));  // on the roof itself
    CHECK(!underSky(0.0f, here(shown, 500.0f, 2600.0f))); // past the ground: nothing known
    CHECK(map.open() > RoofMap::kEnough);
    // Standing still, there is nothing new to show; walking on, there is.
    map.look(m, at, 127 * 127);
    CHECK(!map.changed(at[1]));
    const float on[3] = {-200.0f, 40.0f, 0.0f};
    map.look(m, on, 1);
    CHECK(map.changed(on[1]));
}

// A gap in a hall's ceiling is no outdoors.
TEST(place_roof_map_a_gap_is_no_sky)
{
    CeilingMemory m;
    square(m, 0.0f, 0.0f, 0.0f, 1000.0f); // the hall, all of it under the two slabs
    square(m, -1025.0f, 300.0f, 0.0f, 1000.0f); // 2.5 m between the two
    square(m, 1025.0f, 300.0f, 0.0f, 1000.0f);
    RoofMap map;
    const float at[3] = {0.0f, 40.0f, 0.0f};
    map.look(m, at, 127 * 127);
    map.shown(at[1]);
    CHECK(map.open() < RoofMap::kEnough / 2);
}

// A story scene cuts from one face to another across the plaza: the same place.
TEST(place_kept_over_a_camera_cut)
{
    CHECK(!anotherPlace(kSalgin, kSalgin, 900.0f));
    CHECK(!anotherPlace(kSalgin, kSalgin, 0.0f));
}

// Walking over the line into the next area keeps the shadows behind; a door there does not.
// Mariglenn's castle hall threw its shadows into the plaza: one area to the game, and the camera
// only glides there.
TEST(place_a_trip_is_the_leader_elsewhere_at_once)
{
    CHECK(!anotherPlace(kSalgin, kSalgin, 520.0f)); // the camera on its way
    CHECK(leaderTrip(true, 4360.0f));
    CHECK(!leaderTrip(true, 12.0f));  // a sprint
    CHECK(!leaderTrip(false, 900.0f)); // another of the party taken over
    CHECK(leaderTrip(false, 4360.0f));
}

TEST(place_changes_with_the_planet_or_a_jump)
{
    CHECK(!anotherPlace(kSalgin, kSalginNext, 5.0f));
    CHECK(anotherPlace(kSalgin, kSalginNext, 900.0f));
    CHECK(anotherPlace(kSalgin, kSalgin, 25000.0f));
    CHECK(anotherPlace(kSalgin, kZerard, 0.0f));
}

TEST(ceiling_is_remembered_and_lowest_wins)
{
    CeilingMemory m;
    square(m, 0.0f, 300.0f, 0.0f, 250.0f);
    square(m, 0.0f, 200.0f, 0.0f, 50.0f);
    const float middle[3] = {10.0f, 0.0f, 5.0f}, side[3] = {120.0f, 0.0f, 90.0f}, out[3] = {400.0f, 0.0f, 0.0f};
    CHECK(std::fabs(m.over(middle) - 200.0f) < 0.01f);
    CHECK(std::fabs(m.over(side) - 300.0f) < 0.01f);
    CHECK_EQ(m.over(out), 0.0f);
    // The floor, a low beam and what is below are no ceiling.
    const float above[3] = {10.0f, 290.0f, 5.0f};
    CHECK_EQ(m.over(above), 0.0f);
    m.clear();
    CHECK_EQ(m.over(middle), 0.0f);
}

TEST(ceiling_is_not_a_wall)
{
    CeilingMemory m;
    const float a[3] = {0.0f, 0.0f, 0.0f}, b[3] = {100.0f, 0.0f, 1.0f}, c[3] = {50.0f, 300.0f, 2.0f};
    m.add(a, b, c);
    const float under[3] = {50.0f, -50.0f, 1.0f};
    CHECK_EQ(m.over(under), 0.0f);
}

// The wall hides what is past it, not what is beside it nor above its top.
TEST(wall_stands_between)
{
    CeilingMemory m;
    const float a[3] = {60.0f, 0.0f, -100.0f}, b[3] = {60.0f, 0.0f, 100.0f}, c[3] = {60.0f, 100.0f, 100.0f}, d[3] = {60.0f, 100.0f, -100.0f};
    m.add(a, b, c);
    m.add(a, c, d);
    const float here[3] = {0.0f, 40.0f, 5.0f}, past[3] = {120.0f, 40.0f, 5.0f}, before[3] = {50.0f, 40.0f, 5.0f};
    const float high[3] = {0.0f, 140.0f, 5.0f}, highPast[3] = {120.0f, 140.0f, 5.0f}, beside[3] = {0.0f, 40.0f, 120.0f};
    CHECK(m.walled(here, past));
    CHECK(!m.walled(here, before));
    CHECK(!m.walled(high, highPast));
    CHECK(!m.walled(here, beside));
}

TEST(roof_over_a_small_room_and_not_an_alley)
{
    CHECK(underRoof(5, 4, true, false));   // Salgin's shop: four places past its walls
    CHECK(!underRoof(5, 0, true, false));  // an arch: open on both sides
    CHECK(!underRoof(0, 8, false, false)); // between houses, the sky above
    CHECK(underRoof(9, 0, true, false));
    CHECK(underRoof(5, 0, true, true));    // the doorway, from inside
    CHECK(!underRoof(4, 2, false, true));  // out of the door, the house beside
    CHECK(!underRoof(1, 0, true, true));
}

// Only what stands still is taken, once: a walking person has a new shape every frame.
TEST(ceiling_taken_once_when_steady)
{
    CeilingMemory m;
    CHECK(!m.wants(7u, 100u));
    CHECK(!m.wants(7u, 101u));
    CHECK(!m.wants(7u, 102u));
    CHECK(m.wants(7u, 103u));
    CHECK(!m.wants(7u, 104u));
    CHECK(!m.wants(8u, 100u));
    CHECK(!m.wants(8u, 105u)); // a gap: from the start again
    CHECK(!m.wants(8u, 106u));
    m.sweep(200u);
    CHECK(!m.wants(7u, 201u)); // still known as taken
}

// A swaying cloth is the same caster in its next shape; a wall moved is another one.
TEST(caster_that_sways_is_known_by_its_uv)
{
    const auto key = [](const float *corner, bool sways) {
        uint64_t out = 0u;
        mixCorner(corner, sways, [&](const void *data, size_t bytes) { out = pictureHash(static_cast<const uint8_t *>(data), bytes); });
        return out;
    };
    const float a[5] = {1.0f, 2.0f, 3.0f, 0.25f, 0.5f}, b[5] = {1.5f, 2.0f, 3.0f, 0.25f, 0.5f}, c[5] = {1.0f, 2.0f, 3.0f, 0.75f, 0.5f};
    CHECK_EQ(key(a, true), key(b, true));
    CHECK(key(a, true) != key(c, true));
    CHECK(key(a, false) != key(b, false));
}

TEST(cloth_picture_hash)
{
    const uint8_t a[3] = {'a', 'b', 'c'};
    CHECK_EQ(pictureHash(a, 3u), 0xe71fa2190541574bull); // FNV-1a's own test value
}

TEST(place_ground_is_known_once_drawn)
{
    CeilingMemory m;
    const float at[3] = {50.0f, 40.0f, 50.0f};
    CHECK(!m.floorUnder(at));
    square(m, 50.0f, 300.0f, 50.0f, 90.0f); // a ceiling is no ground
    CHECK(!m.floorUnder(at));
    square(m, 50.0f, 0.0f, 50.0f, 90.0f);
    CHECK(m.floorUnder(at));
}
