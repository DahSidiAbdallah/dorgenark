#include "check.h"

#include "../src/place_scan_logic.h"

using rg::placescan::logic::Arrival;
using rg::placescan::logic::Scan;

namespace
{
const float kLeader[3] = {0.0f, 0.0f, 0.0f};
// Object n lies n metres (20 units each) away, a metre wide; 999 has no bounds.
bool ball(uint32_t object, float out[4])
{
    out[0] = float(object) * 20.0f;
    out[1] = 300.0f;
    out[2] = 0.0f;
    out[3] = 20.0f;
    return object != 999u;
}
void frame(Scan &s, uint32_t first, uint32_t last)
{
    for (uint32_t n = first; n <= last; ++n)
        if (!s.shows(n))
            s.passed(n);
    s.plan(kLeader, ball);
}
} // namespace

// A room's ceiling over a camera that looks down: shown without being looked at, then left alone.
TEST(place_scan_shows_the_unseen_once_nearest_first)
{
    Scan s;
    frame(s, 1u, 40u);
    CHECK(s.shows(1u));
    CHECK(s.shows(16u));
    CHECK(!s.shows(17u)); // sixteen at once
    CHECK(!s.aroundKnown());
    for (int i = 0; i < 19; ++i)
        frame(s, 1u, 40u);
    CHECK(s.shows(1u));
    frame(s, 1u, 40u);
    CHECK(!s.shows(1u)); // its frames are over
    CHECK(s.shows(17u));
    CHECK(s.aroundKnown());
    for (int i = 0; i < 80; ++i)
        frame(s, 1u, 40u);
    CHECK_EQ(s.waiting(), size_t(0));
    CHECK(!s.shows(1u)); // once
    s.reset();
    frame(s, 1u, 40u);
    CHECK(s.shows(1u)); // another place
}

TEST(place_scan_leaves_the_far_and_the_boundless)
{
    Scan s;
    frame(s, 90u, 95u);
    CHECK(!s.shows(90u));
    frame(s, 999u, 999u);
    CHECK(!s.shows(999u));
    CHECK(s.aroundKnown());
}

// The sun does not guess while a place is still unknown, nor wait for ever.
TEST(place_scan_arrival_waits_for_what_is_around)
{
    Arrival a;
    CHECK(!a.step(true));
    a.begin();
    int frames = 1;
    while (!a.step(true))
        ++frames;
    CHECK_EQ(frames, Arrival::kLeast);
    CHECK(!a.waits());
    a.begin();
    frames = 1;
    while (!a.step(false))
        ++frames;
    CHECK_EQ(frames, Arrival::kMost);
}

// A piece of the map the game leaves out whole is opened until all in it was shown, then rests.
TEST(place_scan_opens_a_piece_until_it_is_known)
{
    Scan scan;
    const float leader[3] = {0.0f, 0.0f, 0.0f};
    const auto sphere = [](uint32_t, float out[4]) {
        out[0] = 0.0f, out[1] = 219.0f, out[2] = 0.0f, out[3] = 50.0f;
        return true;
    };
    int opened = 0, shown = 0;
    for (int frame = 0; frame < Scan::kFrames + 30; ++frame)
    {
        if (scan.opens(7u))
        {
            ++opened;
            const bool wanted = scan.wants(1u);
            if (scan.shows(1u))
                ++shown;
            else
                scan.passed(1u);
            scan.looked(7u, wanted);
        }
        scan.plan(leader, sphere);
    }
    CHECK(shown >= Scan::kFrames - 1);
    CHECK(opened < Scan::kFrames + 5);
    CHECK(!scan.wants(1u));
}

// An object in view has parts that are not: all are drawn for a while, once, then again far away.
TEST(place_scan_opens_the_parts_of_an_object_in_view)
{
    Scan scan;
    float leader[3] = {0.0f, 0.0f, 0.0f};
    const auto none = [](uint32_t, float *) { return false; };
    scan.plan(leader, none);
    const auto opened = [&](int frames) {
        int n = 0;
        for (int i = 0; i < frames; ++i)
        {
            n += scan.opensParts(5u);
            scan.plan(leader, none);
        }
        return n;
    };
    CHECK(scan.opensParts(5u));
    scan.plan(leader, none);
    CHECK(!scan.aroundKnown());
    CHECK_EQ(opened(100), Scan::kFrames - 1);
    CHECK(scan.aroundKnown());
    leader[0] = Scan::kNear;
    scan.plan(leader, none);
    CHECK_EQ(opened(100), Scan::kFrames);
}

// No more than so many at once; the others wait for their turn, and the sun with them.
TEST(place_scan_parts_take_turns)
{
    Scan scan;
    const float leader[3] = {0.0f, 0.0f, 0.0f};
    const auto none = [](uint32_t, float *) { return false; };
    size_t now = 0;
    for (uint32_t object = 1; object <= Scan::kAtOnce + 3u; ++object)
        now += scan.opensParts(object);
    CHECK_EQ(now, Scan::kAtOnce);
    scan.plan(leader, none);
    CHECK(!scan.aroundKnown());
}

// The Rosa labyrinth loads behind a black picture for longer than the least wait.
TEST(place_scan_arrival_does_not_count_loading)
{
    Arrival a;
    a.begin();
    for (int i = 0; i < 200; ++i)
        CHECK(!a.step(true, false));
    CHECK(a.waits());
    int frames = 1;
    while (!a.step(true, true))
        ++frames;
    CHECK_EQ(frames, Arrival::kLeast);
    a.begin();
    frames = 0;
    while (a.waits() && frames < 2000)
        a.step(false, false), ++frames;
    CHECK_EQ(frames, Arrival::kLoading + Arrival::kMost);
}

// After a teleport the place left behind is drawn on for a few frames: that is no arrival.
TEST(place_scan_begins_with_what_is_about_the_leader)
{
    Scan scan;
    const float leader[3] = {5000.0f, 0.0f, 0.0f};
    const auto sphere = [](uint32_t object, float out[4]) {
        out[0] = object == 1u ? 0.0f : 5000.0f, out[1] = 0.0f, out[2] = 0.0f, out[3] = 500.0f;
        return true;
    };
    scan.opensParts(1u);
    scan.plan(leader, sphere);
    CHECK(!scan.begun());
    scan.opensParts(2u);
    scan.plan(leader, sphere);
    CHECK(scan.begun());
    scan.reset();
    CHECK(!scan.begun());
}

// Arriving by a transporter was taken for a story scene: no shadows for a second and a half.
TEST(place_scan_trip_lasts_from_leaving_to_arriving)
{
    rg::placescan::logic::Trip trip;
    CHECK(!trip.step(false, false, true)); // a story scene
    CHECK(trip.step(true, false, true));   // leaving
    CHECK(trip.step(false, false, true));  // the black loading
    CHECK(trip.step(true, false, true));   // arriving
    CHECK(!trip.step(false, false, false));
    CHECK(!trip.step(false, false, true)); // the next story scene is one again
    trip.step(true, false, true);
    CHECK(!trip.step(false, true, true)); // and one that follows at once
}

// The labyrinth: a piece of the place before reached near the leader, and the sun came on.
TEST(place_scan_ground_under_the_leader_begins_a_place)
{
    rg::placescan::logic::Ground ground;
    CHECK(!ground.step(false, true));
    CHECK(!ground.step(true, false));
    CHECK(ground.step(true, true));
    for (int i = 0; i < 200; ++i)
        ground.step(true, false);
    CHECK(ground.step(true, false)); // never any ground: not for ever
}
