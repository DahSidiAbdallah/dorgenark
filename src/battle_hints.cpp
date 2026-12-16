#include "battle_hints.h"

#include <atomic>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>

#include <smmintrin.h>

#include "ally_orders_logic.h"
#include "combo_routes.h"
#include "party_tactics.h"
#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::battlehints
{

void say(const char *text, bool anyMode);

namespace
{

constexpr uint32_t kBattleUnitOnHit = 0x003B2210u;
constexpr uint32_t kObjectStep = 0x002CF580u;
constexpr uint32_t kMesShowText = 0x00278E90u;
// How long the game's own tips stay up, in frames.
constexpr uint32_t kShowFrames = 0x5Au, kLongestFrames = 360u;
// What the game is doing: exploring the field, or in a battle.
constexpr uint32_t kGameMode = 0x004B51A0u;
constexpr uint32_t kModeField = 6u;
constexpr uint32_t kModeBattle = 7u;
constexpr auto kAnyModeFor = std::chrono::seconds(3);
constexpr uint32_t kTextBytes = 192u;
// Long enough not to restart the window within one swing.
constexpr auto kQuietFor = std::chrono::seconds(1);

// A hit: who dealt it (+4 1 for a character, +8 its id), and its flags.
constexpr uint32_t kHitSource = 0x0u;
constexpr uint32_t kSourceKind = 0x4u;
constexpr uint32_t kSourceId = 0x8u;
constexpr int16_t kSourceCharacter = 1;
constexpr uint32_t kHitFlags = 0x41u;
constexpr uint8_t kHitNoDamage = 0x4u;
// The party: +0x18E its leader's id.
constexpr uint32_t kParty = 0x00483820u;
constexpr uint32_t kPartyLeader = 0x18Eu;

constexpr const char *kHint = "Blocked! Try a Charge Attack or a Jump Attack.";

PS2Runtime::RecompiledFunction g_onHit = nullptr;
PS2Runtime::RecompiledFunction g_step = nullptr;
std::atomic<bool> g_enabled{true};
bool g_log = false;
uint32_t g_text = 0u;

// The game thread's alone: a hint to show, when the last one went up, and what
// the step was entered with while the window's function runs first.
bool g_pending = false;
char g_pendingText[kTextBytes] = {};
bool g_pendingAnyMode = false;
std::chrono::steady_clock::time_point g_pendingSince;
bool g_shownOnce = false;
std::chrono::steady_clock::time_point g_shownAt;
bool g_returning = false;
uint32_t g_returnTo = 0u;
__m128i g_arguments[4] = {};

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

void setRegister(R5900Context *ctx, int reg, uint32_t value)
{
    ctx->r[reg] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(value)));
}

// a0 the unit hit, a1 the hit, a2 the damage.
void onHit(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t hit = getRegU32(ctx, 5);
    uint32_t source = 0u, party = 0u;
    uint8_t flags = 0u;
    int16_t kind = 0, id = -1, leader = -2;
    if (static_cast<int32_t>(getRegU32(ctx, 6)) <= 0 && read(rdram, hit + kHitFlags, flags) &&
        (flags & kHitNoDamage) && read(rdram, hit + kHitSource, source) && read(rdram, source + kSourceKind, kind) &&
        kind == kSourceCharacter && read(rdram, source + kSourceId, id) && read(rdram, kParty, party) &&
        read(rdram, party + kPartyLeader, leader) && id == leader)
    {
        if (g_log)
        {
            std::fprintf(stderr, "[rg] leader's hit did no damage: flags 0x%02X\n", flags);
        }
        const auto now = std::chrono::steady_clock::now();
        if (g_enabled.load(std::memory_order_relaxed) && (!g_shownOnce || now - g_shownAt >= kQuietFor))
        {
            say(kHint);
            g_shownOnce = true;
            g_shownAt = now;
        }
    }
    g_onHit(rdram, ctx, runtime);
}

// The first battles teach the added moves, one a battle, each once, and say where Help
// explains them. Which were shown is kept in a file beside the game's other notes.
constexpr const char *kTipsFile = "build/battle-tips.txt";
constexpr auto kTipAfter = std::chrono::seconds(3);
constexpr const char *kTipTexts[allyorders::logic::kTips] = {
    "New move: after the 2nd hit, push toward\nthe enemy and press (X) to dash in!",
    "New move: for the last hit, pull away\nand press (X) for a heavy finisher!",
    "New move: press (O) as the last hit lands\nto launch into the air!",
    "New move: after a shot, push toward the enemy\nand press (X) to dash in! See Help: More Combos.",
    "Hold [r1] and press [ar-d] to give\nyour allies new orders! See Help: Ally Orders.",
};

void tips(const uint8_t *rdram)
{
    static bool loaded = false, inBattle = false, told = false;
    static uint32_t seen = 0u;
    static std::chrono::steady_clock::time_point since;
    uint32_t mode = 0u;
    if (!read(rdram, kGameMode, mode) || mode != kModeBattle)
    {
        inBattle = inBattle && mode != kModeField;
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (!inBattle)
    {
        inBattle = true;
        told = false;
        since = now;
    }
    if (told || g_pending || now - since < kTipAfter || !g_enabled.load(std::memory_order_relaxed))
    {
        return;
    }
    told = true;
    if (!loaded)
    {
        loaded = true;
        std::ifstream(kTipsFile) >> seen;
    }
    const int tip = allyorders::logic::nextTip(seen, rg::comboroutes::enabled(), rg::partytactics::canOrder());
    if (tip >= 0)
    {
        say(kTipTexts[tip]);
        seen |= 1u << tip;
        std::ofstream(kTipsFile, std::ios::trunc) << seen << '\n';
    }
}

void objectStep(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_returning)
    {
        tips(rdram);
    }
    if (g_returning)
    {
        // Back from the window's function: the step as it was entered.
        g_returning = false;
        std::memcpy(&ctx->r[4], g_arguments, sizeof(g_arguments));
        setRegister(ctx, 31, g_returnTo);
    }
    else if (g_pending && g_text != 0u && g_pendingAnyMode &&
             std::chrono::steady_clock::now() - g_pendingSince > kAnyModeFor)
    {
        g_pending = false;
    }
    else if (uint32_t mode = 0u;
             g_pending && g_text != 0u && read(rdram, kGameMode, mode) &&
             (g_pendingAnyMode || mode == kModeField || mode == kModeBattle))
    {
        g_pending = false;
        g_returning = true;
        g_returnTo = getRegU32(ctx, 31);
        std::memcpy(g_arguments, &ctx->r[4], sizeof(g_arguments));
        std::memcpy(rdram + (g_text & 0x1FFFFFFFu), g_pendingText, sizeof(g_pendingText));
        setRegister(ctx, 4, g_text);
        setRegister(ctx, 5, 0u);
        // Long enough to read: the game's 90 frames for a line, more for a longer message (a
        // trap's message of three lines went before it could be read; Dah, 2026-11-12).
        const size_t length = strnlen(g_pendingText, sizeof(g_pendingText));
        setRegister(ctx, 6, std::clamp<uint32_t>(static_cast<uint32_t>(length) * 4u, kShowFrames, kLongestFrames));
        // No position of its own (negative), as the game's tips.
        ctx->f[12] = -1.0f;
        ctx->f[13] = -1.0f;
        setRegister(ctx, 31, kObjectStep);
        ctx->pc = kMesShowText;
        return;
    }
    g_step(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_text = runtime.guestCalloc(1, kTextBytes);
    if (const char *value = std::getenv("RG_BATTLE_HINTS"))
    {
        g_enabled.store(*value != '0', std::memory_order_relaxed);
    }
    const char *log = std::getenv("RG_BATTLE_HINTS_LOG");
    g_log = log && *log && *log != '0';
    if (g_text == 0u || !rg::timing::hookFunction(runtime, kBattleUnitOnHit, &onHit, g_onHit) ||
        !rg::timing::hookFunction(runtime, kObjectStep, &objectStep, g_step))
    {
        std::fprintf(stderr, "[rg] no battle hints\n");
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

void say(const char *text, bool anyMode)
{
    std::snprintf(g_pendingText, sizeof(g_pendingText), "%s", text);
    g_pending = true;
    g_pendingAnyMode = anyMode;
    g_pendingSince = std::chrono::steady_clock::now();
}

} // namespace rg::battlehints
