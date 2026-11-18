#include "battle_feel.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "Stubs/Pad.h"
#include "ps2_runtime.h"
#include "scene_timing.h"
#include "smooth_move.h"

#if defined(RG_HAS_SDLGPU)
#include "gfx/backends/sdlgpu/sdlgpu_input.h"
#endif

// How battles feel: the controller's rumble and chaining the sword into the gun.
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

// The dodge: in battle (game mode 7, at 0x4B51A0), R2 (the battle's sprint) tapped
// (let go within 0.2 s) makes the leader hop away: Circle (the jump) is pressed in the
// pad report (scePadRead, 0x12B800: the second byte, active-low, R2 0x02, Circle
// 0x20) for two reads, and for 0.3 s the leader is pushed 6 metres a second more
// along the stick, or backward with the stick at rest, through the movement the
// game's own motions add (CharaAddActMove, 0x238740: a0 the character, a1 the
// vector, summed at +0xB0 and moved with collision).
constexpr uint32_t kScePadRead = 0x0012B800u;
constexpr uint32_t kGameMode = 0x004B51A0u;
constexpr uint32_t kModeBattle = 7u;
constexpr uint8_t kR2 = 0x02u;
constexpr uint8_t kCircle = 0x20u;
constexpr uint32_t kAddActMove = 0x00238740u;
constexpr uint32_t kMoveDir = 0x450u;
constexpr uint32_t kFacing = 0x440u;
constexpr float kDodgeSpeed = 600.0f; // centimetres a second
constexpr auto kDodgeFor = std::chrono::milliseconds(300);
constexpr auto kTapWithin = std::chrono::milliseconds(200);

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

PS2Runtime::RecompiledFunction g_padRead = nullptr;
PS2Runtime::RecompiledFunction g_addActMove = nullptr;
PS2Runtime::RecompiledFunction g_onHit = nullptr;
PS2Runtime::RecompiledFunction g_timeStep = nullptr;
std::atomic<bool> g_dodge{true};
std::atomic<bool> g_hitStop{true};
Clock::time_point g_r2Down{};
bool g_r2Held = false;
int g_jumpReads = 0;
Clock::time_point g_dodgeUntil{};
Clock::time_point g_dodgeLast{};
float g_dodgeDir[2] = {0.0f, 0.0f};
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

void startDodge(const uint8_t *rdram)
{
    const uint32_t leader = rg::smoothmove::leader();
    float dir[3] = {}, facing[3] = {};
    if (leader == 0u || !read(rdram, leader + kMoveDir, dir) || !read(rdram, leader + kFacing, facing))
        return;
    float x = dir[0], z = dir[2];
    float length = std::hypot(x, z);
    // The stick at rest (or no direction yet): a step back from where the leader faces.
    const auto &pad = ps2_stubs::getPadDebugSnapshot().ports[0][0].lastData;
    const bool stickAtRest = std::abs(int(pad[6]) - 128) < 40 && std::abs(int(pad[7]) - 128) < 40;
    if (length < 0.1f || stickAtRest)
    {
        x = -facing[0];
        z = -facing[2];
        length = std::hypot(x, z);
    }
    if (length < 0.001f)
        return;
    g_dodgeDir[0] = x / length;
    g_dodgeDir[1] = z / length;
    g_jumpReads = 2;
    g_dodgeUntil = Clock::now() + kDodgeFor;
    g_dodgeLast = Clock::now();
}

void padRead(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t port = getRegU32(ctx, 4);
    const uint32_t data = getRegU32(ctx, 6) & 0x1FFFFFFFu;
    g_padRead(rdram, ctx, runtime);
    uint32_t mode = 0u;
    if (port != 0u || data == 0u || data + 4u > PS2_RAM_SIZE || !read(rdram, kGameMode, mode))
        return;
    uint8_t *report = rdram + data;
    const bool r2 = (report[3] & kR2) == 0u;
    const Clock::time_point now = Clock::now();
    if (mode == kModeBattle && g_dodge.load(std::memory_order_relaxed))
    {
        if (r2 && !g_r2Held)
            g_r2Down = now;
        else if (!r2 && g_r2Held && now - g_r2Down < kTapWithin)
            startDodge(rdram);
        if (g_jumpReads > 0)
        {
            --g_jumpReads;
            report[3] &= static_cast<uint8_t>(~kCircle);
        }
    }
    else
    {
        g_jumpReads = 0;
    }
    g_r2Held = r2;
}

void addActMove(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t vec = getRegU32(ctx, 5) & 0x1FFFFFFFu;
    const Clock::time_point now = Clock::now();
    if (getRegU32(ctx, 4) == rg::smoothmove::leader() && now < g_dodgeUntil && vec != 0u &&
        vec + 12u <= PS2_RAM_SIZE)
    {
        const float seconds = std::min(std::chrono::duration<float>(now - g_dodgeLast).count(), 0.05f);
        g_dodgeLast = now;
        float move[3] = {};
        std::memcpy(move, rdram + vec, sizeof(move));
        move[0] += g_dodgeDir[0] * kDodgeSpeed * seconds;
        move[2] += g_dodgeDir[1] * kDodgeSpeed * seconds;
        std::memcpy(rdram + vec, move, sizeof(move));
    }
    g_addActMove(rdram, ctx, runtime);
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
    if (fresh)
    {
        setReturnS32(ctx, static_cast<int32_t>(getRegU32(ctx, 2) | kCancelBits));
    }
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (!rg::timing::hookFunction(runtime, kSetActDirect, &setActDirect, g_setActDirect) ||
        !rg::timing::hookFunction(runtime, kCancelMask, &cancelMask, g_cancelMask) ||
        !rg::timing::hookFunction(runtime, kScePadRead, &padRead, g_padRead) ||
        !rg::timing::hookFunction(runtime, kAddActMove, &addActMove, g_addActMove) ||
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

void setDodge(bool on)
{
    g_dodge.store(on, std::memory_order_relaxed);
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
