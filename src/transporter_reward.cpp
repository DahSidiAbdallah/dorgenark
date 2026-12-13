#include "transporter_reward.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <smmintrin.h>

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

// The game's own word on it: TaskStepFuncPoint, on the check's yes, asks for a warp
// (GameReqPushWarp, 0x352) whose MapWarpModeUpdate phase 12 calls MesShowMsgByIndex
// (0x278FD0: a0 the message's index, a1 the frames it stays) with 5, "Now you can see
// nearby treasure chests on the map". Chests are always on the map in this port, so that
// line is replaced by the reward's own, shown the same way: MesSlot0ShowText (0x278E90:
// a0 the text, a1 the speaker's name or 0, a2 the frames, f12 f13 its place, 0.5 for 5).
constexpr uint32_t kMesShowByIndex = 0x00278FD0u;
constexpr uint32_t kMesShowText = 0x00278E90u;
constexpr int32_t kCompleteMessage = 5;
constexpr uint32_t kTextBytes = 256u;
// At most 48 letters a line, as wide as the game's own line.
constexpr const char *kRewardText = "All transporters found! You got 50,000 Zehn.\n"
                                    "People and orbs now show on this planet's maps.";

PS2Runtime::RecompiledFunction g_completeCheck = nullptr;
PS2Runtime::RecompiledFunction g_mesShowByIndex = nullptr;
uint32_t g_text = 0u;
// The reward was paid; the game's message that follows is to say so.
bool g_paid = false;

void setRegister(R5900Context *ctx, int reg, uint32_t value)
{
    ctx->r[reg] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(value)));
}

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
    g_paid = true;
    std::fprintf(stderr, "[rg] transporters complete here: %lld zehn paid\n", static_cast<long long>(kReward));
}

void mesShowByIndex(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (static_cast<int32_t>(getRegU32(ctx, 4)) != kCompleteMessage || g_text == 0u)
    {
        g_mesShowByIndex(rdram, ctx, runtime);
        return;
    }
    if (!g_paid)
    {
        std::fprintf(stderr, "[rg] transporter reward: the game's planet message came with no reward paid\n");
        g_mesShowByIndex(rdram, ctx, runtime);
        return;
    }
    g_paid = false;
    char text[kTextBytes] = {};
    std::snprintf(text, sizeof(text), "%s", kRewardText);
    std::memcpy(rdram + (g_text & 0x1FFFFFFFu), text, sizeof(text));
    const uint32_t frames = getRegU32(ctx, 5);
    setRegister(ctx, 4, g_text);
    setRegister(ctx, 5, 0u);
    setRegister(ctx, 6, frames);
    ctx->f[12] = 0.5f;
    ctx->f[13] = 0.5f;
    std::fprintf(stderr, "[rg] transporter reward: told in the game's message box\n");
    // On to the window's function, which returns to our caller (ra untouched).
    ctx->pc = kMesShowText;
}

void completeCheck(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    rg::hooks::callThen(g_completeCheck, rdram, ctx, runtime, &afterCheck, 0u);
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_text = runtime.guestCalloc(1, kTextBytes);
    if (!rg::timing::hookFunction(runtime, kCompleteCheck, &completeCheck, g_completeCheck))
    {
        std::fprintf(stderr, "[rg] transporter reward: the hook is missing, see above\n");
    }
    if (g_text == 0u || !rg::timing::hookFunction(runtime, kMesShowByIndex, &mesShowByIndex, g_mesShowByIndex))
    {
        std::fprintf(stderr, "[rg] transporter reward: the game's own planet message stays\n");
    }
}

bool planetComplete(const uint8_t *rdram)
{
    static const bool force = std::getenv("RG_PLANET_COMPLETE_FORCE") != nullptr;
    return force || complete(rdram);
}

} // namespace rg::transporterreward
