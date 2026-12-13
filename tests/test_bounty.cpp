// The maps' quarry words (src/bounty_text.cpp).

#include "check.h"
#include "bounty_places.h"

namespace
{

using rg::bountyplaces::Bounty;

Bounty quarry(int32_t monster, const std::string &name, const std::string &area, int where = 0)
{
    Bounty b;
    b.monster = monster;
    b.name = name;
    b.area = area;
    b.where = where;
    b.need = 1;
    return b;
}

} // namespace

TEST(bounty_beaten)
{
    Bounty b = quarry(1, "Strike Ogre", "");
    b.need = 1;
    b.have = 0;
    CHECK(!rg::bountyplaces::beaten(b));
    b.have = 1;
    CHECK(rg::bountyplaces::beaten(b));
    b.have = 3;
    CHECK(rg::bountyplaces::beaten(b));
}

TEST(bounty_merge_keeps_each_once)
{
    std::vector<Bounty> into = {quarry(1, "Strike Ogre", "Factory/3A Hall")};
    rg::bountyplaces::merge(into, {quarry(1, "Strike Ogre", "elsewhere"), quarry(2, "Rock Hopper", "Zerard")});
    CHECK_EQ(into.size(), size_t(2));
    CHECK_EQ(into[0].area, std::string("Factory/3A Hall")); // the first one seen is kept
    CHECK_EQ(into[1].monster, 2);

    rg::bountyplaces::merge(into, {});
    CHECK_EQ(into.size(), size_t(2));
}

TEST(bounty_line_words)
{
    using rg::bountyplaces::line;
    CHECK_EQ(line({}, 48), std::string());
    CHECK_EQ(line({quarry(1, "Strike Ogre", "Factory/3A Hall")}, 48), std::string("Strike Ogre: Factory/3A Hall"));
    CHECK_EQ(line({quarry(1, "Strike Ogre", "")}, 48), std::string("Strike Ogre"));
    CHECK_EQ(line({quarry(1, "Ogre", "Hall", 1)}, 48), std::string("Ogre: Hall (above)"));
    CHECK_EQ(line({quarry(1, "Ogre", "Hall", -1)}, 48), std::string("Ogre: Hall (below)"));
    CHECK_EQ(line({quarry(1, "Ogre", "Hall"), quarry(2, "Bat", "Cave")}, 48), std::string("Ogre: Hall, Bat: Cave"));
}

TEST(bounty_line_too_long_counts_the_rest)
{
    using rg::bountyplaces::line;
    const std::vector<Bounty> three = {quarry(1, "Strike Ogre", "Factory/3A Hall"),
                                       quarry(2, "Rock Hopper", "Zerard Plains"),
                                       quarry(3, "Sand Worm", "Desert")};
    CHECK_EQ(line(three, 30), std::string("Strike Ogre: Factory/3A Hall, +2"));
    CHECK_EQ(line(three, 60), std::string("Strike Ogre: Factory/3A Hall, Rock Hopper: Zerard Plains, +1"));
    // The first always shows, even when it alone is too long.
    CHECK_EQ(line(three, 5), std::string("Strike Ogre: Factory/3A Hall, +2"));
}
