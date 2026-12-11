#include "gun_reload.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "game_call.h"
#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::gunreload
{
namespace
{

constexpr uint32_t kChargeUpdate = 0x003D27D0u;
constexpr uint32_t kReloadLimited = 0x003D2AB0u;
constexpr uint32_t kGaugeSpend = 0x003ABCA0u;



constexpr uint32_t kKindSubWeapon = 1u;
// The gun: its state. Emptied and reloading; a plain 0x2 is the moment after a shot.
constexpr uint32_t kGunState = 0x24u;
constexpr int16_t kStatesReloading = 0x1C;
constexpr float kReloadSpeed = 3.0f;

PS2Runtime::RecompiledFunction g_limited = nullptr;
PS2Runtime::RecompiledFunction g_spend = nullptr;
PS2Runtime::RecompiledFunction g_update = nullptr;
std::atomic<bool> g_enabled{true};
std::atomic<bool> g_separate{true};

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

// a0 the gun, f12 the time passed: its reload's clock.
void chargeUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t gun = getRegU32(ctx, 4);
    int16_t state = 0;
    if (g_enabled.load(std::memory_order_relaxed) && read(rdram, gun + kGunState, state) &&
        (state & kStatesReloading) != 0)
    {
        ctx->f[12] *= kReloadSpeed;
    }
    g_update(rdram, ctx, runtime);
}

// Whether the battle's limit on reloads applies to this gun; a leaf.
void limited(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_enabled.load(std::memory_order_relaxed))
    {
        setReturnS32(ctx, 0);
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    g_limited(rdram, ctx, runtime);
}

// Set while CharaUseActionGaugeOnce runs (gunGate below), and whether it spent for the
// sub weapon.
bool g_inGaugeOnce = false;
bool g_gaugeOnceGun = false;

// a0 the character, a1 the kind: 1 the sub weapon.
void gaugeSpend(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_inGaugeOnce && getRegU32(ctx, 5) == kKindSubWeapon)
    {
        g_gaugeOnceGun = true;
    }
    if (g_separate.load(std::memory_order_relaxed) && getRegU32(ctx, 5) == kKindSubWeapon)
    {
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    g_spend(rdram, ctx, runtime);
}

// The gun on a spent Action Gauge, with the separate gauges on (Dah: it would not
// fire). An action script's "use ATG" command (CharaCmdUseAtg 0x22B840) calls
// CharaUseActionGaugeOnce (0x214010), which answers the unit's "can it use the gauge"
// (vtable slot 0x274, cost -1) and then spends it by the action's kind
// (CharaActionGaugeSpend 0x3ABCA0, kind 1 the sub weapon); the script runs its shot
// only on a yes (CharaCmdRunIfElseEvnt). On a spent gauge that was no, so the gun's
// script skipped its bullet. A gun's use answers yes: its own limit is its ammo.
constexpr uint32_t kGaugeOnce = 0x00214010u;
PS2Runtime::RecompiledFunction g_gaugeOnce = nullptr;

void gunGate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const bool outer = !g_inGaugeOnce;
    static const bool probe = std::getenv("RG_GUN_PROBE") != nullptr;
    if (probe)
    {
        static uint32_t seenTables[8] = {};
        static int tables = 0;
        uint32_t table = 0u, fn = 0u;
        const uint32_t unit = getRegU32(ctx, 5);
        if (read(rdram, unit, table) && read(rdram, table + 0x274u, fn))
        {
            bool known = false;
            for (int i = 0; i < tables; ++i)
                known = known || seenTables[i] == table;
            if (!known && tables < 8)
            {
                seenTables[tables++] = table;
                std::fprintf(stderr, "[gunprobe] unit %08X table %08X slot274 %08X\n", unit, table, fn);
            }
        }
    }
    if (outer)
    {
        g_inGaugeOnce = true;
        g_gaugeOnceGun = false;
    }
    g_gaugeOnce(rdram, ctx, runtime);
    if (!outer)
    {
        return;
    }
    g_inGaugeOnce = false;
    if (g_gaugeOnceGun && g_separate.load(std::memory_order_relaxed) && (getRegU32(ctx, 2) & 0xFFu) == 0u)
    {
        static int logged = 0;
        if (logged++ < 4)
        {
            std::fprintf(stderr, "[gun] fired on a spent Action Gauge (separate gauges)\n");
        }
        setReturnS32(ctx, 1);
    }
}

// The gun on a spent Action Gauge, the check that stopped it (Dah's battle, 2026-12-11:
// the shot never started, so the gate above was not reached). The character's unit
// answers "may it act on the gauge" (vtable slot 0x274, 0x3ABD60, a jump to
// UnitIsActionGaugeFull 0x3B6540: +0x1C0, cleared while the gauge is spent) for every
// action alike. CharaTryStartAction asks it with a1 the action's gauge kind (1 the
// sub weapon) at 0x216B00 and 0x216BE0 and buzzes "no" (sound 0x2B); the gauge shot
// command (CharaCmdAtgShot, 0x229B60, a1 -1) asks it again. With the separate gauges
// on, kind 1 is answered yes, and so is that unit's shot command while its last
// started action was the sub weapon's.
constexpr uint32_t kUnitMayAct = 0x003ABD60u;
constexpr uint32_t kTryStartAsk1 = 0x00216B08u;
constexpr uint32_t kTryStartAsk2 = 0x00216BE8u;
constexpr uint32_t kAtgShotAsk = 0x00229B68u;
PS2Runtime::RecompiledFunction g_mayAct = nullptr;
struct LastKind
{
    uint32_t unit;
    int32_t kind;
};
LastKind g_lastKind[8] = {};

void mayAct(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    const uint32_t unit = getRegU32(ctx, 4);
    const int32_t kind = static_cast<int32_t>(getRegU32(ctx, 5));
    bool gun = false;
    if (ra == kTryStartAsk1 || ra == kTryStartAsk2)
    {
        int slot = 0;
        for (int i = 7; i >= 0; --i)
        {
            if (g_lastKind[i].unit == unit || (g_lastKind[i].unit == 0u && g_lastKind[slot].unit != unit))
            {
                slot = i;
            }
        }
        g_lastKind[slot] = {unit, kind};
        gun = kind == static_cast<int32_t>(kKindSubWeapon);
    }
    else if (ra == kAtgShotAsk)
    {
        for (const LastKind &last : g_lastKind)
        {
            gun = gun || (last.unit == unit && last.kind == static_cast<int32_t>(kKindSubWeapon));
        }
    }
    g_mayAct(rdram, ctx, runtime);
    static const bool askProbe = std::getenv("RG_GUN_PROBE") != nullptr;
    if (askProbe)
    {
        static uint64_t seen[32] = {};
        static int count = 0;
        const uint64_t key = (static_cast<uint64_t>(ra) << 32) | static_cast<uint32_t>(kind);
        bool known = false;
        for (int i = 0; i < count; ++i)
            known = known || seen[i] == key;
        if (!known && count < 32)
        {
            seen[count++] = key;
            std::fprintf(stderr, "[gunprobe] mayAct from %08X unit %08X kind %d -> %u\n", ra, unit, kind,
                         getRegU32(ctx, 2) & 0xFFu);
        }
    }
    static const bool spentTest = std::getenv("RG_GAUGE_SPENT") != nullptr;
    // RG_GAUGE_SPENT=1 (test only): every unit answers "spent", as the game's own spent
    // gauge does (with RG_GUN_TEST=1 a hidden battle shows the gun still firing).
    if (spentTest)
    {
        setReturnS32(ctx, 0);
    }
    if (gun && g_separate.load(std::memory_order_relaxed) && (getRegU32(ctx, 2) & 0xFFu) == 0u)
    {
        static int logged = 0;
        if (logged++ < 4)
        {
            std::fprintf(stderr, "[gun] may fire on a spent Action Gauge (from %08X)\n", ra);
        }
        setReturnS32(ctx, 1);
    }
}

// UnitIsActionGaugeEmpty (0x3B0610), a leaf through the units' table (slot 0x270): who
// asks. Each asker told "empty" is logged once, always (at most 32 lines, "[gauge]
// empty for ..."), to find the check that still stops the gun when the gauge is spent
// with the separate gauges on. RG_GAUGE_PROBE=1 logs every asker once, empty or not;
// RG_GAUGE_EMPTY=1 answers empty to all.
constexpr uint32_t kGaugeEmpty = 0x003B0610u;
PS2Runtime::RecompiledFunction g_gaugeEmpty = nullptr;

void gaugeEmpty(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    static const bool probe = std::getenv("RG_GAUGE_PROBE") != nullptr;
    static const bool force = std::getenv("RG_GAUGE_EMPTY") != nullptr;
    const uint32_t ra = getRegU32(ctx, 31);
    g_gaugeEmpty(rdram, ctx, runtime);
    if (force)
    {
        setReturnS32(ctx, 1);
    }
    if (probe || getRegU32(ctx, 2) != 0u)
    {
        static uint32_t seen[32] = {};
        static int count = 0;
        bool known = false;
        for (int i = 0; i < count; ++i)
        {
            known = known || seen[i] == ra;
        }
        if (!known && count < 32)
        {
            seen[count++] = ra;
            std::fprintf(stderr, "[gauge] empty for %08X: %u\n", ra, getRegU32(ctx, 2));
        }
    }
}

// RG_GUN_PROBE=1 (test only): the action scripts' gauge command (CharaCmdUseAtg
// 0x22B840: a0 the action, a2 its kind), the gauge's one-off use (0x214010: a0 the
// character) and the gun's shot command (CharaCmdGunShoot 0x228F80), each call logged
// with its result and the gauge (+0x1C4) and spent flag (+0x1C8).
PS2Runtime::RecompiledFunction g_useAtg = nullptr, g_useOnce = nullptr, g_gunShoot = nullptr;
PS2Runtime::RecompiledFunction g_joBullet = nullptr;
PS2Runtime::RecompiledFunction g_getGauge = nullptr;
void getGauge(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    g_getGauge(rdram, ctx, runtime);
    static uint32_t seen[64] = {};
    static int count = 0;
    for (int i = 0; i < count; ++i)
        if (seen[i] == ra)
            return;
    if (count < 64)
    {
        seen[count++] = ra;
        std::fprintf(stderr, "[gunprobe] getGauge from %08X -> %d\n", ra, static_cast<int32_t>(getRegU32(ctx, 2)));
    }
}
int g_probeLines = 0;
void probeLine(const char *what, uint8_t *rdram, uint32_t chara, R5900Context *ctx, uint32_t ra)
{
    if (g_probeLines++ > 400)
        return;
    float gauge = -1.0f;
    uint8_t spent = 0xFF;
    read(rdram, chara + 0x1C4u, gauge);
    read(rdram, chara + 0x1C8u, spent);
    std::fprintf(stderr, "[gunprobe] %s from %08X a0 %08X a1 %08X a2 %d -> %d | gauge %.0f spent %u\n", what, ra,
                 getRegU32(ctx, 4), getRegU32(ctx, 5), static_cast<int32_t>(getRegU32(ctx, 6)),
                 static_cast<int32_t>(getRegU32(ctx, 2)), gauge, spent & 1u);
}
uint32_t g_probeChara = 0u;
void useAtg(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    R5900Context before = *ctx;
    g_useAtg(rdram, ctx, runtime);
    before.r[2] = ctx->r[2];
    probeLine("useAtg", rdram, g_probeChara, &before, ra);
}
void useOnce(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    g_probeChara = getRegU32(ctx, 4);
    R5900Context before = *ctx;
    g_useOnce(rdram, ctx, runtime);
    before.r[2] = ctx->r[2];
    probeLine("useOnce", rdram, g_probeChara, &before, ra);
}
void joBullet(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    R5900Context before = *ctx;
    g_joBullet(rdram, ctx, runtime);
    before.r[2] = ctx->r[2];
    probeLine("joBullet", rdram, g_probeChara, &before, ra);
}
void gunShoot(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    R5900Context before = *ctx;
    g_gunShoot(rdram, ctx, runtime);
    before.r[2] = ctx->r[2];
    probeLine("gunShoot", rdram, g_probeChara, &before, ra);
}

// RG_GUN_PROBE: the action scripts' shot commands, each call counted (first 6 logged).
template <int N>
struct ShotProbe
{
    static inline PS2Runtime::RecompiledFunction orig = nullptr;
    static inline const char *name = "";
    static inline int calls = 0;
    static void fn(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t ra = getRegU32(ctx, 31);
        const uint32_t a0 = getRegU32(ctx, 4);
        orig(rdram, ctx, runtime);
        if (calls++ < 6)
            std::fprintf(stderr, "[gunprobe] %s from %08X a0 %08X -> %d\n", name, ra, a0,
                         static_cast<int32_t>(getRegU32(ctx, 2)));
    }
};

// CharaTryStartAction (a0 the character, its input mask at +0x570): each distinct
// mask and result logged once, with the spent flag of the gauge.
PS2Runtime::RecompiledFunction g_tryStart = nullptr;
void tryStart(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t chara = getRegU32(ctx, 4);
    uint64_t mask = 0u;
    read(rdram, chara + 0x570u, mask);
    {
        // The unit TryStartAction asks (slot 0x274, a1 the action's kind): the game
        // data's pool (+0x14) entry for the character's id.
        static uint32_t seenTables[8] = {};
        static int tables = 0;
        const R5900Context &call = *ctx;
        const uint32_t gameData = rg::callGame(rdram, &call, runtime, 0x001FEDE0u, {});
        const uint32_t id = rg::callGame(rdram, &call, runtime, 0x00214A80u, {chara});
        uint32_t pool = 0u, table = 0u, fn = 0u;
        if (gameData && read(rdram, gameData + 0x14u, pool))
        {
            const uint32_t unit = rg::callGame(rdram, &call, runtime, 0x003A8C60u, {pool, id});
            if (unit && read(rdram, unit, table) && read(rdram, table + 0x274u, fn))
            {
                bool known = false;
                for (int i = 0; i < tables; ++i)
                    known = known || seenTables[i] == table;
                if (!known && tables < 8)
                {
                    seenTables[tables++] = table;
                    std::fprintf(stderr, "[gunprobe] tryStart unit %08X table %08X slot274 %08X\n", unit, table,
                                 fn);
                }
            }
        }
    }
    g_tryStart(rdram, ctx, runtime);
    const uint32_t result = getRegU32(ctx, 2);
    static uint64_t seen[64] = {};
    static int count = 0;
    const uint64_t key = (mask << 1) ^ result;
    for (int i = 0; i < count; ++i)
        if (seen[i] == key)
            return;
    if (count < 64)
    {
        seen[count++] = key;
        uint8_t spent = 0xFF;
        read(rdram, g_probeChara + 0x1C8u, spent);
        std::fprintf(stderr, "[gunprobe] tryStart chara %08X mask %016llX -> %u (spent %u)\n", chara,
                     static_cast<unsigned long long>(mask), result, spent & 1u);
    }
}

// "Invalid Now" (Dah: only in boss fights): CharaCanUseSpecialWeaponRelated (0x3AD020,
// a0 the character) decides it from the sub-weapon (the character's vfunc 0x390, made a
// special weapon by InvObjCastToSpecialWeapon 0x3D3D50): +0x4BC of the character above
// 0, else the weapon's vfunc 0xD8 above 0, else not the weapon's vfunc 0x108 with the
// character's vfunc 0x5C. Each time its answer for a character changes, every piece is
// logged ("[invalid]"), so a boss fight's F7 mark has the reason next to it.
constexpr uint32_t kCanUseSpecial = 0x003AD020u;
constexpr uint32_t kCastSpecial = 0x003D3D50u;
PS2Runtime::RecompiledFunction g_canUse = nullptr;

uint32_t virtualOf(const uint8_t *rdram, uint32_t object, uint32_t slot)
{
    uint32_t table = 0u, function = 0u;
    return read(rdram, object, table) && read(rdram, table + slot, function) ? function : 0u;
}

void canUseSpecial(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t chara = getRegU32(ctx, 4);
    g_canUse(rdram, ctx, runtime);
    const uint32_t result = getRegU32(ctx, 2);
    static uint32_t charas[8] = {};
    static uint32_t results[8] = {};
    int slot = -1;
    for (int i = 0; i < 8 && slot < 0; ++i)
        if (charas[i] == chara)
            slot = i;
    for (int i = 0; i < 8 && slot < 0; ++i)
        if (charas[i] == 0u)
        {
            slot = i;
            charas[i] = chara;
            results[i] = ~result;
        }
    if (slot < 0 || results[slot] == result)
        return;
    results[slot] = result;
    uint8_t ammo = 0u;
    int32_t id = -1;
    read(rdram, chara + 0x4BCu, ammo);
    read(rdram, chara + 0xCu, id);
    const R5900Context &call = *ctx;
    const uint32_t getWeapon = virtualOf(rdram, chara, 0x390u);
    const uint32_t item = getWeapon ? rg::callGame(rdram, &call, runtime, getWeapon, {chara}) : 0u;
    int32_t d8 = -1, check = -1, arg = -1;
    if (item != 0u)
    {
        const uint32_t weapon = rg::callGame(rdram, &call, runtime, kCastSpecial, {item});
        if (const uint32_t f = virtualOf(rdram, weapon, 0xD8u))
            d8 = static_cast<int32_t>(rg::callGame(rdram, &call, runtime, f, {weapon}));
        if (const uint32_t f = virtualOf(rdram, chara, 0x5Cu))
            arg = static_cast<int32_t>(rg::callGame(rdram, &call, runtime, f, {chara}));
        if (const uint32_t f = virtualOf(rdram, weapon, 0x108u))
            check = static_cast<int32_t>(rg::callGame(rdram, &call, runtime, f, {weapon, static_cast<uint32_t>(arg)}));
    }
    std::fprintf(stderr,
                 "[invalid] chara %d (%08X): answer %u | +0x4BC %u, sub-weapon %08X, its 0xD8 %d, 0x108(%d) %d\n",
                 id, chara, result, ammo, item, d8, arg, check);
}

// Test aid (RG_GUN_TEST=1): in battle, Square (the gun) held a quarter second each
// second, so a scripted run shoots however soon its battle starts.
constexpr uint32_t kScePadRead = 0x0012B800u;
constexpr uint32_t kGameMode = 0x004B51A0u;
PS2Runtime::RecompiledFunction g_padRead = nullptr;

void padRead(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t port = getRegU32(ctx, 4);
    const uint32_t data = getRegU32(ctx, 6) & 0x1FFFFFFFu;
    g_padRead(rdram, ctx, runtime);
    uint32_t mode = 0u;
    if (port != 0u || data == 0u || data + 8u > PS2_RAM_SIZE || !read(rdram, kGameMode, mode) || mode != 7u)
        return;
    static const auto start = std::chrono::steady_clock::now();
    const float t = std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
    if (t - static_cast<float>(static_cast<int>(t)) < 0.25f)
        rdram[data + 3u] = static_cast<uint8_t>(rdram[data + 3u] & ~0x80u);
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (std::getenv("RG_GUN_TEST"))
        rg::timing::hookFunction(runtime, kScePadRead, &padRead, g_padRead);
    rg::timing::hookFunction(runtime, kCanUseSpecial, &canUseSpecial, g_canUse);
    if (std::getenv("RG_GUN_PROBE"))
    {
        rg::timing::hookFunction(runtime, 0x00216700u, &tryStart, g_tryStart);
        rg::timing::hookFunction(runtime, 0x0022B840u, &useAtg, g_useAtg);
        rg::timing::hookFunction(runtime, 0x00214010u, &useOnce, g_useOnce);
        rg::timing::hookFunction(runtime, 0x00228F80u, &gunShoot, g_gunShoot);
        rg::timing::hookFunction(runtime, 0x00229760u, &joBullet, g_joBullet);
        rg::timing::hookFunction(runtime, 0x002EF660u, &getGauge, g_getGauge);
        ShotProbe<0>::name = "weaponShot";
        rg::timing::hookFunction(runtime, 0x00229470u, &ShotProbe<0>::fn, ShotProbe<0>::orig);
        ShotProbe<1>::name = "cmdShot";
        rg::timing::hookFunction(runtime, 0x00229BC0u, &ShotProbe<1>::fn, ShotProbe<1>::orig);
        ShotProbe<2>::name = "atgShot";
        rg::timing::hookFunction(runtime, 0x00229A80u, &ShotProbe<2>::fn, ShotProbe<2>::orig);
    }
    rg::timing::hookFunction(runtime, kGaugeEmpty, &gaugeEmpty, g_gaugeEmpty);
    // After the probe's own hook on the same function (RG_GUN_PROBE), so it wraps it.
    rg::timing::hookFunction(runtime, kGaugeOnce, &gunGate, g_gaugeOnce);
    rg::timing::hookFunction(runtime, kUnitMayAct, &mayAct, g_mayAct);
    if (const char *value = std::getenv("RG_GUN_RELOAD"))
    {
        g_enabled.store(*value != '0', std::memory_order_relaxed);
    }
    if (!rg::timing::hookFunction(runtime, kReloadLimited, &limited, g_limited) ||
        !rg::timing::hookFunction(runtime, kGaugeSpend, &gaugeSpend, g_spend) ||
        !rg::timing::hookFunction(runtime, kChargeUpdate, &chargeUpdate, g_update))
    {
        std::fprintf(stderr, "[rg] guns reload the game's way\n");
    }
}

bool separateGauge()
{
    return g_separate.load(std::memory_order_relaxed);
}

void setSeparateGauge(bool on)
{
    g_separate.store(on, std::memory_order_relaxed);
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::gunreload
