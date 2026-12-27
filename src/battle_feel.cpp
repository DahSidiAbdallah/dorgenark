#include "battle_feel.h"
#include "battle_feel_logic.h"


#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Stubs/Pad.h"
#include "ps2_runtime.h"
#include "scene_timing.h"
#include "smooth_move.h"

#if defined(RG_HAS_SDLGPU)
#include "gfx/backends/sdlgpu/sdlgpu_input.h"
#endif

// How battles feel: the controller's rumble, hit-stop and chaining the sword into the gun.
// The R1 + stick dodge was removed 2026-12-05 (Dah: sides felt inverted, the backflip
// unreliable; parked). Its last version is in git: 380e017.
namespace rg::battlefeel
{
namespace
{

// scePadSetActDirect (a0 port, a1 slot, a2 the six actuator bytes): the game's
// vibration, which the runtime dropped. With the game's aligning (scePadSetActAlign),
// byte 0 is the small motor (on or off) and byte 1 the large one's strength.
constexpr uint32_t kSetActDirect = 0x0012BE90u;

// CharaActionGetCancelMaskMaybe (a0 the character): what the running action lets
// happen now; bits 0x2 and 0x4 let a new command cut in (CharaActionCanCancelMaybe).
// A sword swing allows it only near its end. With chaining on, the leader's swing
// lets the gun cut in at any point: Square newly pressed (the pad's byte 3,
// active-low, 0x80) widens the mask for that moment.
constexpr uint32_t kCancelMask = 0x00210B60u;
constexpr uint32_t kCancelBits = 0x6u;
constexpr uint8_t kButtonSquare = 0x80u;
constexpr uint32_t kActionName = 0xA0Cu; // of a character: its running action's name

// Hit-stop: when the leader's hit deals damage, or the leader takes some
// (BattleUnitOnHit, 0x3B2210: a0 the one hit, a1 the hit, its dealer at +0 with +4
// the kind, 1 a character, and +8 the id; a2 the damage), the scene's clock
// (GameSceneGetTimeStep, 0x1CEBA0) runs at a tenth for 50 ms, 70 ms when the leader is
// hit: the blow lands with weight. The party's leader id is at 0x483820 -> +0x18E.
constexpr uint32_t kOnHit = 0x003B2210u;
constexpr uint32_t kGetTimeStep = 0x001CEBA0u;
constexpr uint32_t kParty = 0x00483820u;
constexpr uint32_t kUnitId = 0xCu;
constexpr float kStopScale = 0.1f;

using Clock = std::chrono::steady_clock;
PS2Runtime::RecompiledFunction g_onHit = nullptr;
PS2Runtime::RecompiledFunction g_timeStep = nullptr;
std::atomic<bool> g_hitStop{true};
Clock::time_point g_stopUntil{};

template <typename T>
bool read(const uint8_t *rdram, uint32_t address, T &out)
{
    address &= 0x1FFFFFFFu;
    if (address == 0u || address + sizeof(T) > PS2_RAM_SIZE)
        return false;
    std::memcpy(&out, rdram + address, sizeof(T));
    return true;
}


void onHit(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t target = getRegU32(ctx, 4);
    const uint32_t hit = getRegU32(ctx, 5);
    const int32_t damage = static_cast<int32_t>(getRegU32(ctx, 6));
    g_onHit(rdram, ctx, runtime);
    uint32_t party = 0u, source = 0u;
    int16_t leader = -2, kind = 0, id = -1;
    int32_t targetId = -1;
    if (damage <= 0 || !g_hitStop.load(std::memory_order_relaxed) || !read(rdram, kParty, party) ||
        !read(rdram, party + 0x18Eu, leader))
        return;
    const bool byLeader = read(rdram, hit, source) && read(rdram, source + 4u, kind) && kind == 1 &&
                          read(rdram, source + 8u, id) && id == leader;
    const bool onLeader = read(rdram, target + kUnitId, targetId) && targetId == leader;
    if (byLeader || onLeader)
        g_stopUntil = Clock::now() + std::chrono::milliseconds(onLeader ? 70 : 50);
}

void timeStep(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_timeStep(rdram, ctx, runtime);
    if (Clock::now() < g_stopUntil)
        ctx->f[0] *= kStopScale;
}

PS2Runtime::RecompiledFunction g_setActDirect = nullptr;
PS2Runtime::RecompiledFunction g_cancelMask = nullptr;
std::atomic<bool> g_rumble{true};
std::atomic<bool> g_chain{true};

void setActDirect(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t port = getRegU32(ctx, 4);
    const uint32_t data = getRegU32(ctx, 6) & 0x1FFFFFFFu;
    if (port == 0u && data != 0u && data + 6u < PS2_RAM_SIZE)
    {
#if defined(RG_HAS_SDLGPU)
        const bool on = g_rumble.load(std::memory_order_relaxed);
        dq8::gfx::setPadRumble(on ? rdram[data] : 0u, on ? rdram[data + 1u] : 0u);
#endif
    }
    g_setActDirect(rdram, ctx, runtime);
}

void cancelMask(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t chara = getRegU32(ctx, 4);
    g_cancelMask(rdram, ctx, runtime);
    if (!g_chain.load(std::memory_order_relaxed) || chara == 0u || chara != rg::smoothmove::leader())
    {
        return;
    }
    static bool wasHeld = false;
    const bool held = (ps2_stubs::getPadDebugSnapshot().ports[0][0].lastData[3] & kButtonSquare) == 0u;
    const bool fresh = held && !wasHeld;
    wasHeld = held;
    uint32_t name = 0u;
    char first = '\0';
    if (fresh && read(rdram, chara + kActionName, name) && read(rdram, name, first) && logic::gunCutsInto(first))
    {
        setReturnS32(ctx, static_cast<int32_t>(getRegU32(ctx, 2) | kCancelBits));
    }
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (!rg::timing::hookFunction(runtime, kSetActDirect, &setActDirect, g_setActDirect) ||
        !rg::timing::hookFunction(runtime, kCancelMask, &cancelMask, g_cancelMask) ||
        !rg::timing::hookFunction(runtime, kOnHit, &onHit, g_onHit) ||
        !rg::timing::hookFunction(runtime, kGetTimeStep, &timeStep, g_timeStep))
    {
        std::fprintf(stderr, "[rg] battle feel: hooks missing\n");
    }
}

void setRumble(bool on)
{
    g_rumble.store(on, std::memory_order_relaxed);
#if defined(RG_HAS_SDLGPU)
    if (!on)
    {
        dq8::gfx::setPadRumble(0u, 0u);
    }
#endif
}

void setHitStop(bool on)
{
    g_hitStop.store(on, std::memory_order_relaxed);
}

void setChaining(bool on)
{
    g_chain.store(on, std::memory_order_relaxed);
}

} // namespace rg::battlefeel