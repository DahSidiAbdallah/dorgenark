#pragma once

// The all-transporters reward's sums and words, on plain numbers and the game's memory
// alone: tests/ runs them. transporter_reward.cpp is the game's side (the hooks, the
// message box).

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace rg::transporterreward::logic
{

// The PS2's main memory, as the framework's PS2_RAM_SIZE (transporter_reward.cpp checks).
constexpr uint32_t kRamSize = 32u * 1024u * 1024u;

constexpr int64_t kReward = 50000;
// The game's own money limit when its word at 0x4659E0 says none.
constexpr int64_t kDefaultMoneyLimit = 99999999;

// The game's message box shows at most 48 letters a line, as wide as the game's own line.
constexpr int kLineLetters = 48;
constexpr const char *kRewardText = "All transporters found! You got 50,000 Zehn.\n"
                                    "People and orbs now show on this planet's maps.";

// SavePointAreaCompleteFlagId's table: the save flag a planet's transporters set when all
// are found, or -1.
inline int flagOf(int planet)
{
    switch (planet)
    {
    case 2:
        return 460;
    case 3:
        return 461;
    case 4:
        return 462;
    case 5:
        return 463;
    case 6:
        return 464;
    case 7:
        return 465;
    case 21:
        return 466;
    default:
        return -1;
    }
}

// The party's money with the reward paid: never above the game's limit (none given: the
// game's own), and never less than it was (money already above the limit stays).
inline int64_t paid(int64_t money, int64_t limit)
{
    if (limit <= 0)
    {
        limit = kDefaultMoneyLimit;
    }
    return std::min(money + kReward, std::max(money, limit));
}

template <typename T>
inline bool read(const uint8_t *rdram, uint32_t address, T &out)
{
    address &= 0x1FFFFFFFu;
    if (address == 0u || address + sizeof(T) > kRamSize)
    {
        return false;
    }
    std::memcpy(&out, rdram + address, sizeof(T));
    return true;
}

// Whether the party's planet has every transporter found: its flag (flagOf) in the game
// state's flag words (game data +0x10, its +0x28, 64 flags a word).
constexpr uint32_t kGameData = 0x004B8B30u;
constexpr uint32_t kGameDataState = 0x10u;
constexpr uint32_t kGameDataParty = 0x18u;
constexpr uint32_t kPartyPlanet = 0x4u;
constexpr uint32_t kPartyMoney = 0x160u;
constexpr uint32_t kMoneyLimit = 0x004659E0u;
constexpr uint32_t kStateFlags = 0x28u;

inline bool complete(const uint8_t *rdram)
{
    uint32_t party = 0u, state = 0u;
    int16_t planet = 0;
    if (!read(rdram, kGameData + kGameDataParty, party) || !read(rdram, kGameData + kGameDataState, state) ||
        !read(rdram, party + kPartyPlanet, planet))
    {
        return false;
    }
    const int flag = flagOf(planet);
    uint64_t word = 0u;
    if (flag < 0 || !read(rdram, state + kStateFlags + uint32_t(flag >> 6) * 8u, word))
    {
        return false;
    }
    return (word >> (flag & 0x3F)) & 1u;
}

} // namespace rg::transporterreward::logic
