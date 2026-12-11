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

// RG_FEEL_ORIGINAL=1 (test only): the game's own movement whatever the settings, to
// measure against (tools/feel).
bool original()
{
    static const bool on = std::getenv("RG_FEEL_ORIGINAL") != nullptr;
    return on;
}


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
    if (g_probe && getRegU32(ctx, 4) == g_leader)
    {
        char name[24] = {};
        const uint32_t at = getRegU32(ctx, 5) & 0x1FFFFFFFu;
        if (at != 0u && at + sizeof(name) < PS2_RAM_SIZE)
            std::memcpy(name, rdram + at, sizeof(name) - 1);
        std::fprintf(stderr, "[motion] ra %06X %s blend %.3f\n", ra, name, static_cast<double>(ctx->f[12]));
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
    static const auto start = std::chrono::steady_clock::now();
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    // One line, for tools/feel/feel_report.py: host time, the pad's buttons (active low)
    // and left stick, then the leader.
    std::fprintf(stderr,
                 "[move] t %.4f btn %02X%02X lx %u ly %u | %u stick %.2f %.2f yaw %.3f pos %.1f %.1f %.1f speed %.2f "
                 "motion %s %.1f\n",
                 t, pad[2], pad[3], pad[6], pad[7], frame, stick[0], stick[1], rot[1], pos[0], pos[1], pos[2], speed,
                 motion, motionFrame);
}

void jumpFrame(uint8_t *rdram);

void control(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_control(rdram, ctx, runtime);
    jumpFrame(rdram);
    if (g_probe)
    {
        probe(rdram);
    }
}

// CharaActLoco (a0 the character) picks standing, walking or running (+0xA34: 0, 1,
// 2) from the stick, but holds a change back until a timer at +0xAD4, counting game
// frames, reaches 3: a tenth of a second of the stick pushed before the leader moves
// at all, and a tenth of a second after it is let go before the leader starts to
// stop. That dead time, then a quick lurch to full speed, is the "abrupt" start and
// stop (measured, tools/feel). With snappier movement on, a start from standing goes
// through at once and a stop waits only a frame or two (so a keyboard's quick switch
// from one way to another, through nothing held, does not stop the leader); changes
// between walking and running keep the game's hold, so a stick near the line between
// them does not flicker.
constexpr uint32_t kLoco = 0x0021CC10u;
constexpr uint32_t kGait = 0xA34u;
constexpr uint32_t kGaitTimer = 0xAD4u;
constexpr float kGaitHold = 3.0f;
constexpr float kStopHold = 2.0f; // of the 3: about two frames at 60 fps are left
PS2Runtime::RecompiledFunction g_loco = nullptr;

void loco(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t chara = getRegU32(ctx, 4);
    int16_t gait = -1;
    float stick[2] = {}, timer = 0.0f;
    if (g_snappy.load(std::memory_order_relaxed) && chara != 0u && chara == g_leader &&
        read(rdram, chara + kGait, gait) && read(rdram, chara + kStick, stick) && read(rdram, chara + kGaitTimer, timer))
    {
        const bool pushed = stick[0] * stick[0] + stick[1] * stick[1] > 0.0001f;
        float wanted = timer;
        if (gait == 0 && pushed)
            wanted = kGaitHold;
        else if ((gait == 1 || gait == 2) && !pushed)
            wanted = std::max(timer, kStopHold);
        if (wanted != timer)
            std::memcpy(rdram + ((chara + kGaitTimer) & 0x1FFFFFFFu), &wanted, sizeof(wanted));
    }
    g_loco(rdram, ctx, runtime);
}

// The jump (measured, tools/feel): ジャ発's MOVE in mov.cfg lifts the character 55
// straight up at one speed over the first half of the motion (every party member the
// same), then it floats dead still at the top until the motion ends, then falls under
// a gravity about 0.4 of the real one: a stiff lift, a hang, a slow sink, near a
// second in the air. With snappier movement on, for the leader:
// - the lift eases out like a throw: fast off the ground, slowing to nothing at the
//   same height (so every ledge is still in reach), the top at kRiseEnd of the motion;
// - no float at the top: the fall starts there, while the motion still runs;
// - the fall pulls harder (the gravity's pull each frame taken kFallPull times).
// Measured: 0.77 s in the air instead of 0.97, rise and fall alike, a running jump's
// reach 95% of the game's (its take-off still stalls the run, as the game's does).
// CharaAddActMove (a0 the character, a1 the motion's own movement this frame, added
// to +0xB0) carries the lift; +0x84 is the speed up or down (per half frame).
constexpr uint32_t kAddActMove = 0x00238740u;
constexpr uint32_t kMotionTime = 0x3F8u; // and +0x3FC, the same
constexpr uint32_t kFallSpeed = 0x84u;
constexpr float kLiftHeight = 55.0f;
constexpr float kGravityStep = 0.2178f; // the game's pull on +0x84 a frame at 60 fps
constexpr float kFallPull = 2.0f;
constexpr float kRiseEnd = 0.9f; // the motion's time at the top (the game's lift ends at 0.531)
PS2Runtime::RecompiledFunction g_addActMove = nullptr;
std::atomic<bool> g_modernJump{true};
struct Jump
{
    bool on = false;       // in ジャ発, lift seen
    float given = 0.0f;    // the game's lift so far
    float eased = 0.0f;    // ours so far
    float lastTime = 0.0f; // the motion's time last frame
    bool falling = false;  // after our jump, till landing
    float lastFall = 0.0f;
    float lastGiven = 0.0f;
    float drop = 0.0f;     // our early fall's speed, as +0x84
    int hangFrames = 0;
    bool handed = false;
    float from = 0.0f;    // the motion's time as the lift began
    float fallen = 0.0f;  // our early fall so far
    bool ending = false;
} g_jump;

bool inJumpStart(const uint8_t *rdram, uint32_t chara)
{
    uint32_t name = 0u;
    if (!read(rdram, chara + kMotionName, name) || name == 0u || (name & 0x1FFFFFFFu) + 8u > PS2_RAM_SIZE)
        return false;
    static const uint8_t kJumpStart[] = {0x83, 0x57, 0x83, 0x83, 0x94, 0xAD, 0x00}; // ジャ発
    return std::memcmp(rdram + (name & 0x1FFFFFFFu), kJumpStart, sizeof(kJumpStart)) == 0;
}

float motionTime(const uint8_t *rdram, uint32_t chara)
{
    float time = 1.0f;
    read(rdram, chara + kMotionTime, time);
    return time;
}

void addActMove(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t chara = getRegU32(ctx, 4);
    const uint32_t at = getRegU32(ctx, 5) & 0x1FFFFFFFu;
    float move[3] = {};
    if (g_modernJump.load(std::memory_order_relaxed) && chara != 0u && chara == g_leader && read(rdram, at, move) &&
        inJumpStart(rdram, chara))
    {
        const float time = motionTime(rdram, chara);
        if (move[1] > 0.0f && (!g_jump.on || g_jump.handed))
        {
            g_jump = Jump{};
            g_jump.on = true;
            g_jump.from = time - 0.034f; // the lift starts a frame before
        }
        if (g_jump.on && !g_jump.handed && !g_jump.ending && g_jump.drop < 0.0f && time >= 1.0f)
        {
            // The motion's last frame: the game's fall starts from rest next, so keep
            // falling this frame too (the speed is handed on in jumpFrame).
            g_jump.drop -= kGravityStep * kFallPull;
            move[1] = g_jump.drop * 0.5f;
            std::memcpy(rdram + at + 4u, &move[1], sizeof(float));
            g_jump.ending = true;
        }
        else if (g_jump.on && !g_jump.handed && time < 1.0f && (move[1] > 0.0f || g_jump.given > 0.0f))
        {
            g_jump.given += std::max(move[1], 0.0f);
            const float u = std::clamp((time - g_jump.from) / (kRiseEnd - g_jump.from), 0.0f, 1.0f);
            float want = kLiftHeight * (1.0f - (1.0f - u) * (1.0f - u));
            if (u >= 1.0f)
            {
                // Over the top with the motion still holding the leader up: fall
                // now instead, as the real fall would; its speed is handed on below.
                g_jump.drop -= kGravityStep * kFallPull;
                g_jump.fallen -= g_jump.drop * 0.5f; // +0x84 moves half its value a frame
                want = kLiftHeight - g_jump.fallen;
                ++g_jump.hangFrames;
            }
            move[1] = want - g_jump.eased;
            g_jump.eased = want;
            std::memcpy(rdram + at + 4u, &move[1], sizeof(float));
        }
    }
    g_addActMove(rdram, ctx, runtime);
}

// Once a frame, after the leader's control: the fast float and the harder fall.
// (ジャ発 holds its last frame through the fall; the fall is +0x84 going negative.)
void jumpFrame(uint8_t *rdram)
{
    if (!g_modernJump.load(std::memory_order_relaxed) || g_leader == 0u)
        return;
    const uint32_t chara = g_leader & 0x1FFFFFFFu;
    float time = 0.0f, fall = 0.0f;
    read(rdram, chara + kMotionTime, time);
    read(rdram, chara + kFallSpeed, fall);
    if (g_jump.on && !inJumpStart(rdram, chara))
        g_jump.on = false;
    bool hung = false;
    if (g_jump.on)
    {
        const bool lifting = g_jump.given != g_jump.lastGiven;
        g_jump.lastGiven = g_jump.given;
        if (!g_jump.handed && g_jump.drop < 0.0f && fall < 0.0f)
        {
            // The motion ended and the game's fall began from rest: carry on at
            // our early fall's speed instead.
            fall = g_jump.drop + fall * kFallPull;
            std::memcpy(rdram + chara + kFallSpeed, &fall, sizeof(float));
            g_jump.handed = true;
            hung = true;
        }
        (void)lifting;
        if (g_probe)
            std::fprintf(stderr, "[jump] given %.2f hang %d drop %.3f time %.3f fall %.3f\n", static_cast<double>(g_jump.given), g_jump.hangFrames, static_cast<double>(g_jump.drop),
                         static_cast<double>(time), static_cast<double>(fall));
        g_jump.lastTime = time;
        g_jump.falling = true;
    }
    if (g_jump.falling)
    {
        const float pulled = fall - g_jump.lastFall;
        if (hung)
        {
        }
        else if (fall < 0.0f && pulled < 0.0f && pulled > -2.0f)
        {
            // The game took pulled off the speed this frame; take some more.
            fall += pulled * (kFallPull - 1.0f);
            std::memcpy(rdram + chara + kFallSpeed, &fall, sizeof(float));
        }
        else if (fall >= 0.0f && g_jump.lastFall < 0.0f)
        {
            g_jump.falling = false; // landed (or caught a ledge)
            g_jump.on = false;
        }
    }
    g_jump.lastFall = fall;
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_probe = std::getenv("RG_MOVE_PROBE") != nullptr;
    if (original())
    {
        g_snappy.store(false);
        g_smoothTurn.store(false);
        g_modernJump.store(false);
    }
    if (!rg::timing::hookFunction(runtime, kSetStickDir, &setStick, g_setStick) ||
        !rg::timing::hookFunction(runtime, kActionMgrFindById, &findById, g_findById) ||
        !rg::timing::hookFunction(runtime, kSetDir, &setDir, g_setDir) ||
        !rg::timing::hookFunction(runtime, kPlayMotion, &playMotion, g_playMotion) ||
        !rg::timing::hookFunction(runtime, kPlayerControlUpdate, &control, g_control) ||
        !rg::timing::hookFunction(runtime, kLoco, &loco, g_loco) ||
        !rg::timing::hookFunction(runtime, kAddActMove, &addActMove, g_addActMove))
    {
        std::fprintf(stderr, "[rg] smooth movement: hooks missing\n");
    }
}

uint32_t leader()
{
    return g_leader;
}

void setSnappy(bool on)
{
    g_snappy.store(on && !original(), std::memory_order_relaxed);
    g_modernJump.store(on && !original(), std::memory_order_relaxed);
}

void setSmoothTurning(bool on)
{
    g_smoothTurn.store(on && !original(), std::memory_order_relaxed);
}

} // namespace rg::smoothmove
