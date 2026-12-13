// The all-transporters reward (src/transporter_reward_logic.h).

#include "check.h"
#include "fake_ram.h"
#include "transporter_reward_logic.h"

#include <string>

namespace
{
namespace logic = rg::transporterreward::logic;
}

TEST(transporter_reward_paid)
{
    CHECK_EQ(logic::paid(1000, 99999999), int64_t(51000));
    CHECK_EQ(logic::paid(0, 0), int64_t(50000));               // no limit given: the game's own
    CHECK_EQ(logic::paid(99990000, 0), int64_t(99999999));     // capped at the limit
    CHECK_EQ(logic::paid(99999999, 99999999), int64_t(99999999));
    CHECK_EQ(logic::paid(500, 10000), int64_t(10000));         // a lower limit
    CHECK_EQ(logic::paid(20000, 10000), int64_t(20000));       // already above it: nothing lost
}

TEST(transporter_reward_flags)
{
    CHECK_EQ(logic::flagOf(2), 460);
    CHECK_EQ(logic::flagOf(3), 461);
    CHECK_EQ(logic::flagOf(7), 465);
    CHECK_EQ(logic::flagOf(21), 466);
    CHECK_EQ(logic::flagOf(1), -1);
    CHECK_EQ(logic::flagOf(8), -1);
    CHECK_EQ(logic::flagOf(0), -1);
}

TEST(transporter_reward_planet_complete)
{
    constexpr uint32_t kParty = 0x00100000u, kState = 0x00200000u;
    FakeRam ram;
    CHECK(!logic::complete(ram.data())); // no game yet

    ram.put<uint32_t>(logic::kGameData + logic::kGameDataParty, kParty);
    ram.put<uint32_t>(logic::kGameData + logic::kGameDataState, kState);
    ram.put<int16_t>(kParty + logic::kPartyPlanet, 3);
    CHECK(!logic::complete(ram.data()));

    // Flag 461: word 7 (461 / 64), bit 13.
    ram.put<uint64_t>(kState + logic::kStateFlags + 7u * 8u, uint64_t(1) << 13);
    CHECK(logic::complete(ram.data()));

    // Another planet's flag doesn't count for this one.
    ram.put<int16_t>(kParty + logic::kPartyPlanet, 2);
    CHECK(!logic::complete(ram.data()));

    ram.put<int16_t>(kParty + logic::kPartyPlanet, 9); // a planet with no transporters
    CHECK(!logic::complete(ram.data()));
}

TEST(transporter_reward_text_fits_the_box)
{
    const std::string text = logic::kRewardText;
    CHECK(text.find("50,000") != std::string::npos);
    size_t start = 0;
    int lines = 0;
    while (start <= text.size())
    {
        size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        CHECK(static_cast<int>(end - start) <= logic::kLineLetters);
        ++lines;
        start = end + 1;
    }
    CHECK_EQ(lines, 2);
}
