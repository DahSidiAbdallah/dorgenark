#include "ally_sense.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

#include <smmintrin.h>

#include "ally_sense_logic.h"
#include "game_call.h"
#include "ps2_runtime.h"
#include "scene_timing.h"

// The allies' scripts choose an attack without looking at whether it gets through. They ask
// for it by name: AiCmdRequestActionByNameOrLoco calls CharaRequestAction (0x212410: a0 the
// character, a1 the action's name, f12; the name is kept at +0xA68, the number at +0xA88),
// with "攻撃1" the weapon's string, "#ため攻撃" the charged attack, "#ジャンプ" then "ジャ攻撃1"
// an attack from the air. Every blow passes BattleUnitOnHit (0x3B2210: a0 the one hit, a1 the
// hit, a2 the damage), with a flag when a shield stopped it. So an ally about to swing at an
// enemy whose shield stops that gets the attack that works instead (ally_sense_logic.h).
//
// RG_ALLY_SENSE=0 for the game's own; RG_ALLY_SENSE_LOG=1 logs the hits and the choices;
// RG_ALLY_SENSE_TEST=1, 2 or 3 has the allies use the charged attack, the jump or the second
// weapon, shield or not.
namespace rg::allysense
{
namespace
{

using logic::Way;

constexpr uint32_t kRequestAction = 0x00212410u;
constexpr uint32_t kFromScript = 0x002CBA20u;
constexpr uint32_t kOnHit = 0x003B2210u;
constexpr uint32_t kScePadRead = 0x0012B800u;
constexpr uint32_t kFindAction = 0x00223D20u; // a0 the action table, a1 the name
constexpr uint32_t kGetActionMgr = 0x001FDB50u, kFindById = 0x00233B50u;
constexpr uint32_t kCharaId = 0x424u, kCharaTable = 0x428u, kCharaFlags = 0x3D8u, kCharaAction = 0xA0Cu;
constexpr uint32_t kWantedName = 0xA68u, kWantedNumber = 0xA88u;
constexpr uint32_t kOnGround = 0x1u;
// The script's own record, and the enemy it is after.
constexpr uint32_t kCurrentAi = 0x004DB930u, kAiTarget = 0x13Cu;
constexpr uint32_t kUnitId = 0xCu;
constexpr uint32_t kGameMode = 0x004B51A0u, kModeBattle = 7u;
constexpr int32_t kPartyIds = 12;
constexpr uint8_t kStopped = 0x4u;
// A special attack no more often than this: its gauge has to fill, and a script that gets
// something else each time would never finish its own string.
constexpr auto kBetween = std::chrono::milliseconds(1800);
constexpr auto kJumpLasts = std::chrono::milliseconds(1800);
constexpr auto kJumpRises = std::chrono::milliseconds(260);

// Shift-JIS.
constexpr char kAttack[] = "\x8D\x55\x8C\x82";                        // 攻撃
constexpr char kKick[] = "\x8F\x52\x82\xE8";                          // 蹴り
constexpr char kCharged[] = "\x82\xBD\x82\xDF";                       // ため
constexpr char kAir[] = "\x83\x57\x83\x83";                           // ジャ
constexpr char kChargeAttack[] = "#\x82\xBD\x82\xDF\x8D\x55\x8C\x82"; // #ため攻撃
constexpr char kJump[] = "#\x83\x57\x83\x83\x83\x93\x83\x76";         // #ジャンプ
constexpr char kAirAttack[] = "\x83\x57\x83\x83\x8D\x55\x8C\x82\x31"; // ジャ攻撃1
// The second weapons' attacks, the first a character has: 銃, バルカン, ミサイル, サテライト,
// フリスビー, 手裏剣, 弓矢.
constexpr const char *kShots[] = {"\x8F\x65",
                                  "\x83\x6F\x83\x8B\x83\x4A\x83\x93",
                                  "\x83\x7E\x83\x54\x83\x43\x83\x8B",
                                  "\x83\x54\x83\x65\x83\x89\x83\x43\x83\x67",
                                  "\x83\x74\x83\x8A\x83\x58\x83\x72\x81\x5B",
                                  "\x8E\xE8\x97\xA0\x8C\x95",
                                  "\x8B\x7C\x96\xEE"};

PS2Runtime::RecompiledFunction g_request = nullptr;
PS2Runtime::RecompiledFunction g_onHit = nullptr;
PS2Runtime::RecompiledFunction g_padRead = nullptr;
std::atomic<bool> g_enabled{true};
bool g_log = false;
int g_test = 0;

using Clock = std::chrono::steady_clock;
// The game thread's alone.
logic::Enemy g_enemies[24];
struct Ally
{
    uint32_t chara = 0u;
    Clock::time_point special{};
    Clock::time_point jumped{};
    bool jumping = false;
};
Ally g_allies[kPartyIds];
uint32_t g_names = 0u; // the name handed over, where the game can read it
constexpr uint32_t kNameBytes = 32u;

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

bool readName(const uint8_t *rdram, uint32_t address, char (&name)[kNameBytes])
{
    if (!read(rdram, address, name))
    {
        return false;
    }
    name[kNameBytes - 1u] = '\0';
    return name[0] != '\0';
}

// What an action's name strikes with; false for one that is no attack (walking, guarding,
// holding a charge).
bool wayOf(const char *name, Way &way)
{
    const bool strikes = std::strstr(name, kAttack) != nullptr || std::strstr(name, kKick) != nullptr;
    if (strikes)
    {
        way = std::strstr(name, kAir) != nullptr ? Way::Jump : std::strstr(name, kCharged) != nullptr ? Way::Charge : Way::Plain;
        return true;
    }
    for (const char *shot : kShots)
    {
        if (std::strstr(name, shot) != nullptr)
        {
            way = Way::Shot;
            return true;
        }
    }
    return false;
}

logic::Enemy &enemyOf(int32_t id)
{
    static size_t next = 0u;
    for (logic::Enemy &enemy : g_enemies)
    {
        if (enemy.id == id)
        {
            return enemy;
        }
    }
    logic::Enemy &enemy = g_enemies[next++ % std::size(g_enemies)];
    enemy = logic::Enemy{};
    enemy.id = id;
    return enemy;
}

uint32_t charaOf(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, int32_t id)
{
    const uint32_t manager = rg::callGame(rdram, ctx, runtime, kGetActionMgr, {});
    return manager == 0u ? 0u : rg::callGame(rdram, ctx, runtime, kFindById, {manager, static_cast<uint32_t>(id)});
}

void onHit(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t unit = getRegU32(ctx, 4), hit = getRegU32(ctx, 5);
    const int32_t damage = static_cast<int32_t>(getRegU32(ctx, 6));
    uint32_t source = 0u, action = 0u;
    int32_t target = -1;
    int16_t kind = 0, id = -1;
    uint8_t flags = 0u;
    char name[kNameBytes] = {};
    if (g_enabled.load(std::memory_order_relaxed) && read(rdram, hit, source) && read(rdram, source + 4u, kind) &&
        kind == 1 && read(rdram, source + 8u, id) && id >= 0 && id < kPartyIds && read(rdram, unit + kUnitId, target) &&
        target >= kPartyIds && read(rdram, hit + 0x41u, flags))
    {
        Way way = Way::Plain;
        const uint32_t chara = charaOf(rdram, ctx, runtime, id);
        const bool known = chara != 0u && read(rdram, chara + kCharaAction, action) && readName(rdram, action, name) &&
                           wayOf(name, way);
        if (known)
        {
            logic::hit(enemyOf(target), way, damage <= 0 && (flags & kStopped) != 0u, damage > 0);
        }
        if (g_log)
        {
            const logic::Enemy &enemy = enemyOf(target);
            std::fprintf(stderr, "[sense] %d hits %d with %s (%d): damage %d flags %02X, shut %d works %d\n", id, target,
                         name, known ? static_cast<int>(way) : -1, damage, flags, enemy.shut ? 1 : 0,
                         static_cast<int>(enemy.works));
        }
    }
    g_onHit(rdram, ctx, runtime);
}

uint32_t guestName(uint8_t *rdram, const char *name)
{
    char text[kNameBytes] = {};
    std::snprintf(text, sizeof(text), "%s", name);
    std::memcpy(rdram + (g_names & 0x1FFFFFFFu), text, sizeof(text));
    return g_names;
}

// Whether the character has the action, by the game's own lookup.
bool has(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t chara, const char *name)
{
    uint32_t table = 0u;
    return read(rdram, chara + kCharaTable, table) && table != 0u &&
           rg::callGame(rdram, ctx, runtime, kFindAction, {table, guestName(rdram, name)}) != 0u;
}

// The action that strikes this way, or null when the character has none.
const char *actionFor(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t chara, Way way)
{
    if (way == Way::Charge)
    {
        return has(rdram, ctx, runtime, chara, kChargeAttack) ? kChargeAttack : nullptr;
    }
    if (way == Way::Jump)
    {
        return has(rdram, ctx, runtime, chara, kAirAttack) ? kJump : nullptr;
    }
    for (const char *shot : kShots)
    {
        if (has(rdram, ctx, runtime, chara, shot))
        {
            return shot;
        }
    }
    return nullptr;
}

// An ally sent up has the air to itself: the script goes on with the string it thinks it
// started, and its next blow or step would cut the strike off. The string's later blows
// become the air string's, and the rest waits for the ground. True when the request is settled.
bool inTheAir(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t chara, int16_t id)
{
    Ally &ally = g_allies[id];
    uint32_t flags = kOnGround;
    if (ally.chara != chara || Clock::now() - ally.jumped > kJumpLasts ||
        !read(rdram, chara + kCharaFlags, flags) || (flags & kOnGround))
    {
        return false;
    }
    char name[kNameBytes] = {};
    uint32_t give = 0u;
    Way way = Way::Shot;
    if (!ally.jumping && readName(rdram, getRegU32(ctx, 5), name) && wayOf(name, way) && way == Way::Plain)
    {
        char air[sizeof(kAirAttack)];
        std::memcpy(air, kAirAttack, sizeof(air));
        air[sizeof(air) - 2u] = name[std::strlen(name) - 1u];
        if (!logic::opens(name) && has(rdram, ctx, runtime, chara, air))
        {
            give = guestName(rdram, air);
        }
    }
    if (give == 0u)
    {
        return true;
    }
    ctx->r[5] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(give)));
    g_request(rdram, ctx, runtime);
    return true;
}

void request(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t chara = getRegU32(ctx, 4);
    int16_t id = -1, target = -1;
    uint32_t ai = 0u, mode = 0u;
    char name[kNameBytes] = {};
    Way asked = Way::Shot;
    if (getRegU32(ctx, 31) == kFromScript && read(rdram, chara + kCharaId, id) && id >= 0 && id < kPartyIds &&
        inTheAir(rdram, ctx, runtime, chara, id))
    {
        ctx->pc = getRegU32(ctx, 31); // as a return
        return;
    }
    if (getRegU32(ctx, 31) == kFromScript && g_names != 0u && g_enabled.load(std::memory_order_relaxed) &&
        read(rdram, chara + kCharaId, id) && id >= 0 && id < kPartyIds && read(rdram, kGameMode, mode) &&
        mode == kModeBattle && read(rdram, kCurrentAi, ai) && read(rdram, ai + kAiTarget, target) && target >= kPartyIds &&
        readName(rdram, getRegU32(ctx, 5), name) && wayOf(name, asked) && asked == Way::Plain && logic::opens(name))
    {
        Ally &ally = g_allies[id];
        const auto now = Clock::now();
        logic::Enemy &enemy = enemyOf(target);
        const Way way = g_test > 0 && g_test <= 3 ? static_cast<Way>(g_test) : logic::wanted(enemy);
        if (way != Way::Plain && now - ally.special >= kBetween)
        {
            if (const char *instead = actionFor(rdram, ctx, runtime, chara, way))
            {
                ally.chara = chara;
                ally.special = now;
                ally.jumping = way == Way::Jump;
                ally.jumped = ally.jumping ? now : Clock::time_point{};
                ctx->r[5] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(guestName(rdram, instead))));
                if (g_log)
                {
                    std::fprintf(stderr, "[sense] %d at %d: %s instead of %s\n", id, target, instead, name);
                }
            }
            else
            {
                logic::hit(enemy, way, true, false); // not one of this ally's: on to the next way
            }
        }
    }
    g_request(rdram, ctx, runtime);
}

// An ally sent up strikes near the top of the jump: the request the script would make.
void padRead(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t port = getRegU32(ctx, 4);
    g_padRead(rdram, ctx, runtime);
    if (port != 0u)
    {
        return;
    }
    uint32_t mode = 0u;
    const bool battle = read(rdram, kGameMode, mode) && mode == kModeBattle;
    static bool was = false;
    if (battle != was)
    {
        // Each battle's enemies have the same numbers again.
        was = battle;
        for (logic::Enemy &enemy : g_enemies)
        {
            enemy = logic::Enemy{};
        }
        for (Ally &ally : g_allies)
        {
            ally = Ally{};
        }
    }
    if (!battle)
    {
        return;
    }
    const auto now = Clock::now();
    for (int id = 0; id < kPartyIds; ++id)
    {
        Ally &ally = g_allies[id];
        if (g_log && ally.chara != 0u && now - ally.jumped < std::chrono::milliseconds(2500))
        {
            static char last[kPartyIds][kNameBytes] = {};
            uint32_t action = 0u, flags = 0u;
            char name[kNameBytes] = {}, wanted[kNameBytes] = {};
            float at[3] = {};
            read(rdram, ally.chara + kCharaAction, action);
            readName(rdram, action, name);
            readName(rdram, ally.chara + kWantedName, wanted);
            read(rdram, ally.chara + kCharaFlags, flags);
            read(rdram, ally.chara + 0x70u, at);
            if (std::strcmp(last[id], name) != 0)
            {
                std::memcpy(last[id], name, sizeof(name));
                std::fprintf(stderr, "[sense] %d does %s at %lld ms, height %.1f, ground %u, wants %s\n", id, name,
                             static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(now - ally.jumped).count()),
                             static_cast<double>(at[1]), flags & kOnGround, wanted);
            }
        }
        if (!ally.jumping)
        {
            continue;
        }
        int16_t still = -1;
        uint32_t flags = kOnGround;
        if (now - ally.jumped > kJumpLasts || !read(rdram, ally.chara + kCharaId, still) || still != id)
        {
            ally.jumping = false;
        }
        else if (now - ally.jumped >= kJumpRises && read(rdram, ally.chara + kCharaFlags, flags) && !(flags & kOnGround))
        {
            const uint32_t at = ally.chara & 0x1FFFFFFFu;
            const float one = 1.0f;
            std::memcpy(rdram + at + kWantedName, kAirAttack, sizeof(kAirAttack));
            std::memcpy(rdram + at + kWantedNumber, &one, sizeof(one));
            ally.jumping = false;
            if (g_log)
            {
                std::fprintf(stderr, "[sense] %d strikes from the air\n", id);
            }
        }
    }
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (const char *value = std::getenv("RG_ALLY_SENSE"))
    {
        g_enabled.store(*value != '0', std::memory_order_relaxed);
    }
    g_log = std::getenv("RG_ALLY_SENSE_LOG") != nullptr;
    if (const char *value = std::getenv("RG_ALLY_SENSE_TEST"))
    {
        g_test = std::atoi(value);
    }
    g_names = runtime.guestCalloc(1, kNameBytes);
    if (!rg::timing::hookFunction(runtime, kRequestAction, &request, g_request) ||
        !rg::timing::hookFunction(runtime, kOnHit, &onHit, g_onHit) ||
        !rg::timing::hookFunction(runtime, kScePadRead, &padRead, g_padRead))
    {
        std::fprintf(stderr, "[rg] allies that read shields: the hooks are missing, see above\n");
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::allysense
