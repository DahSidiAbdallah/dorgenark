#include "check.h"

#include "../src/sun_way_logic.h"

using rg::surfaces::logic::sunWayFromLeader;

TEST(sun_way_from_the_leader_is_the_games)
{
    const float leader[3] = {100.0f, 20.0f, -300.0f};
    const float sun[3] = {100.0f + 3000.0f, 20.0f + 4000.0f, -300.0f};
    float way[3] = {};
    CHECK(sunWayFromLeader(sun, leader, way));
    CHECK(std::fabs(way[0] - 0.6f) < 1e-5f);
    CHECK(std::fabs(way[1] - 0.8f) < 1e-5f);
    CHECK(std::fabs(way[2]) < 1e-5f);
}

TEST(sun_way_from_the_games_clock)
{
    const float d[3] = {0.0f, 300.0f, -400.0f}, none[3] = {0.0f, 0.0f, 0.0f};
    float way[3] = {9.0f, 9.0f, 9.0f};
    CHECK(!rg::surfaces::logic::sunWayFromClock(none, way));
    CHECK(way[0] == 9.0f);
    CHECK(rg::surfaces::logic::sunWayFromClock(d, way));
    CHECK(way[0] == 0.0f);
    CHECK(std::fabs(way[1] - 0.6f) < 1e-6f);
    CHECK(std::fabs(way[2] + 0.8f) < 1e-6f);
}

TEST(sun_way_not_from_another_place)
{
    const float leader[3] = {0.0f, 0.0f, 0.0f};
    const float far[3] = {0.0f, 6000.0f, 0.0f}, near[3] = {0.0f, 4900.0f, 0.0f};
    float way[3] = {9.0f, 9.0f, 9.0f};
    CHECK(!sunWayFromLeader(far, leader, way));
    CHECK(!sunWayFromLeader(near, leader, way));
    CHECK(way[0] == 9.0f);
}
