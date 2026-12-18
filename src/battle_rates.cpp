#include "battle_rates.h"
#include "gun_reload.h"


#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

#include <smmintrin.h>

#include "ps2_runtime.h"
#include "Stubs/Pad.h"
#include "return_hook.h"
#include "scene_timing.h"

namespace rg::battlerates
{
namespace
{

constexpr uint32_t kEncounterDistTick = 0x003A5890u;
constexpr uint32_t kBattleCalcResults = 0x003A2100u;
constexpr uint32_t kPartyAddMoney = 0x003C8E90u;
// PartyAddMoney's call for an enemy's money in BattleCalcResults.
constexpr uint32_t kEnemyMoneyReturn = 0x003A2944u;
constexpr uint32_t kResultsBlock = 0x248u;
constexpr uint32_t kExperienceCap = 0x00465C90u;
constexpr uint32_t kActionGaugeRegen = 0x003B6490u;
// RandFloat, and its call for each of an enemy's items in
// BattleCalcResults: the item drops when 100 times the draw is under its
// chance in percent.
constexpr uint32_t kRandFloat = 0x0013C010u;
constexpr uint32_t kItemDropReturn = 0x003A2990u;
// CharaSysEncounterSetupMaybe (0x3A4440), setting up a random battle, keeps
// its Challenge chance in percent in f20: one of the floats 8 bytes apart
// from 0x465C98 (0, 1, 10, 50, 100), picked by the low 4 bits of +0x14 of
// the area's encounter record (s3); kind 5 takes the fifth when the party's
// health in percent (s5) is at most 0x465CC0's (20), the second above it,
// and a kind past 5 the third. The chance goes to 0 when the party's average
// level (s1) is above the record's (+0x15, 7 bits), then when story flag
// 0x3E9 is clear (StateFlagTest, the call returning to 0x3A4E64), and a
// Challenge comes when 100 times a RandFloat (the call returning to
// 0x3A4E78) is under it.
constexpr uint32_t kStateFlagTest = 0x003CCD70u;
constexpr uint32_t kChallengeFlagReturn = 0x003A4E64u;
constexpr uint32_t kChallengeRollReturn = 0x003A4E78u;
constexpr uint32_t kChallengeChances = 0x00465C98u;
constexpr uint32_t kChallengeLowHealth = 0x00465CC0u;
constexpr uint32_t kEncounterChallengeKind = 0x14u;
// CageRecRollCatchesMaybe (0x3E8510), as a trap is set, decides who comes to
// it: an insect is caught when 100 times a RandFloat (the call returning to
// 0x3E89F4), made a whole number, is at most its chance for that trap, less
// 30 for a bait it does not like; above it, the insect gets away.
constexpr uint32_t kTrapCatchReturn = 0x003E89F4u;
// The party (PartyHasMember, 0x3C1E70): its pointer, and in it the number
// of members fighting and their ids, which a character keeps at +0xC.
constexpr uint32_t kParty = 0x00483820u;
constexpr uint32_t kPartyCount = 0x18Cu;
constexpr uint32_t kPartyIds = 0x190u;
constexpr uint32_t kCharaId = 0xCu;
// What a won battle gives each weapon of the members fighting
// (BattleCalcResults, through the weapon's virtuals): ItemWeaponAddGrowth
// (weapon, amount), its gauge, 15 to full (0x465B68), then
// ItemWeaponAddAttr(weapon, attribute, amount), one of its five attributes
// not yet at its maximum, drawn at random. Both 1, each clamped by its
// setter. Known by their calls' return: the hook on BattleCalcResults has
// returned by then (at its first indirect call), so g_results is no guide.
constexpr uint32_t kWeaponAddGrowth = 0x003D3640u;
constexpr uint32_t kWeaponAddAttr = 0x003D3290u;
constexpr uint32_t kWeaponGrowthReturn = 0x003A2DDCu;
constexpr uint32_t kWeaponAttrReturn = 0x003A2EE8u;
// CharaActionGaugeSpend(chara, kind), and the gauge it takes from.
constexpr uint32_t kActionGaugeSpend = 0x003ABCA0u;
constexpr uint32_t kActionGauge = 0x1C4u;
// The gauge's flags (bit 0: spent).
constexpr uint32_t kGaugeFlags = 0x1C8u;
constexpr uint32_t kActionGaugeMax = 0x00465CD0u;
[[maybe_unused]] constexpr uint32_t kButtonSquare = 0x80u;
// InvAddItemCore(inventory, id, place, count, ...), its calls for a drop
// (the bag, then the storage when the bag is full), and the results' items:
// how many kinds, then an entry of an id and a count (99 at most) each.
constexpr uint32_t kInvAddItem = 0x003C6540u;
constexpr uint32_t kDropBagReturn = 0x003A2A7Cu;
constexpr uint32_t kDropStorageReturn = 0x003A2AA4u;
constexpr uint32_t kResultsItemKinds = 0xF6u;
constexpr uint32_t kResultsItems = 0xF8u;
constexpr int16_t kResultsItemCap = 99;
// BattleCalcResults keeps its argument in s4 while it hands out the drops.
constexpr int kResultsReg = 20;

PS2Runtime::RecompiledFunction g_encounterDistTick = nullptr;
PS2Runtime::RecompiledFunction g_battleCalcResults = nullptr;
PS2Runtime::RecompiledFunction g_partyAddMoney = nullptr;
PS2Runtime::RecompiledFunction g_actionGaugeRegen = nullptr;
constexpr uint32_t kUnitActionGaugeRegen = 0x003BD520u;
PS2Runtime::RecompiledFunction g_unitActionGaugeRegen = nullptr;
// The gauge's setter (UnitSetActionGauge, 0x3B6580: a0 the unit, f12 the value; it
// clamps to the maximum at 0x465CD0 and keeps the spent flag at +0x1C8).
constexpr uint32_t kSetActionGauge = 0x003B6580u;
PS2Runtime::RecompiledFunction g_setActionGauge = nullptr;
PS2Runtime::RecompiledFunction g_randFloat = nullptr;
PS2Runtime::RecompiledFunction g_stateFlagTest = nullptr;
PS2Runtime::RecompiledFunction g_weaponAddGrowth = nullptr;
PS2Runtime::RecompiledFunction g_weaponAddAttr = nullptr;
PS2Runtime::RecompiledFunction g_actionGaugeSpend = nullptr;
PS2Runtime::RecompiledFunction g_invAddItem = nullptr;
std::atomic<bool> g_fullActionGauge{false};
std::atomic<bool> g_alwaysDrop{false};
std::atomic<int> g_dropAmount{1};
std::atomic<int> g_encounterRate{100};
std::atomic<int> g_experience{100};
std::atomic<int> g_money{100};
std::atomic<int> g_actionGauge{100};
std::atomic<int> g_itemDrops{100};
std::atomic<int> g_weaponGrowth{100};
std::atomic<int> g_challengeChance{100};
std::atomic<bool> g_challengesAnyLevel{false};
std::atomic<bool> g_insectsNeverEscape{false};
PS2Runtime::RecompiledFunction g_stateFlagTest = nullptr;
// BattleCalcResults's argument while it runs, and whether its experience
// has been scaled yet (the game thread's alone).
uint32_t g_results = 0u;
bool g_experienceScaled = false;

template <typename T>
bool readGuest(const uint8_t *rdram, uint32_t address, T &out)
{
    address &= 0x1FFFFFFFu;
    if (address + sizeof(T) > PS2_RAM_SIZE)
    {
        return false;
    }
    std::memcpy(&out, rdram + address, sizeof(T));
    return true;
}

void encounterDistTick(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const int percent = g_encounterRate.load(std::memory_order_relaxed);
    if (percent != 100)
    {
        ctx->f[12] *= static_cast<float>(percent) / 100.0f;
    }
    g_encounterDistTick(rdram, ctx, runtime);
}

// Once BattleCalcResults has really returned to its caller. It can hand the rest of itself
// back to the run loop at a call (return_hook.h); clearing g_results then skipped the
// experience and money scaling of that battle.
void afterCalcResults(uint8_t *, R5900Context *, PS2Runtime *, uint32_t)
{
    g_results = 0u;
}

void battleCalcResults(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_results = getRegU32(ctx, 4);
    g_experienceScaled = false;
    rg::hooks::callThen(g_battleCalcResults, rdram, ctx, runtime, &afterCalcResults, 0u);
}

void scaleExperience(uint8_t *rdram)
{
    const int percent = g_experience.load(std::memory_order_relaxed);
    uint32_t block = 0u;
    int32_t total = 0, cap = 0;
    if (percent == 100 || !readGuest(rdram, g_results + kResultsBlock, block) || block == 0u ||
        !readGuest(rdram, block, total) || !readGuest(rdram, kExperienceCap, cap))
    {
        return;
    }
    const int64_t scaled = static_cast<int64_t>(total) * percent / 100;
    total = static_cast<int32_t>(std::clamp<int64_t>(scaled, total > 0 && percent > 0 ? 1 : 0, cap));
    std::memcpy(rdram + (block & 0x1FFFFFFFu), &total, sizeof(total));
}

void partyAddMoney(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_results != 0u && getRegU32(ctx, 31) == kEnemyMoneyReturn)
    {
        if (!g_experienceScaled)
        {
            g_experienceScaled = true;
            scaleExperience(rdram);
        }
        const int percent = g_money.load(std::memory_order_relaxed);
        if (percent != 100)
        {
            const int64_t amount = _mm_cvtsi128_si64(ctx->r[5]);
            ctx->r[5] = _mm_set_epi64x(_mm_extract_epi64(ctx->r[5], 1), amount * percent / 100);
        }
    }
    g_partyAddMoney(rdram, ctx, runtime);
}

// A draw in [0, 1) (f0); the item drop's divided by the percentage, which
// multiplies the item's chance, 1 for none at 0%.
// A draw the game compares with a chance, divided by the percentage, which
// multiplies the chance: 1, for never, at 0%.
float scaledDraw(float draw, const std::atomic<int> &option)
{
    const int percent = option.load(std::memory_order_relaxed);
    if (percent == 100)
    {
        return draw;
    }
    return percent > 0 ? draw * 100.0f / static_cast<float>(percent) : 1.0f;
}

// Once RandFloat has returned to `from`, its draw in [0, 1) (f0): the item
// drop's and the Challenge's scaled, the trap's 0, a catch, when insects
// never get away.
void afterRandFloat(uint8_t *, R5900Context *ctx, PS2Runtime *, uint32_t from)
{
    if (from == kItemDropReturn)
    {
        ctx->f[0] = g_alwaysDrop.load(std::memory_order_relaxed) ? 0.0f : scaledDraw(ctx->f[0], g_itemDrops);
    }
    else if (from == kChallengeRollReturn)
    {
        ctx->f[0] = scaledDraw(ctx->f[0], g_challengeChance);
    }
    else if (from == kTrapCatchReturn && g_insectsNeverEscape.load(std::memory_order_relaxed))
    {
        ctx->f[0] = 0.0f;
    }
}

void randFloat(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t returnPc = getRegU32(ctx, 31);
    if (returnPc == kItemDropReturn || returnPc == kChallengeRollReturn || returnPc == kTrapCatchReturn)
    {
        rg::hooks::callThen(g_randFloat, rdram, ctx, runtime, &afterRandFloat, returnPc);
        return;
    }
    g_randFloat(rdram, ctx, runtime);
}

// The Challenge chance the game picks for encounter record `record`, the
// party's health at `health` percent, before its level test.
bool challengeChance(const uint8_t *rdram, uint32_t record, int32_t health, float &chance)
{
    uint8_t kind = 0;
    if (!readGuest(rdram, record + kEncounterChallengeKind, kind))
    {
        return false;
    }
    kind &= 0xFu;
    uint32_t slot = 2u; // a kind past 5
    if (kind <= 4u)
    {
        slot = kind;
    }
    else if (kind == 5u)
    {
        int32_t low = 0;
        if (!readGuest(rdram, kChallengeLowHealth, low))
        {
            return false;
        }
        slot = health <= low ? 4u : 1u;
    }
    return readGuest(rdram, kChallengeChances + 8u * slot, chance);
}

// As the story flag that lets Challenges come is tested, the area's chance
// put back where the party's level took it to 0: the caller finds it in f20
// once the test returns (the test leaves it alone), and takes it to 0 again
// itself when the flag is clear.
void stateFlagTest(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t returnPc = getRegU32(ctx, 31);
    float chance = 0.0f;
    if (returnPc == kChallengeFlagReturn && g_challengesAnyLevel.load(std::memory_order_relaxed) &&
        challengeChance(rdram, getRegU32(ctx, 19), static_cast<int32_t>(getRegU32(ctx, 21)), chance))
    {
        ctx->f[20] = chance;
    }
    g_stateFlagTest(rdram, ctx, runtime);
}

// A dropped item, given `drop_amount` times over; the results' entry for it,
// which the game has just raised by 1, raised by the rest.
void invAddItem(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t returnPc = getRegU32(ctx, 31);
    const int amount = g_dropAmount.load(std::memory_order_relaxed);
    if (amount > 1 && (returnPc == kDropBagReturn || returnPc == kDropStorageReturn))
    {
        ctx->r[7] = _mm_set_epi64x(_mm_extract_epi64(ctx->r[7], 1), amount);
        uint32_t block = 0u;
        int16_t kinds = 0;
        const int16_t id = static_cast<int16_t>(getRegU32(ctx, 5));
        if (returnPc == kDropBagReturn && readGuest(rdram, getRegU32(ctx, kResultsReg) + kResultsBlock, block) &&
            block != 0u && readGuest(rdram, block + kResultsItemKinds, kinds))
        {
            for (int16_t i = 0; i < kinds && i < 3; ++i)
            {
                const uint32_t entry = block + kResultsItems + 4u * static_cast<uint32_t>(i);
                int16_t entryId = -1, count = 0;
                if (readGuest(rdram, entry, entryId) && entryId == id && readGuest(rdram, entry + 2u, count))
                {
                    count = static_cast<int16_t>(std::min<int>(count + amount - 1, kResultsItemCap));
                    std::memcpy(rdram + ((entry + 2u) & 0x1FFFFFFFu), &count, sizeof(count));
                    break;
                }
            }
        }
    }
    g_invAddItem(rdram, ctx, runtime);
}

// A weapon's growth from a won battle (the call returning to `from`), its
// amount in register `reg`, times the percentage.
void scaleWeaponAmount(R5900Context *ctx, uint32_t from, int reg)
{
    const int percent = g_weaponGrowth.load(std::memory_order_relaxed);
    if (getRegU32(ctx, 31) == from && percent != 100)
    {
        const int64_t amount = static_cast<int32_t>(getRegU32(ctx, reg));
        ctx->r[reg] = _mm_set_epi64x(_mm_extract_epi64(ctx->r[reg], 1), amount * percent / 100);
    }
}

void weaponAddGrowth(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    scaleWeaponAmount(ctx, kWeaponGrowthReturn, 5);
    g_weaponAddGrowth(rdram, ctx, runtime);
}

void weaponAddAttr(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    scaleWeaponAmount(ctx, kWeaponAttrReturn, 6);
    g_weaponAddAttr(rdram, ctx, runtime);
}

bool inParty(const uint8_t *rdram, uint32_t chara)
{
    uint32_t party = 0u;
    int32_t id = 0;
    int16_t count = 0;
    if (!readGuest(rdram, kParty, party) || party == 0u || !readGuest(rdram, chara + kCharaId, id) ||
        !readGuest(rdram, party + kPartyCount, count))
    {
        return false;
    }
    for (int16_t i = 0; i < count && i < 32; ++i)
    {
        int16_t member = -1;
        if (readGuest(rdram, party + kPartyIds + 2u * static_cast<uint32_t>(i), member) && member == id)
        {
            return true;
        }
    }
    return false;
}

void actionGaugeRegenWith(PS2Runtime::RecompiledFunction original, uint8_t *rdram, R5900Context *ctx,
                          PS2Runtime *runtime)
{
    const int percent = g_actionGauge.load(std::memory_order_relaxed);
    if (percent != 100 && inParty(rdram, getRegU32(ctx, 4)))
    {
        ctx->f[12] *= static_cast<float>(percent) / 100.0f;
    }
    original(rdram, ctx, runtime);
}

// Each frame, before UnitBaseUpdate (0x3B0BF0, a0 the unit) runs for a unit: the gun's
// button lifts the spent flag (below).
void gaugeBeforeUpdate(uint8_t *rdram, uint32_t unit)
{
    // RG_GUN_PROBE (test only): the unit's gauge, its flags (+0x1C8, bit 0 spent) and
    // the pad's buttons, every 120 frames. Lifting the spent flag and lending the gauge
    // while the gun's button was held did not let the gun fire on a spent gauge
    // (2026-11-13): what stops it is still to find.
    if (rg::gunreload::separateGauge() && inParty(rdram, unit))
    {
        uint32_t buttons = 0u;
        const uint32_t chara = unit & 0x1FFFFFFFu;
        uint8_t flags = 0u;
        if (readGuest(rdram, chara + kGaugeFlags, flags))
        {
            // The pad's last packet as the game got it: byte 3 is L2 R2 L1 R1 Triangle
            // Circle Cross Square, low when held (the game's word at 0x4B2574 is the
            // field's only).
            const uint8_t byte3 = ps2_stubs::getPadDebugSnapshot().ports[0][0].lastData[3];
            buttons = static_cast<uint8_t>(~byte3);
            static const bool probe = std::getenv("RG_GUN_PROBE") != nullptr;
            static int frames = 0;
            if (probe && (++frames % 120) == 0)
            {
                float g = 0.0f;
                readGuest(rdram, chara + kActionGauge, g);
                std::fprintf(stderr, "[gunprobe] unit %08X buttons %08X flags %02X gauge %.0f\n", chara, buttons, flags, g);
            }
        }
    }
}

// And after it: RG_GAUGE_DRAIN (test only) and the full gauge, through the setter.
void gaugeAfterUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t unit)
{
    // RG_GAUGE_DRAIN=1 (test only): the party's gauge kept at 0 through its setter.
    static const bool drain = std::getenv("RG_GAUGE_DRAIN") != nullptr;
    if (drain && inParty(rdram, unit))
    {
        static bool told = false;
        if (!told && g_setActionGauge)
        {
            told = true;
            R5900Context call = *ctx;
            call.f[12] = 0.0f;
            call.r[4] = _mm_set_epi64x(0, unit);
            g_setActionGauge(rdram, &call, runtime);
            float after = -1.0f;
            readGuest(rdram, unit + kActionGauge, after);
            std::fprintf(stderr, "[gunprobe] setter to 0 left %.0f\n", after);
        }
        const float zero = 0.0f;
        std::memcpy(rdram + ((unit + kActionGauge) & 0x1FFFFFFFu), &zero, sizeof(zero));
        rdram[(unit + kGaugeFlags) & 0x1FFFFFFFu] |= 1u;
    }
    // Full Action Gauge: kept at the most the setter allows (it clamps to the maximum at
    // 0x465CD0) every frame, whatever spent it (the attacks' cost alone was put back
    // before, and the gauge still ran out slowly).
    if (g_fullActionGauge.load(std::memory_order_relaxed) && inParty(rdram, unit))
    {
        int32_t most = 0;
        if (readGuest(rdram, kActionGaugeMax, most) && most > 0)
        {
            const float full = static_cast<float>(most);
            std::memcpy(rdram + ((unit + kActionGauge) & 0x1FFFFFFFu), &full, sizeof(full));
            rdram[(unit + kGaugeFlags) & 0x1FFFFFFFu] &= static_cast<uint8_t>(~1u);
        }
    }
}

PS2Runtime::RecompiledFunction g_unitBaseUpdate = nullptr;
constexpr uint32_t kUnitBaseUpdate = 0x003B0BF0u;

void unitBaseUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t unit = getRegU32(ctx, 4);
    gaugeBeforeUpdate(rdram, unit);
    R5900Context saved = *ctx;
    g_unitBaseUpdate(rdram, ctx, runtime);
    gaugeAfterUpdate(rdram, &saved, runtime, unit);
}

// Two classes' refills (0x3B6490 and UnitActionGaugeRegen 0x3BD520, the party's), the
// same arguments: both go through the same handler.
void actionGaugeRegen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    actionGaugeRegenWith(g_actionGaugeRegen, rdram, ctx, runtime);
}

void unitActionGaugeRegen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    actionGaugeRegenWith(g_unitActionGaugeRegen, rdram, ctx, runtime);
}

// An attack's cost, put back.
void actionGaugeSpend(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t chara = getRegU32(ctx, 4);
    float gauge = 0.0f;
    const bool keep = g_fullActionGauge.load(std::memory_order_relaxed) && inParty(rdram, chara) &&
                      readGuest(rdram, chara + kActionGauge, gauge);
    g_actionGaugeSpend(rdram, ctx, runtime);
    if (keep)
    {
        std::memcpy(rdram + ((chara + kActionGauge) & 0x1FFFFFFFu), &gauge, sizeof(gauge));
    }
}

void setFrom(const char *name, void (*set)(int))
{
    if (const char *value = std::getenv(name))
    {
        set(std::atoi(value));
    }
}

// A switch: 1 turns it on, 0 off, whatever the menu says; empty, the
// menu's stands.
void switchFrom(const char *name, void (*set)(bool))
{
    const char *value = std::getenv(name);
    if (value && *value)
    {
        set(*value != '0');
    }
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_setActionGauge = runtime.lookupFunction(kSetActionGauge);
    setFrom("RG_ENCOUNTER_RATE", &setEncounterRate);
    setFrom("RG_BATTLE_EXPERIENCE", &setExperience);
    setFrom("RG_BATTLE_MONEY", &setMoney);
    setFrom("RG_ACTION_GAUGE", &setActionGauge);
    setFrom("RG_ITEM_DROPS", &setItemDrops);
    setFrom("RG_WEAPON_GROWTH", &setWeaponGrowth);
    setFrom("RG_DROP_AMOUNT", &setDropAmount);
    setFrom("RG_FULL_ACTION_GAUGE", [](int on) { setFullActionGauge(on != 0); });
    setFrom("RG_ALWAYS_DROP", [](int on) { setAlwaysDrop(on != 0); });
    setFrom("RG_CHALLENGE_CHANCE", &setChallengeChance);
    setFrom("RG_CHALLENGES_ANY_LEVEL", [](int on) { setChallengesAnyLevel(on != 0); });
    setFrom("RG_INSECTS_NEVER_ESCAPE", [](int on) { setInsectsNeverEscape(on != 0); });
    // Each on its own: one that fails leaves the others' options working.
    bool complete = rg::timing::hookFunction(runtime, kEncounterDistTick, &encounterDistTick, g_encounterDistTick);
    complete &= rg::timing::hookFunction(runtime, kBattleCalcResults, &battleCalcResults, g_battleCalcResults);
    complete &= rg::timing::hookFunction(runtime, kPartyAddMoney, &partyAddMoney, g_partyAddMoney);
    complete &= rg::timing::hookFunction(runtime, kActionGaugeRegen, &actionGaugeRegen, g_actionGaugeRegen);
    complete &=
        rg::timing::hookFunction(runtime, kUnitActionGaugeRegen, &unitActionGaugeRegen, g_unitActionGaugeRegen);
    complete &= rg::timing::hookFunction(runtime, kUnitBaseUpdate, &unitBaseUpdate, g_unitBaseUpdate);
    complete &= rg::timing::hookFunction(runtime, kRandFloat, &randFloat, g_randFloat);
    complete &= rg::timing::hookFunction(runtime, kWeaponAddGrowth, &weaponAddGrowth, g_weaponAddGrowth);
    complete &= rg::timing::hookFunction(runtime, kWeaponAddAttr, &weaponAddAttr, g_weaponAddAttr);
    complete &= rg::timing::hookFunction(runtime, kActionGaugeSpend, &actionGaugeSpend, g_actionGaugeSpend);
    complete &= rg::timing::hookFunction(runtime, kInvAddItem, &invAddItem, g_invAddItem);
    complete &= rg::timing::hookFunction(runtime, kStateFlagTest, &stateFlagTest, g_stateFlagTest);
    if (!complete)
    {
        std::fprintf(stderr, "[rg] battle rates: some hooks are missing, see above\n");
    }
}

void setEncounterRate(int percent)
{
    g_encounterRate.store(std::max(percent, 0), std::memory_order_relaxed);
}

void setExperience(int percent)
{
    g_experience.store(std::max(percent, 0), std::memory_order_relaxed);
}

void setMoney(int percent)
{
    g_money.store(std::max(percent, 0), std::memory_order_relaxed);
}

void setActionGauge(int percent)
{
    g_actionGauge.store(std::max(percent, 0), std::memory_order_relaxed);
}

void setItemDrops(int percent)
{
    g_itemDrops.store(std::max(percent, 0), std::memory_order_relaxed);
}

void setWeaponGrowth(int percent)
{
    g_weaponGrowth.store(std::max(percent, 0), std::memory_order_relaxed);
}

void setFullActionGauge(bool on)
{
    g_fullActionGauge.store(on, std::memory_order_relaxed);
}

void setAlwaysDrop(bool on)
{
    g_alwaysDrop.store(on, std::memory_order_relaxed);
}

void setDropAmount(int amount)
{
    g_dropAmount.store(std::clamp(amount, 1, 10), std::memory_order_relaxed);
}

void setChallengeChance(int percent)
{
    g_challengeChance.store(std::max(percent, 0), std::memory_order_relaxed);
}

void setChallengesAnyLevel(bool on)
{
    g_challengesAnyLevel.store(on, std::memory_order_relaxed);
}

void setInsectsNeverEscape(bool on)
{
    g_insectsNeverEscape.store(on, std::memory_order_relaxed);
}

} // namespace rg::battlerates
