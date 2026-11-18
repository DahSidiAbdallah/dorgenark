#include "lock_on.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>

#include "game_call.h"
#include "ps2_runtime.h"
#include "scene_timing.h"

// Battle lock-on: when the locked enemy falls, the lock moves to the next one.
//
// While locked, BattleModeUpdate checks the target each frame and, when it is gone or
// down (its vfunc 0xC0), clears the lock through TargetMngClearTargetThunk (0x313A60,
// returning to 0x2818F4). The target manager (0x4E7E60, stepped by TargetMngStep
// 0x31F330) keeps choosing the enemy the aim would take: TargetMngGetTargetRef gives it
// (+0xC0) while there is one. After a lock lost that way, the next steps lock that
// choice with TargetMngSetTarget, as the lock button does, unless it is the fallen one.
namespace rg::lockon
{
namespace
{

constexpr uint32_t kClearOnLost = 0x00313A60u;
constexpr uint32_t kLostReturn = 0x002818F4u;
constexpr uint32_t kTargetMngStep = 0x0031F330u;
constexpr uint32_t kTargetMng = 0x004E7E60u;
constexpr uint32_t kLockedId = 0x00482A4Cu; // < 0: no lock
constexpr uint32_t kGetTargetRef = 0x00320820u;
constexpr uint32_t kTargetRefGetId = 0x002E7120u;
constexpr uint32_t kSetTarget = 0x00313AD0u;

using Clock = std::chrono::steady_clock;

PS2Runtime::RecompiledFunction g_clear = nullptr;
PS2Runtime::RecompiledFunction g_step = nullptr;
std::atomic<bool> g_enabled{true};
Clock::time_point g_relockUntil{};
int32_t g_lostId = -1;

int32_t lockedId(const uint8_t *rdram)
{
    int32_t id = -1;
    std::memcpy(&id, rdram + kLockedId, sizeof(id));
    return id;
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

void step(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_step(rdram, ctx, runtime);
    if (g_lostId < 0)
    {
        return;
    }
    if (Clock::now() > g_relockUntil || lockedId(rdram) >= 0)
    {
        g_lostId = -1;
        return;
    }
    const uint32_t ref = callGame(rdram, ctx, runtime, kGetTargetRef, {kTargetMng});
    if (ref == 0u)
    {
        return;
    }
    const int32_t id = static_cast<int32_t>(callGame(rdram, ctx, runtime, kTargetRefGetId, {ref}));
    if (id < 0 || id == g_lostId)
    {
        return;
    }
    callGame(rdram, ctx, runtime, kSetTarget, {ref});
    g_lostId = -1;
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (!rg::timing::hookFunction(runtime, kClearOnLost, &clearOnLost, g_clear) ||
        !rg::timing::hookFunction(runtime, kTargetMngStep, &step, g_step))
    {
        std::fprintf(stderr, "[rg] lock-on: hooks missing\n");
    }
}

void setAutoRelock(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::lockon
