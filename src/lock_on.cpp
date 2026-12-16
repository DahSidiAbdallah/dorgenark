#include "lock_on.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "game_call.h"
#include "lock_on_logic.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "scene_timing.h"
#include "smooth_move.h"

// Battle lock-on: when the locked enemy falls, the lock moves to the nearest one left;
// while locked, a clearly nearer enemy takes the lock, unless the player went to this one
// themselves (TargetMngCycleAndSetTarget, the battle's two buttons for the next and the last).
//
// While locked, BattleModeUpdate checks the target each frame and, when it is gone or
// down (its vfunc 0xC0), clears the lock through TargetMngClearTargetThunk (0x313A60,
// returning to 0x2818F4). The target manager (0x4E7E60) is stepped by TargetMngStep
// (0x31F330) every frame; TargetMngGetTargetRef gives the enemy its aim would take.
//
// Each unit fighting passes through UnitBaseUpdate (a0 the unit, its id at +0xC) every
// frame. The party: its pointer at 0x483820, the number fighting at +0x18C and their
// ids at +0x190. The leader's id: GameData (0x4B8B30) +0x18 -> +0x18E. CharaIsDead
// (0x3B1C80). A target reference is made as the scripts' auto lock-on makes one
// (CharaCmdAutoLockon): TargetRefCtor, TargetRefSetAttachPoint(ref, id, 0x82, 0),
// TargetRefResolve(ref, 0); TargetRefGetPos(ref, out) gives where it is, and
// TargetMngSetTarget(ref) locks it as the lock button does.
namespace rg::lockon
{
namespace
{

constexpr uint32_t kClearOnLost = 0x00313A60u;
constexpr uint32_t kLostReturn = 0x002818F4u;
// TargetMngStep (0x31F330) by its only caller, the task (TaskStepTargetMng): that one jumps
// straight to it, past the function table, so a hook on it never runs.
constexpr uint32_t kTargetMngStep = 0x003135A0u;
constexpr uint32_t kTargetMng = 0x004E7E60u;
constexpr uint32_t kLockedId = 0x00482A4Cu; // < 0: no lock
constexpr uint32_t kGetTargetRef = 0x00320820u;
constexpr uint32_t kTargetRefGetId = 0x002E7120u;
constexpr uint32_t kSetTarget = 0x00313AD0u;
constexpr uint32_t kCycleTarget = 0x00313A10u;
constexpr uint32_t kUnitBaseUpdate = 0x003B0BF0u;
constexpr uint32_t kUnitId = 0xCu;
constexpr uint32_t kParty = 0x00483820u;
constexpr uint32_t kPartyCount = 0x18Cu;
constexpr uint32_t kPartyIds = 0x190u;
constexpr uint32_t kCharaIsDead = 0x003B1C80u;
constexpr uint32_t kRefCtor = 0x002E71F0u;
constexpr uint32_t kRefSetAttach = 0x002E65F0u;
constexpr uint32_t kRefResolve = 0x002E5ED0u;
constexpr uint32_t kRefGetPos = 0x002E6A60u;
constexpr uint32_t kKindChara = 0x82u;
// The game's marker: a model TargetMngDraw1 places on the target (ModelSetPos,
// 0x151110: a0 the model, a1 the position, called to return to 0x31F1DC). With the new
// reticle it is placed far below, out of sight.
constexpr uint32_t kModelSetPos = 0x00151110u;
constexpr uint32_t kMarkerPlaceReturn = 0x0031F1DCu;
// And its four darts round the target (TargetSlotDraw), left out while the ring shows.
constexpr uint32_t kTargetSlotDraw = 0x00320B00u;

using Clock = std::chrono::steady_clock;

// A lock moves to a nearer enemy only when that one is at most 60% as far and 3 metres
// nearer (the game's units are 20 to the metre), has stayed so for 0.8 s, and the last
// move was 2 s ago or more.
constexpr float kCloserShare = 0.6f;
constexpr float kCloserBy = 60.0f;
constexpr auto kCloserFor = std::chrono::milliseconds(800);
constexpr auto kSwitchGap = std::chrono::milliseconds(2000);

PS2Runtime::RecompiledFunction g_clear = nullptr;
PS2Runtime::RecompiledFunction g_step = nullptr;
PS2Runtime::RecompiledFunction g_cycle = nullptr;
logic::Chosen g_chosen; // the game thread's
PS2Runtime::RecompiledFunction g_unitUpdate = nullptr;
std::atomic<bool> g_enabled{true};
std::atomic<bool> g_closer{true};
std::atomic<bool> g_reticle{true};
PS2Runtime::RecompiledFunction g_modelSetPos = nullptr;
bool g_reticleKnown = false;
int32_t g_reticleId = -1;
float g_reticleAt[3] = {};
Clock::time_point g_relockUntil{};
int32_t g_lostId = -1;

struct Unit
{
    uint32_t address = 0u;
    int32_t id = -1;
    Clock::time_point seen{};
};
Unit g_units[48];
int32_t g_closerId = -1;
Clock::time_point g_closerSince{};
Clock::time_point g_lastSwitch{};

template <typename T>
bool read(const uint8_t *rdram, uint32_t address, T &out)
{
    address &= 0x1FFFFFFFu;
    if (address == 0u || address + sizeof(T) > PS2_RAM_SIZE)
        return false;
    std::memcpy(&out, rdram + address, sizeof(T));
    return true;
}

int32_t lockedId(const uint8_t *rdram)
{
    int32_t id = -1;
    std::memcpy(&id, rdram + kLockedId, sizeof(id));
    return id;
}

bool inParty(const uint8_t *rdram, int32_t id)
{
    uint32_t party = 0u;
    int16_t count = 0;
    if (!read(rdram, kParty, party) || !read(rdram, party + kPartyCount, count))
        return false;
    for (int16_t i = 0; i < count && i < 32; ++i)
    {
        int16_t member = -1;
        if (read(rdram, party + kPartyIds + 2u * static_cast<uint32_t>(i), member) && member == id)
            return true;
    }
    return false;
}

void unitUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t unit = getRegU32(ctx, 4);
    g_unitUpdate(rdram, ctx, runtime);
    int32_t id = -1;
    if (!read(rdram, unit + kUnitId, id) || id < 0)
        return;
    const Clock::time_point now = Clock::now();
    Unit *slot = nullptr;
    for (Unit &known : g_units)
    {
        if (known.address == unit)
        {
            slot = &known;
            break;
        }
        if (!slot && (known.address == 0u || now - known.seen > std::chrono::milliseconds(500)))
            slot = &known;
    }
    if (slot)
        *slot = {unit, id, now};
}

// A reference to the unit with this id in the hook's scratch, 0 when it does not resolve.
uint32_t makeRef(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, int32_t id)
{
    const uint32_t ref = callScratch(ctx);
    callGame(rdram, ctx, runtime, kRefCtor, {ref});
    callGame(rdram, ctx, runtime, kRefSetAttach, {ref, static_cast<uint32_t>(id), kKindChara, 0u});
    return callGame(rdram, ctx, runtime, kRefResolve, {ref, 0u}) != 0u ? ref : 0u;
}

bool positionOf(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, int32_t id, float out[3])
{
    const uint32_t ref = makeRef(rdram, ctx, runtime, id);
    if (ref == 0u)
        return false;
    const uint32_t at = ref + 0x80u;
    callGame(rdram, ctx, runtime, kRefGetPos, {ref, at});
    for (int i = 0; i < 3; ++i)
        if (!read(rdram, at + 4u * static_cast<uint32_t>(i), out[i]))
            return false;
    return true;
}

// The nearest living enemy to `from` but `skip`, and its distance; -1 for none.
int32_t nearestEnemy(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, int32_t skip, const float from[3],
                     float &distance)
{
    const Clock::time_point now = Clock::now();
    int32_t best = -1;
    distance = 1e30f;
    for (const Unit &unit : g_units)
    {
        if (unit.address == 0u || now - unit.seen > std::chrono::milliseconds(300) || unit.id == skip ||
            inParty(rdram, unit.id) || callGame(rdram, ctx, runtime, kCharaIsDead, {unit.address}) != 0u)
            continue;
        float at[3] = {};
        if (!positionOf(rdram, ctx, runtime, unit.id, at))
            continue;
        const float d = std::hypot(at[0] - from[0], at[2] - from[2]);
        if (d < distance)
        {
            distance = d;
            best = unit.id;
        }
    }
    return best;
}

// The leader's own place, from their character (a reference to the party's does not resolve).
bool leaderPosition(uint8_t *rdram, float out[3])
{
    const uint32_t leader = rg::smoothmove::leader() & 0x1FFFFFFFu;
    for (uint32_t i = 0; i < 3u; ++i)
        if (leader == 0u || !read(rdram, leader + 0x70u + 4u * i, out[i]))
            return false;
    return true;
}

bool lockOn(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, int32_t id)
{
    const uint32_t ref = makeRef(rdram, ctx, runtime, id);
    if (ref == 0u)
        return false;
    callGame(rdram, ctx, runtime, kSetTarget, {ref});
    g_lastSwitch = Clock::now();
    return true;
}

void modelSetPos(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t vec = getRegU32(ctx, 5) & 0x1FFFFFFFu;
    // Hidden only when the new reticle is drawn in its place (as slotDraw): a target the
    // reticle can't place keeps the game's own marker.
    if (getRegU32(ctx, 31) == kMarkerPlaceReturn && g_reticle.load(std::memory_order_relaxed) && g_reticleKnown &&
        lockedId(rdram) >= 0 && vec != 0u && vec + 8u <= PS2_RAM_SIZE)
    {
        float y = 0.0f;
        std::memcpy(&y, rdram + vec + 4u, sizeof(y));
        y -= 100000.0f;
        std::memcpy(rdram + vec + 4u, &y, sizeof(y));
    }
    g_modelSetPos(rdram, ctx, runtime);
}

PS2Runtime::RecompiledFunction g_slotDraw = nullptr;
void slotDraw(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_reticleKnown && lockedId(rdram) >= 0)
    {
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    g_slotDraw(rdram, ctx, runtime);
}

void clearOnLost(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    const int32_t was = lockedId(rdram);
    g_clear(rdram, ctx, runtime);
    if (ra == kLostReturn && was >= 0 && g_enabled.load(std::memory_order_relaxed))
    {
        g_lostId = was;
        g_relockUntil = Clock::now() + std::chrono::milliseconds(1500);
    }
}

void afterCycle(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t)
{
    g_chosen.picked(lockedId(rdram));
}

void cycleTarget(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    rg::hooks::callThen(g_cycle, rdram, ctx, runtime, &afterCycle, 0u);
}

void closerSwitch(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, int32_t locked)
{
    const Clock::time_point now = Clock::now();
    float leader[3] = {}, target[3] = {}, nearest = 0.0f;
    int32_t candidate = -1;
    if (now - g_lastSwitch > kSwitchGap && leaderPosition(rdram, leader) &&
        positionOf(rdram, ctx, runtime, locked, target))
    {
        const float current = std::hypot(target[0] - leader[0], target[2] - leader[2]);
        const int32_t id = nearestEnemy(rdram, ctx, runtime, locked, leader, nearest);
        if (id >= 0 && nearest < current * kCloserShare && current - nearest > kCloserBy)
            candidate = id;
    }
    if (candidate < 0 || candidate != g_closerId)
    {
        g_closerId = candidate;
        g_closerSince = now;
    }
    else if (now - g_closerSince > kCloserFor)
    {
        lockOn(rdram, ctx, runtime, candidate);
        g_closerId = -1;
    }
}

void step(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_step(rdram, ctx, runtime);
    static uint32_t frame = 0u;
    ++frame;
    const int32_t locked = lockedId(rdram);
    g_reticleId = locked;
    g_reticleKnown = locked >= 0 && g_reticle.load(std::memory_order_relaxed) &&
                     positionOf(rdram, ctx, runtime, locked, g_reticleAt);
    const bool mayMove = g_chosen.mayMove(locked);
    static int32_t lastLogged = -1;
    if (locked != lastLogged)
    {
        lastLogged = locked;
        std::fprintf(stderr, "[lockon] locked %d%s, reticle %s\n", locked, locked >= 0 && !mayMove ? " (chosen)" : "",
                     g_reticleKnown ? "placed" : "none");
    }
    if (locked >= 0 && g_lostId < 0)
    {
        // Checked every sixth step: a handful of game calls per enemy.
        if (!mayMove)
            g_closerId = -1;
        else if (g_closer.load(std::memory_order_relaxed) && frame % 6u == 0u)
            closerSwitch(rdram, ctx, runtime, locked);
        return;
    }
    if (g_lostId < 0)
        return;
    if (Clock::now() > g_relockUntil || locked >= 0)
    {
        g_lostId = -1;
        return;
    }
    // The nearest enemy left, else the one the game's aim picks.
    float leader[3] = {}, nearest = 0.0f;
    if (leaderPosition(rdram, leader))
    {
        const int32_t id = nearestEnemy(rdram, ctx, runtime, g_lostId, leader, nearest);
        if (id >= 0 && lockOn(rdram, ctx, runtime, id))
        {
            g_lostId = -1;
            return;
        }
    }
    const uint32_t ref = callGame(rdram, ctx, runtime, kGetTargetRef, {kTargetMng});
    if (ref == 0u)
        return;
    const int32_t id = static_cast<int32_t>(callGame(rdram, ctx, runtime, kTargetRefGetId, {ref}));
    if (id < 0 || id == g_lostId)
        return;
    callGame(rdram, ctx, runtime, kSetTarget, {ref});
    g_lostId = -1;
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (!rg::timing::hookFunction(runtime, kClearOnLost, &clearOnLost, g_clear) ||
        !rg::timing::hookFunction(runtime, kTargetMngStep, &step, g_step) ||
        !rg::timing::hookFunction(runtime, kCycleTarget, &cycleTarget, g_cycle) ||
        !rg::timing::hookFunction(runtime, kUnitBaseUpdate, &unitUpdate, g_unitUpdate) ||
        !rg::timing::hookFunction(runtime, kTargetSlotDraw, &slotDraw, g_slotDraw) ||
        !rg::timing::hookFunction(runtime, kModelSetPos, &modelSetPos, g_modelSetPos))
    {
        std::fprintf(stderr, "[rg] lock-on: hooks missing\n");
    }
}

void setAutoRelock(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

void setReticle(bool on)
{
    g_reticle.store(on, std::memory_order_relaxed);
}

bool reticleShown()
{
    return g_reticleKnown;
}

int32_t reticleId()
{
    return g_reticleKnown ? g_reticleId : -1;
}

bool reticle(float position[3])
{
    if (!g_reticleKnown)
        return false;
    std::memcpy(position, g_reticleAt, sizeof(g_reticleAt));
    return true;
}

void setCloserSwitch(bool on)
{
    g_closer.store(on, std::memory_order_relaxed);
}

} // namespace rg::lockon
