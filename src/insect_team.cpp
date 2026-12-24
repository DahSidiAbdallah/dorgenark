#include "insect_team.h"

#include <cstdio>
#include <filesystem>
#include <fstream>

#include "game_call.h"
#include "menu_rows.h"
#include "overlay/overlay_manager.h"
#include "ps2_runtime.h"

namespace rg::insectteam
{
namespace
{

// The Insectron overlay's (a0 the battle): the team's screen opening, and each frame of it.
constexpr uint32_t kSelectOpen = 0x005084F0u, kSelectInput = 0x00507C80u;
constexpr uint32_t kGetStep = 0x0050D6A0u, kTestFlag = 0x0050DA40u, kSetState = 0x0050D8C0u;
constexpr uint32_t kAutoSelect = 0x00508380u, kSetStep = 0x0050D7A0u; // "Have your Insectors automatically selected?"
constexpr uint32_t kSlotFull = 0x00513F10u, kSlotAdd = 0x00514190u, kSlotInit = 0x00514240u;
constexpr uint32_t kRefreshRoster = 0x004FAF00u, kFillMembers = 0x004FAA90u;
constexpr uint32_t kCollect = 0x003C4D90u; // InvCollectInsects(party, out, most): the pool, in its order
constexpr uint32_t kPool = 32u;
constexpr uint32_t kSide = 0x5EF1u, kSlots = 0x4920u, kSlotBytes = 0x20u, kListFlags = 0x4FBCu;
constexpr uint32_t kStepOpening = 1u, kStepChoosing = 0x1Cu, kFlagVersus = 2u, kStateFull = 8u;

PS2Runtime::RecompiledFunction g_open = nullptr, g_input = nullptr, g_auto = nullptr;
bool g_fill = false; // the screen has opened, and its team is still to be put in

uint32_t word(const uint8_t *rdram, uint32_t at)
{
    uint32_t value = 0u;
    if ((at &= 0x1FFFFFFFu) && at + 4u <= PS2_RAM_SIZE)
        std::memcpy(&value, rdram + at, 4u);
    return value;
}

uint32_t slotOf(const uint8_t *rdram, uint32_t battle)
{
    return battle + kSlots + (rdram[(battle & 0x1FFFFFFFu) + kSide] & 1u) * kSlotBytes;
}

// The team by its places in the player's pool, and how many that pool has.
std::vector<int> chosen(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t battle, uint32_t &count)
{
    const std::vector<Member> team = load();
    const uint32_t at = battle & 0x1FFFFFFFu;
    count = 0u;
    if (team.empty() || at == 0u || at + 0x6000u > PS2_RAM_SIZE)
        return {};
    const uint32_t out = callScratch(ctx);
    count = callGame(rdram, ctx, runtime, kCollect, {word(rdram, 0x004B8B30u + 0x18u), out, kPool});
    std::vector<Member> pool;
    for (uint32_t i = 0; i < count && i < kPool; ++i)
    {
        const uint32_t insect = word(rdram, out + i * 4u), kind = word(rdram, insect + 0x10u);
        pool.push_back({static_cast<int16_t>(word(rdram, insect + 4u) & 0xFFFFu), static_cast<uint16_t>(word(rdram, kind) & 0xFFFFu)});
    }
    return places(team, pool);
}

void fill(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t battle)
{
    uint32_t count = 0u;
    const std::vector<int> in = chosen(rdram, ctx, runtime, battle, count);
    if (in.empty())
        return;
    const uint32_t at = battle & 0x1FFFFFFFu, slot = slotOf(rdram, battle);
    for (const int place : in)
        callGame(rdram, ctx, runtime, kSlotAdd, {slot, static_cast<uint32_t>(place)});
    // The fifth one's question, as InsectBattleFlowTeamSelectInput asks it.
    if (callGame(rdram, ctx, runtime, kSlotFull, {slot}) != 0u)
    {
        rdram[at + kListFlags] |= 2u;
        callGame(rdram, ctx, runtime, kSetState, {battle, kStateFull, 0u, 0xFFFFFFFFu});
    }
    callGame(rdram, ctx, runtime, kRefreshRoster, {battle, slot});
    callGame(rdram, ctx, runtime, kFillMembers, {battle, slot});
    std::fprintf(stderr, "[insect] the tournament's team: %zu put in\n", in.size());
}

void selectOpen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t battle = getRegU32(ctx, 4);
    // Against another player each side has a pool of its own: theirs to choose.
    if (rg::menurows::enabled() && callGame(rdram, ctx, runtime, kGetStep, {battle, 0u}) == kStepOpening)
        g_fill = callGame(rdram, ctx, runtime, kTestFlag, {battle, kFlagVersus}) == 0u;
    g_open(rdram, ctx, runtime);
}

void selectInput(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t battle = getRegU32(ctx, 4);
    if (g_fill && callGame(rdram, ctx, runtime, kGetStep, {battle, 0u}) == kStepChoosing)
    {
        g_fill = false;
        fill(rdram, ctx, runtime, battle);
    }
    g_input(rdram, ctx, runtime);
}

// The game's own choice is five at random: the team goes in first, and the rest of the pool
// makes up what it lacks.
void autoSelect(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t battle = getRegU32(ctx, 4);
    if (rg::menurows::enabled() && callGame(rdram, ctx, runtime, kGetStep, {battle, 0u}) == kStepOpening &&
        callGame(rdram, ctx, runtime, kTestFlag, {battle, kFlagVersus}) == 0u)
    {
        uint32_t count = 0u;
        const std::vector<int> in = chosen(rdram, ctx, runtime, battle, count);
        if (!in.empty() && count >= kPlaces)
        {
            const uint32_t slot = slotOf(rdram, battle);
            callGame(rdram, ctx, runtime, kSlotInit, {slot});
            for (const int place : in)
                callGame(rdram, ctx, runtime, kSlotAdd, {slot, static_cast<uint32_t>(place)});
            for (uint32_t i = 0; i < count && callGame(rdram, ctx, runtime, kSlotFull, {slot}) == 0u; ++i)
                callGame(rdram, ctx, runtime, kSlotAdd, {slot, i}); // one already in is left alone
            callGame(rdram, ctx, runtime, kSetStep, {battle, 2u, 0u, 0xFFFFFFFFu});
            callGame(rdram, ctx, runtime, kRefreshRoster, {battle, slot});
            callGame(rdram, ctx, runtime, kFillMembers, {battle, slot});
            std::fprintf(stderr, "[insect] the tournament's team: %zu put in for the automatic choice\n", in.size());
            ctx->pc = getRegU32(ctx, 31);
            return;
        }
    }
    g_auto(rdram, ctx, runtime);
}

std::filesystem::path file() { return PS2Runtime::getIoPaths().mcRoot / "insectron-team.txt"; }

} // namespace

std::vector<Member> load()
{
    std::vector<Member> team;
    std::ifstream in(file());
    int item = 0;
    unsigned kind = 0u;
    while (team.size() < kPlaces && in >> std::dec >> item >> std::hex >> kind)
        team.push_back({static_cast<int16_t>(item), static_cast<uint16_t>(kind)});
    return team;
}

void keep(const std::vector<Member> &team)
{
    std::ofstream out(file(), std::ios::trunc);
    for (const Member &one : team)
        out << std::dec << one.item << ' ' << std::hex << one.kind << '\n';
}

void install(PS2Runtime &)
{
    if (!rg::overlay::hookFunction("insect", kSelectOpen, &selectOpen, g_open) ||
        !rg::overlay::hookFunction("insect", kSelectInput, &selectInput, g_input) ||
        !rg::overlay::hookFunction("insect", kAutoSelect, &autoSelect, g_auto))
        std::fprintf(stderr, "[rg] the Insectron tournament doesn't take the menu's team\n");
}

} // namespace rg::insectteam
