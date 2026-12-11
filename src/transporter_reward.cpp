#include "transporter_reward.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "landing_marker.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "scene_timing.h"

namespace rg::transporterreward
{
namespace
{

constexpr uint32_t kCompleteCheck = 0x003EC7E0u;
constexpr uint32_t kGameData = 0x004B8B30u;
constexpr uint32_t kGameDataState = 0x10u;
constexpr uint32_t kGameDataParty = 0x18u;
constexpr uint32_t kPartyPlanet = 0x4u;
constexpr uint32_t kPartyMoney = 0x160u;
constexpr uint32_t kMoneyLimit = 0x004659E0u;
constexpr uint32_t kStateFlags = 0x28u;
constexpr int64_t kReward = 50000;
constexpr float kNoteSeconds = 5.0f;

PS2Runtime::RecompiledFunction g_completeCheck = nullptr;
std::atomic<bool> g_calm{true};

template <typename T> bool read(const uint8_t *rdram, uint32_t address, T &out)
{
    address &= 0x1FFFFFFFu;
    if (address == 0u || address + sizeof(T) > PS2_RAM_SIZE)
    {
        return false;
    }
    std::memcpy(&out, rdram + address, sizeof(T));
    return true;
}

// SavePointAreaCompleteFlagId's table.
int flagOf(int planet)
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

bool complete(const uint8_t *rdram)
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

void afterCheck(uint8_t *rdram, R5900Context *ctx, PS2Runtime *, uint32_t)
{
    if ((getRegU32(ctx, 2) & 0xFFu) == 0u)
    {
        return;
    }
    uint32_t party = 0u;
    int64_t money = 0, limit = 0;
    if (!read(rdram, kGameData + kGameDataParty, party) || !read(rdram, party + kPartyMoney, money) ||
        !read(rdram, kMoneyLimit, limit))
    {
        return;
    }
    if (limit <= 0)
    {
        limit = 99999999;
    }
    money = std::min(money + kReward, std::max(money, limit));
    std::memcpy(rdram + ((party + kPartyMoney) & 0x1FFFFFFFu), &money, sizeof(money));
    std::fprintf(stderr, "[rg] transporters complete here: %lld zehn paid\n", static_cast<long long>(kReward));
    rg::landingmarker::showNote("+50000 Zehn", kNoteSeconds);
}

void completeCheck(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    rg::hooks::callThen(g_completeCheck, rdram, ctx, runtime, &afterCheck, 0u);
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (const char *value = std::getenv("RG_CALM_COMPLETED"))
    {
        g_calm.store(*value != '0', std::memory_order_relaxed);
    }
    if (!rg::timing::hookFunction(runtime, kCompleteCheck, &completeCheck, g_completeCheck))
    {
        std::fprintf(stderr, "[rg] transporter reward: the hook is missing, see above\n");
    }
}

void setCalm(bool on)
{
    g_calm.store(on, std::memory_order_relaxed);
}

bool planetComplete(const uint8_t *rdram)
{
    static const bool force = std::getenv("RG_PLANET_COMPLETE_FORCE") != nullptr;
    return force || complete(rdram);
}

bool calmHere(const uint8_t *rdram)
{
    static const bool force = std::getenv("RG_CALM_FORCE") != nullptr;
    return g_calm.load(std::memory_order_relaxed) && (force || complete(rdram));
}

} // namespace rg::transporterreward
