#include "party_tactics.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <smmintrin.h>

#include <algorithm>

#include "ally_orders_logic.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "scene_timing.h"

namespace rg::partytactics
{
namespace
{

constexpr uint32_t kStateMachineSetState = 0x0028EDE0u;
constexpr uint32_t kScriptSlotGetFloat = 0x002CC9A0u;
// MenuTacticsModeCloseState's call going straight on, for a mode with no notice.
constexpr uint32_t kFromModeClose = 0x00354D20u;
constexpr uint32_t kStateAfterMode = 0x9Au;
constexpr uint32_t kStateNotice = 0x98u;
// AiCmdMoveToTarget asking for its distance, and its "the leader" target.
constexpr uint32_t kFromMoveToTarget = 0x002C8D14u;
constexpr int32_t kTargetLeader = 0x104;
constexpr uint32_t kCurrentChara = 0x004DB92Cu;

constexpr uint32_t kMenuLayout = 0x00482360u;
constexpr uint16_t kNoticeWidget = 0x21Eu;
constexpr uint32_t kWidgetTexts = 0x28u;
constexpr uint32_t kTextString = 0x4u;
constexpr uint32_t kGameData = 0x004B8B30u;
constexpr uint32_t kGameDataOptions = 0xCu;
constexpr uint32_t kOptionsTacticsMode = 0x24u;
constexpr uint32_t kGameMode = 0x004B51A0u;
constexpr uint32_t kModeBattle = 7u;
// The party: its leader's id, and its members' ids (three active, three more).
constexpr uint32_t kParty = 0x00483820u;
constexpr uint32_t kPartyLeader = 0x18Eu;
constexpr uint32_t kPartyMembers = 0x190u;
constexpr int kPartyMemberCount = 6;
constexpr uint32_t kCharaId = 0xCu;
// Three metres further off.
constexpr float kExtraDistance = 60.0f;
constexpr uint32_t kTextBytes = 96u;

constexpr const char *kModeTexts[] = {
    "In \"Fight Separately,\" allies each\npick their own enemy to attack.",
    "In \"Pick Same Target,\" allies attack\nthe enemy you're attacking.",
    nullptr, // Go All-Out has the game's own.
    "In \"Step Back,\" allies hold back\nand leave the fighting to you.",
};

// Allies heal earlier. The allies' scripts decide when to heal from what ActorGetHpById
// (id, &max) tells them (AiCmdGetHp, the script's "how hurt"; AiCmdPickRecoveryItem, who
// needs it most); there, in battle, a party member's HP is told a quarter lower (only the
// missing share grows: full stays full), so the same script heals at about 60% where it
// waited for 45%. Everything else (the HUD, the menus, the enemies' damage) sees the real HP.
constexpr uint32_t kActorGetHpById = 0x002CD870u;
constexpr uint32_t kPartyIdLimit = 0xCu;
struct Range
{
    uint32_t first, last;
};
constexpr Range kHealDeciders[] = {
    {0x002C6FE0u, 0x002C7098u}, // AiCmdGetHp
    {0x002C3BE0u, 0x002C4344u}, // AiCmdPickRecoveryItem
};
PS2Runtime::RecompiledFunction g_getHp = nullptr;
std::atomic<bool> g_healEarlier{true};

PS2Runtime::RecompiledFunction g_setState = nullptr;
PS2Runtime::RecompiledFunction g_getFloat = nullptr;
std::atomic<bool> g_keepDistance{false};
uint32_t g_texts = 0u;

template <typename T>
bool read(const uint8_t *rdram, uint32_t address, T &out)
{
    address &= 0x1FFFFFFFu;
    if (address == 0u || address + sizeof(T) > PS2_RAM_SIZE)
    {
        return false;
    }
    std::memcpy(&out, rdram + address, sizeof(T));
    return true;
}

uint32_t findWidget(const uint8_t *rdram, uint16_t id)
{
    uint32_t layout = 0u, node = 0u;
    if (!read(rdram, kMenuLayout, layout) || !read(rdram, layout, node))
    {
        return 0u;
    }
    for (int guard = 0; node != 0u && guard < 4096; ++guard)
    {
        uint32_t widget = 0u;
        uint16_t widgetId = 0u;
        if (!read(rdram, node, widget) || widget == 0u || !read(rdram, widget, widgetId))
        {
            return 0u;
        }
        if (widgetId == id)
        {
            return widget;
        }
        if (!read(rdram, node + 8u, node))
        {
            return 0u;
        }
    }
    return 0u;
}

// a0 the state machine, a1 the state.
void setState(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (getRegU32(ctx, 31) == kFromModeClose && getRegU32(ctx, 5) == kStateAfterMode && g_texts != 0u)
    {
        uint32_t options = 0u, texts = 0u;
        int16_t mode = -1;
        const uint32_t widget = findWidget(rdram, kNoticeWidget);
        if (widget != 0u && read(rdram, kGameData + kGameDataOptions, options) &&
            read(rdram, options + kOptionsTacticsMode, mode) && mode >= 0 && mode < 4 && kModeTexts[mode] &&
            read(rdram, widget + kWidgetTexts, texts) && texts != 0u)
        {
            const uint32_t string = g_texts + static_cast<uint32_t>(mode) * kTextBytes;
            std::memcpy(rdram + ((texts + kTextString) & 0x1FFFFFFFu), &string, sizeof(string));
            ctx->r[5] = _mm_set_epi64x(0, kStateNotice);
        }
    }
    g_setState(rdram, ctx, runtime);
}

bool inParty(const uint8_t *rdram, uint32_t party, int32_t id)
{
    for (int index = 0; index < kPartyMemberCount; ++index)
    {
        int16_t member = -1;
        if (read(rdram, party + kPartyMembers + static_cast<uint32_t>(index) * 2u, member) && member == id)
        {
            return true;
        }
    }
    return false;
}

// a0 the slot; the slot before it holds the target. As the game's own, a word for
// its type then the value; a leaf, so answered here.
void getFloat(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (getRegU32(ctx, 31) != kFromMoveToTarget || !g_keepDistance.load(std::memory_order_relaxed))
    {
        g_getFloat(rdram, ctx, runtime);
        return;
    }
    const uint32_t slot = getRegU32(ctx, 4);
    uint32_t type = 0u, targetType = 1u, mode = 0u, chara = 0u, party = 0u;
    int32_t target = -1, id = -1, whole = 0;
    int16_t leader = -1;
    float value = 0.0f;
    if (!read(rdram, slot, type) || !read(rdram, slot + 4u, value) || !read(rdram, slot + 4u, whole))
    {
        g_getFloat(rdram, ctx, runtime);
        return;
    }
    float distance = type != 0u ? value : static_cast<float>(whole);
    if (read(rdram, kGameMode, mode) && mode == kModeBattle && read(rdram, kCurrentChara, chara) &&
        read(rdram, chara + kCharaId, id) && read(rdram, kParty, party) && read(rdram, party + kPartyLeader, leader) &&
        id != leader && inParty(rdram, party, id) && read(rdram, slot - 8u, targetType) && targetType == 0u &&
        read(rdram, slot - 4u, target) && target != kTargetLeader && !inParty(rdram, party, target))
    {
        distance += kExtraDistance;
    }
    ctx->f[0] = distance;
    ctx->pc = getRegU32(ctx, 31);
}

// Until when the allies are told to heal up (game thread).
constexpr auto kHealUpFor = std::chrono::seconds(8);
std::chrono::steady_clock::time_point g_healUpUntil{};

// data: where the most HP was written (0 for nowhere).
void toldHp(uint8_t *rdram, R5900Context *ctx, PS2Runtime *, uint32_t data)
{
    int32_t most = 0;
    read(rdram, data, most);
    const bool healUp = std::chrono::steady_clock::now() < g_healUpUntil;
    const int told = allyorders::logic::toldHp(static_cast<int32_t>(getRegU32(ctx, 2)), most, healUp);
    ctx->r[2] = _mm_set_epi64x(0, told);
}

void getHp(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t returnPc = getRegU32(ctx, 31), id = getRegU32(ctx, 4);
    uint32_t mode = 0u;
    bool decider = false;
    for (const Range &range : kHealDeciders)
    {
        decider = decider || (returnPc > range.first && returnPc <= range.last + 8u);
    }
    if (decider && id < kPartyIdLimit && g_healEarlier.load(std::memory_order_relaxed) &&
        read(rdram, kGameMode, mode) && mode == kModeBattle)
    {
        rg::hooks::callThen(g_getHp, rdram, ctx, runtime, &toldHp, getRegU32(ctx, 5));
        return;
    }
    g_getHp(rdram, ctx, runtime);
}

// Orders without the menu: with Guard held, each direction gives one of the four tactics at
// once, in the game's own option, which the allies' scripts ask about all the time and the
// battle's picture at the top shows; Sprint's button has them heal (ally_orders_logic.h).
// scePadRead (a0 the port, a2 the data: bytes 2 and 3 the buttons, 0 when pressed).
constexpr uint32_t kScePadRead = 0x0012B800u;
struct PadButton
{
    uint32_t byte;
    uint8_t bit;
    uint32_t order;
};
constexpr PadButton kOrderButtons[] = {{2u, 0x10u, allyorders::logic::kUp},
                                       {2u, 0x20u, allyorders::logic::kRight},
                                       {2u, 0x40u, allyorders::logic::kDown},
                                       {2u, 0x80u, allyorders::logic::kLeft},
                                       {3u, 0x02u, allyorders::logic::kHeal}};
constexpr uint8_t kPadR1 = 0x08u; // byte 3
constexpr int kActiveMembers = 3;
PS2Runtime::RecompiledFunction g_padRead = nullptr;
std::atomic<bool> g_canOrder{false};
std::atomic<bool> g_orders{true};
std::atomic<bool> g_guardHeld{false};

bool alliesHere(const uint8_t *rdram)
{
    uint32_t mode = 0u, party = 0u;
    if (!read(rdram, kGameMode, mode) || mode != kModeBattle || !read(rdram, kParty, party) || party == 0u)
    {
        return false;
    }
    int members = 0;
    for (int index = 0; index < kActiveMembers; ++index)
    {
        int16_t member = -1;
        members += read(rdram, party + kPartyMembers + static_cast<uint32_t>(index) * 2u, member) && member > 0 ? 1 : 0;
    }
    return members > 1;
}

void padRead(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t port = getRegU32(ctx, 4);
    const uint32_t data = getRegU32(ctx, 6) & 0x1FFFFFFFu;
    g_padRead(rdram, ctx, runtime);
    if (port != 0u || data == 0u || data + 8u > PS2_RAM_SIZE)
    {
        return;
    }
    static allyorders::logic::Chord chord;
    const bool here = g_orders.load(std::memory_order_relaxed) && alliesHere(rdram);
    g_canOrder.store(here, std::memory_order_relaxed);
    const bool guard = (rdram[data + 3u] & kPadR1) == 0u;
    g_guardHeld.store(guard, std::memory_order_relaxed);
    uint32_t held = 0u;
    for (const PadButton &button : kOrderButtons)
    {
        held |= (rdram[data + button.byte] & button.bit) == 0u ? button.order : 0u;
    }
    const allyorders::logic::Answer answer = allyorders::logic::press(chord, here, guard, held);
    for (const PadButton &button : kOrderButtons)
    {
        if (answer.hide & button.order)
        {
            rdram[data + button.byte] = static_cast<uint8_t>(rdram[data + button.byte] | button.bit);
        }
    }
    uint32_t options = 0u;
    if (answer.order == allyorders::logic::kHealUp)
    {
        g_healUpUntil = std::chrono::steady_clock::now() + kHealUpFor;
        std::fprintf(stderr, "[orders] heal up\n");
    }
    else if (answer.order >= 0 && read(rdram, kGameData + kGameDataOptions, options) && options != 0u)
    {
        const int16_t mode = static_cast<int16_t>(answer.order);
        std::memcpy(rdram + ((options + kOptionsTacticsMode) & 0x1FFFFFFFu), &mode, sizeof(mode));
        std::fprintf(stderr, "[orders] %d\n", mode);
    }
}

} // namespace

void setOrders(bool on)
{
    g_orders.store(on, std::memory_order_relaxed);
}

bool canOrder()
{
    return g_canOrder.load(std::memory_order_relaxed);
}

bool ordering()
{
    return canOrder() && g_guardHeld.load(std::memory_order_relaxed);
}

int order(const uint8_t *rdram)
{
    uint32_t options = 0u;
    int16_t mode = -1;
    const bool known = read(rdram, kGameData + kGameDataOptions, options) && read(rdram, options + kOptionsTacticsMode, mode);
    return known ? mode : -1;
}

bool healingUp()
{
    return std::chrono::steady_clock::now() < g_healUpUntil;
}

void install(PS2Runtime &runtime)
{
    if (!rg::timing::hookFunction(runtime, kScePadRead, &padRead, g_padRead))
    {
        std::fprintf(stderr, "[rg] orders in battle: the hook is missing, see above\n");
    }
    if (const char *value = std::getenv("RG_HEAL_EARLIER"))
    {
        g_healEarlier.store(*value != '0', std::memory_order_relaxed);
    }
    if (!rg::timing::hookFunction(runtime, kActorGetHpById, &getHp, g_getHp))
    {
        std::fprintf(stderr, "[rg] allies heal earlier: the hook is missing, see above\n");
    }
    g_texts = runtime.guestCalloc(4, kTextBytes);
    if (g_texts != 0u)
    {
        uint8_t *const rdram = runtime.memory().getRDRAM();
        for (uint32_t mode = 0u; mode < 4u; ++mode)
        {
            if (kModeTexts[mode])
            {
                char text[kTextBytes] = {};
                std::snprintf(text, sizeof(text), "%s", kModeTexts[mode]);
                std::memcpy(rdram + ((g_texts + mode * kTextBytes) & 0x1FFFFFFFu), text, sizeof(text));
            }
        }
    }
    if (const char *value = std::getenv("RG_KEEP_DISTANCE"))
    {
        g_keepDistance.store(*value != '0', std::memory_order_relaxed);
    }
    if (!rg::timing::hookFunction(runtime, kStateMachineSetState, &setState, g_setState) ||
        !rg::timing::hookFunction(runtime, kScriptSlotGetFloat, &getFloat, g_getFloat))
    {
        std::fprintf(stderr, "[rg] party tactics stay the game's\n");
    }
}

void setKeepDistance(bool on)
{
    g_keepDistance.store(on, std::memory_order_relaxed);
}

} // namespace rg::partytactics
