#include "battle_feel.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Stubs/Pad.h"
#include "game_call.h"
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

// The dodge (Dah 2026-12-05: Circle is Jump, so R1 + a direction): in battle (game mode
// 7, at 0x4B51A0), R1 (guard) held with the stick pushed out, or R1 pressed with the
// stick already out, steps the leader that way with the game's own battle step. The
// locomotion has the step built in, never used by the player's controls: with STEP
// (0x80000000) in the character's move word and one of the stick's ways against the
// character (MOVE_CHR_L 0x80, _R 0x100, _F 0x200, _B 0x400), CharaSelectLocoState
// (0x21E190) faces the point at +0x470 (the locked enemy) and picks loco states 10-13,
// the motions "1ステ前/後/左/右" ("2..." with the second weapon set), each moving 60 cm.
// PlayerControlUpdate hands the word to CharaSetFlags (0x212470: a0 the character, a1
// the 64-bit word, stored at +0x568; the call returns to 0x1FD340); for the step's
// 0.3 s it gets STEP and the way, and R1's GUARD (bit 32) is taken out. Not locked on,
// the point to face is set out along the stick: the leader turns that way and steps out.
// The step is pushed further, up to 7 metres a second and easing off, along the way the
// motion itself moves (CharaAddActMove, 0x238740: a0 the character, a1 the vector), so
// push and animation always agree; if a side step goes against the stick, the two side
// ways are swapped from then on.
constexpr uint32_t kScePadRead = 0x0012B800u;
constexpr uint32_t kGameMode = 0x004B51A0u;
constexpr uint32_t kModeBattle = 7u;
constexpr uint8_t kR1 = 0x08u;
constexpr uint32_t kSetFlags = 0x00212470u;
constexpr uint32_t kSetFlagsFromControl = 0x001FD340u;
constexpr uint32_t kAddActMove = 0x00238740u;
constexpr uint32_t kPos = 0x70u;
constexpr uint32_t kMoveDir = 0x450u;
constexpr uint32_t kAim = 0x470u;
constexpr uint64_t kStep = 0x80000000ull;
constexpr uint64_t kLockOn = 0x40000000ull;
constexpr uint64_t kWays = 0x780ull;
constexpr uint64_t kMoving = 0x3ull;
constexpr uint64_t kMoveFast = 0x2ull;
constexpr uint64_t kGuard = 1ull << 32;
constexpr uint64_t kLeft = 0x80ull, kRight = 0x100ull, kFront = 0x200ull, kBack = 0x400ull;
constexpr float kDodgeSpeed = 700.0f; // centimetres a second at the start, easing to 0
constexpr float kDodgeSeconds = 0.3f;
constexpr float kDodgeEvery = 0.5f;   // seconds from one dodge to the next
constexpr float kStickOut = 0.6f, kStickIn = 0.35f;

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
PS2Runtime::RecompiledFunction g_setFlags = nullptr;
std::atomic<bool> g_dodge{true};
std::atomic<bool> g_hitStop{true};
bool g_r1Held = false;
bool g_stickWasIn = true;
bool g_dodgeAsked = false;      // from the pad, started at the next CharaSetFlags
Clock::time_point g_dodgeAskedAt{};
Clock::time_point g_dodgeStart{};
Clock::time_point g_dodgeUntil{};
Clock::time_point g_dodgeLast{};
Clock::time_point g_nextDodge{};
uint64_t g_dodgeWay = 0u;
float g_wanted[2] = {0.0f, 0.0f}; // the stick's way, in the world
float g_aim[2] = {0.0f, 0.0f};
bool g_checkedSide = false;
bool g_sidesSwapped = false;
bool g_lockedDodge = false;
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

bool dodging(Clock::time_point now)
{
    return now < g_dodgeUntil;
}

uint64_t sideWay(bool left)
{
    return (left != g_sidesSwapped) ? kLeft : kRight;
}

// Locked on, the step goes the stick's way around the enemy (the leader keeps facing it:
// a side step, a step back, a step in); not locked on, the leader turns to the stick and
// steps out that way.
void startDodge(const uint8_t *rdram, uint32_t leader, bool lockedOn, Clock::time_point now)
{
    float dir[3] = {}, pos[3] = {}, aim[3] = {};
    if (!read(rdram, leader + kMoveDir, dir) || !read(rdram, leader + kPos, pos))
        return;
    const float length = std::hypot(dir[0], dir[2]);
    if (length < 0.1f)
        return;
    const float x = dir[0] / length, z = dir[2] / length;
    g_wanted[0] = x;
    g_wanted[1] = z;
    g_dodgeWay = kFront;
    g_aim[0] = pos[0] + x * 500.0f;
    g_aim[1] = pos[2] + z * 500.0f;
    if (lockedOn && read(rdram, leader + kAim, aim))
    {
        const float fx0 = aim[0] - pos[0], fz0 = aim[2] - pos[2];
        const float facingLength = std::hypot(fx0, fz0);
        if (facingLength > 1.0f)
        {
            const float fx = fx0 / facingLength, fz = fz0 / facingLength;
            const float ahead = fx * x + fz * z;
            const float side = fx * z - fz * x;
            if (ahead > 0.7f)
                g_dodgeWay = kFront;
            else if (ahead < -0.7f)
                g_dodgeWay = kBack;
            else
                g_dodgeWay = sideWay(side > 0.0f);
        }
    }
    g_checkedSide = g_dodgeWay == kFront || g_dodgeWay == kBack;
    g_lockedDodge = lockedOn;
    g_dodgeStart = now;
    g_dodgeLast = now;
    g_dodgeUntil = now + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(kDodgeSeconds));
    g_nextDodge = now + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(kDodgeEvery));
}

// The leader's move word, as the player's controls leave it each frame.
void setFlags(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t chara = getRegU32(ctx, 4);
    if (getRegU32(ctx, 31) == kSetFlagsFromControl && chara != 0u && chara == rg::smoothmove::leader())
    {
        const Clock::time_point now = Clock::now();
        uint32_t mode = 0u;
        const bool battle = read(rdram, kGameMode, mode) && mode == kModeBattle;
        uint64_t word = static_cast<uint64_t>(_mm_cvtsi128_si64(ctx->r[5]));
        // Asked for: held until the leader may move (the last frame's allowed word,
        // +0x570, has the stick's movement in it), at most 0.4 s, so a dodge pressed
        // during a swing comes out as the swing lets go. R1's guard is kept off meanwhile.
        if (g_dodgeAsked)
        {
            uint64_t allowed = 0u;
            read(rdram, chara + 0x570u, allowed);
            if (!battle || dodging(now) || now - g_dodgeAskedAt > std::chrono::milliseconds(400))
                g_dodgeAsked = false;
            else if ((allowed & kMoving) != 0u)
            {
                startDodge(rdram, chara, (word & kLockOn) != 0u, now);
                g_dodgeAsked = false;
            }
            else
            {
                word &= ~kGuard;
                ctx->r[5] = _mm_set_epi64x(_mm_extract_epi64(ctx->r[5], 1), static_cast<int64_t>(word));
            }
        }
        if (!battle)
            g_dodgeUntil = {};
        if (dodging(now))
        {
            word &= ~(kGuard | kWays);
            word |= kStep | g_dodgeWay;
            if ((word & kMoving) == 0u)
                word |= kMoveFast;
            if (!g_lockedDodge)
            {
                const uint32_t aim = (chara + kAim) & 0x1FFFFFFFu;
                std::memcpy(rdram + aim, &g_aim[0], sizeof(float));
                std::memcpy(rdram + aim + 8u, &g_aim[1], sizeof(float));
            }
            ctx->r[5] = _mm_set_epi64x(_mm_extract_epi64(ctx->r[5], 1), static_cast<int64_t>(word));
        }
    }
    g_setFlags(rdram, ctx, runtime);
}

void padRead(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t port = getRegU32(ctx, 4);
    const uint32_t data = getRegU32(ctx, 6) & 0x1FFFFFFFu;
    g_padRead(rdram, ctx, runtime);
    uint32_t mode = 0u;
    if (port != 0u || data == 0u || data + 8u > PS2_RAM_SIZE || !read(rdram, kGameMode, mode))
        return;
    const uint8_t *report = rdram + data;
    // The report: byte 3 active-low (R1 0x08); bytes 6 and 7 the left stick (128 at rest).
    const bool r1 = (report[3] & kR1) == 0u;
    const float stick = std::hypot(float(int(report[6]) - 128), float(int(report[7]) - 128)) / 128.0f;
    const Clock::time_point now = Clock::now();
    if (mode == kModeBattle && g_dodge.load(std::memory_order_relaxed) && r1 && stick > kStickOut &&
        (!g_r1Held || g_stickWasIn) && now >= g_nextDodge && !dodging(now) && !g_dodgeAsked)
    {
        g_dodgeAsked = true;
        g_dodgeAskedAt = now;
    }
    g_r1Held = r1;
    g_stickWasIn = stick < kStickIn;
}

// The step's own movement, pushed further along its way.
void addActMove(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t vec = getRegU32(ctx, 5) & 0x1FFFFFFFu;
    const Clock::time_point now = Clock::now();
    if (getRegU32(ctx, 4) == rg::smoothmove::leader() && dodging(now) && vec != 0u && vec + 12u <= PS2_RAM_SIZE)
    {
        float move[3] = {};
        std::memcpy(move, rdram + vec, sizeof(move));
        const float length = std::hypot(move[0], move[2]);
        if (length > 0.01f)
        {
            const float x = move[0] / length, z = move[2] / length;
            // A side step going against the stick: the sides are the other way round.
            if (!g_checkedSide)
            {
                g_checkedSide = true;
                if (x * g_wanted[0] + z * g_wanted[1] < -0.3f)
                {
                    g_sidesSwapped = !g_sidesSwapped;
                    g_dodgeWay = g_dodgeWay == kLeft ? kRight : kLeft;
                    std::fprintf(stderr, "[dodge] side steps swapped\n");
                }
            }
            const float seconds = std::min(std::chrono::duration<float>(now - g_dodgeLast).count(), 0.05f);
            const float into = std::chrono::duration<float>(now - g_dodgeStart).count() / kDodgeSeconds;
            const float speed = kDodgeSpeed * std::max(0.0f, 1.0f - into);
            move[0] += x * speed * seconds;
            move[2] += z * speed * seconds;
            std::memcpy(rdram + vec, move, sizeof(move));
        }
        g_dodgeLast = now;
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
        !rg::timing::hookFunction(runtime, kGetTimeStep, &timeStep, g_timeStep) ||
        !rg::timing::hookFunction(runtime, kSetFlags, &setFlags, g_setFlags))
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
