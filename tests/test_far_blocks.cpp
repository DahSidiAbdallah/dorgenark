// The map blocks kept loaded past the game's own (src/far_blocks_logic.h).

#include "check.h"
#include "far_blocks_logic.h"

namespace far = rg::farblocks;

TEST(far_blocks_go_outward_and_keep_the_reserve)
{
    constexpr uint32_t kb = 1024u;
    // A street: each block knows the ones beside it; 5 is switched off.
    std::vector<far::Block> street;
    for (int id = 1; id <= 8; ++id)
        street.push_back({id, 200u * kb, id != 5, {id - 1, id + 1}});
    const uint32_t plenty = 8192u * kb;
    CHECK((far::extras(street, {2, 1, 3}, plenty, 1) == std::vector<int>{4}));
    CHECK((far::extras(street, {2, 1, 3}, plenty, 2) == std::vector<int>{4})); // 5 is off, and hides 6
    CHECK((far::extras(street, {7, 6, 8}, plenty, 2).empty()));
    // Never into the reserve.
    CHECK(far::extras(street, {2, 1, 3}, far::kReserve + 799u * kb, 1).empty());
    CHECK(far::extras(street, {2, 1, 3}, far::kReserve + 800u * kb, 1).size() == 1u);
    // One of the game's that takes all the memory, or is not known: none.
    street[0].bytes = 0u;
    CHECK(far::extras(street, {2, 1, 3}, plenty, 2).empty());
    CHECK(far::extras(street, {2, 99}, plenty, 2).empty());
}

TEST(far_blocks_stop_at_the_most)
{
    std::vector<far::Block> star{{0, 16u, true, {}}};
    for (int id = 1; id <= 40; ++id)
    {
        star[0].links.push_back(id);
        star.push_back({id, 16u, true, {}});
    }
    CHECK(far::extras(star, {0}, 64u * 1024u * 1024u, 2).size() == far::kMostBlocks - 1u);
}
