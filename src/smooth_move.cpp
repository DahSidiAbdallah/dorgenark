#include "smooth_move.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Stubs/Pad.h"
#include "ps2_runtime.h"
#include "scene_timing.h"

// Smoother movement for the party's leader while exploring (see smooth_move.h).
namespace rg::smoothmove
{
namespace
{

constexpr uint32_t kPlayerControlUpdate = 0x001FC4A0u;
constexpr uint32_t kSetStickDir = 0x00213AB0u; // CharaSetStickDirXYZMaybe: a0 chara, f12/f13/f14 the stick
constexpr uint32_t kActionMgrFindById = 0x00233B50u; // v0 the character with that id
constexpr uint32_t kLeaderFoundReturn = 0x001FC538u;    // PlayerControlUpdate's own call
// CharaSetDirNormalizedMaybe (a0 chara, a1 the direction, a vector): the way the
// leader is to face and go, at +0x440. PlayerControlUpdate's call with the stick's
// direction turned by the camera returns to 0x1FCA98.
constexpr uint32_t kSetDir = 0x00213B30u;
constexpr uint32_t kStickDirReturn = 0x001FCA98u;
constexpr uint32_t kDir = 0x440u;
constexpr uint32_t kPlayerControlFirst = 0x001FC4A0u;
constexpr uint32_t kPlayerControlLast = 0x001FD3F0u;
// The character: its Srt at +0x50 (rotation +0x60, position +0x70), the stick's
// direction +0x430, the speed scale +0x414, the motion's name +0x404, frame +0x3FC.
constexpr uint32_t kRot = 0x60u;
constexpr uint32_t kPos = 0x70u;
constexpr uint32_t kStick = 0x430u;
constexpr uint32_t kSpeedScale = 0x414u;
constexpr uint32_t kMotionName = 0x404u;
constexpr uint32_t kMotionFrame = 0x3FCu;

PS2Runtime::RecompiledFunction g_control = nullptr;
PS2Runtime::RecompiledFunction g_setStick = nullptr;
PS2Runtime::RecompiledFunction g_findById = nullptr;
PS2Runtime::RecompiledFunction g_setDir = nullptr;
std::atomic<bool> g_smoothTurn{true};
uint32_t g_leader = 0u;
bool g_probe = false;
// The stick's way in the world, as PlayerControlUpdate last turned it by the camera,
// and the control run it was seen in.
float g_stickWorld[2] = {0.0f, 0.0f};
uint32_t g_stickFrame = 0u;
uint32_t g_controlRuns = 0u;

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

void setStick(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    if (ra >= kPlayerControlFirst && ra < kPlayerControlLast)
    {
        g_leader = getRegU32(ctx, 4);
    }
    g_setStick(rdram, ctx, runtime);
}

void findById(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    g_findById(rdram, ctx, runtime);
    if (ra == kLeaderFoundReturn)
    {
        g_leader = getRegU32(ctx, 2);
    }
}

// The game turns the leader to the stick's direction at once (or with a quick turn
// motion for a big change), so a stick swung round snaps the character round. Here
// the direction asked for swings from the one the leader faces toward the stick's,
// most of the way in about a tenth of a second and never slower than a turn a
// second, so the character arcs round instead; a small change is taken at once.
void setDir(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    using Clock = std::chrono::steady_clock;
    static Clock::time_point last{};
    const Clock::time_point now = Clock::now();
    const float seconds = std::clamp(std::chrono::duration<float>(now - last).count(), 0.001f, 0.1f);
    last = now;
    const uint32_t chara = getRegU32(ctx, 4);
    const uint32_t wanted = getRegU32(ctx, 5) & 0x1FFFFFFFu;
    float target[3] = {}, facing[3] = {};
    if (getRegU32(ctx, 31) == kStickDirReturn && read(rdram, wanted, target))
    {
        g_stickWorld[0] = target[0];
        g_stickWorld[1] = target[2];
        g_stickFrame = g_controlRuns;
    }
    if (g_smoothTurn.load(std::memory_order_relaxed) && getRegU32(ctx, 31) == kStickDirReturn &&
        read(rdram, wanted, target) && read(rdram, chara + kDir, facing))
    {
        const float to = std::atan2(target[0], target[2]);
        const float from = std::atan2(facing[0], facing[2]);
        constexpr float kPi = 3.14159265f;
        float delta = to - from;
        while (delta > kPi)
            delta -= 2.0f * kPi;
        while (delta < -kPi)
            delta += 2.0f * kPi;
        const float flat = std::sqrt(target[0] * target[0] + target[2] * target[2]);
        const float facingFlat = std::sqrt(facing[0] * facing[0] + facing[2] * facing[2]);
        constexpr float kSnap = 0.15f;        // radians: smaller changes at once
        constexpr float kTimeConstant = 0.05f; // seconds
        constexpr float kMinRate = 2.0f * kPi; // radians a second
        if (flat > 0.001f && facingFlat > 0.001f && std::fabs(delta) > kSnap)
        {
            float step = delta * (1.0f - std::exp(-seconds / kTimeConstant));
            const float least = std::min(std::fabs(delta), kMinRate * seconds);
            if (std::fabs(step) < least)
                step = std::copysign(least, delta);
            const float yaw = from + step;
            const float turned[3] = {std::sin(yaw) * flat, target[1], std::cos(yaw) * flat};
            std::memcpy(rdram + wanted, turned, sizeof(turned));
        }
    }
    g_setDir(rdram, ctx, runtime);
}

// CharaPlayMotion (a0 the character, f12 the blend into the new motion): the
// locomotion state (CharaActLoco, 0x21CC10 to 0x21E190) starts standing, walking and
// running with a 0.5 blend (1.0 for some), a long cross-fade that makes starting,
// stopping and changing pace feel floaty: the run's own movement fades in and out over
// the blend, so the character eases off and slides. With snappier movement on, those
// blends are cut to a quarter (Dah 2026-12-05: start and stop more instant, not
// slower), exploring and in battle alike.
constexpr uint32_t kPlayMotion = 0x00212590u;
constexpr uint32_t kLocoFirst = 0x0021CC10u;
constexpr uint32_t kLocoLast = 0x0021E190u;
constexpr float kBlendShare = 0.25f;
PS2Runtime::RecompiledFunction g_playMotion = nullptr;
std::atomic<bool> g_snappy{true};

void playMotion(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    if (g_snappy.load(std::memory_order_relaxed) && ra >= kLocoFirst && ra < kLocoLast && ctx->f[12] > 0.0f)
    {
        ctx->f[12] *= kBlendShare;
    }
    g_playMotion(rdram, ctx, runtime);
}

// RG_MOVE_PROBE=1 (test only): a line a frame with the leader's stick, facing,
// position, speed scale and motion.
void probe(const uint8_t *rdram)
{
    static uint32_t frame = 0u;
    ++frame;
    if (g_leader == 0u)
    {
        if (frame % 30u == 1u)
            std::fprintf(stderr, "[move] %u control runs, no leader yet\n", frame);
        return;
    }
    float rot[3] = {}, pos[3] = {}, stick[3] = {}, speed = 0.0f, motionFrame = 0.0f;
    uint32_t name = 0u;
    read(rdram, g_leader + kRot, rot);
    read(rdram, g_leader + kPos, pos);
    read(rdram, g_leader + kStick, stick);
    read(rdram, g_leader + kSpeedScale, speed);
    read(rdram, g_leader + kMotionName, name);
    read(rdram, g_leader + kMotionFrame, motionFrame);
    char motion[24] = {};
    if (name != 0u && (name & 0x1FFFFFFFu) + sizeof(motion) < PS2_RAM_SIZE)
    {
        std::memcpy(motion, rdram + (name & 0x1FFFFFFFu), sizeof(motion) - 1);
    }
    const auto &pad = ps2_stubs::getPadDebugSnapshot().ports[0][0].lastData;
    std::fprintf(stderr, "[move] pad %02X %02X ", pad[6], pad[7]);
    std::fprintf(stderr, "[move] %u stick %.2f %.2f yaw %.3f pos %.1f %.1f %.1f speed %.2f motion %s %.1f\n", frame,
                 stick[0], stick[2], rot[1], pos[0], pos[1], pos[2], speed, motion, motionFrame);
}

void control(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    ++g_controlRuns;
    g_control(rdram, ctx, runtime);
    if (g_probe)
    {
        probe(rdram);
    }
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_probe = std::getenv("RG_MOVE_PROBE") != nullptr;
    if (!rg::timing::hookFunction(runtime, kSetStickDir, &setStick, g_setStick) ||
        !rg::timing::hookFunction(runtime, kActionMgrFindById, &findById, g_findById) ||
        !rg::timing::hookFunction(runtime, kSetDir, &setDir, g_setDir) ||
        !rg::timing::hookFunction(runtime, kPlayMotion, &playMotion, g_playMotion) ||
        !rg::timing::hookFunction(runtime, kPlayerControlUpdate, &control, g_control))
    {
        std::fprintf(stderr, "[rg] smooth movement: hooks missing\n");
    }
}

bool stickWorld(float out[2])
{
    out[0] = g_stickWorld[0];
    out[1] = g_stickWorld[1];
    return g_stickFrame == g_controlRuns && g_controlRuns != 0u;
}

uint32_t leader()
{
    return g_leader;
}

void setSnappy(bool on)
{
    g_snappy.store(on, std::memory_order_relaxed);
}

void setSmoothTurning(bool on)
{
    g_smoothTurn.store(on, std::memory_order_relaxed);
}

} // namespace rg::smoothmove
