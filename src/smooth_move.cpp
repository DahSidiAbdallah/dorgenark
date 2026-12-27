#include "smooth_move.h"

#include "companion_talk.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

#include "Stubs/Pad.h"
#include "debug/input_script.h"
#include "attack_momentum_logic.h"
#include "lock_on.h"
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

// CharaPlayMotion (a0 the character, a2 the motion, f12 the blend's SPEED into it: the
// share of the cross-fade done each game frame, through ModelObjSetMotionBlendSpeed, 1
// at once). The locomotion state (CharaActLoco, 0x21CC10 to 0x21E190) starts running at
// 0.5, the battle's sidesteps at 0.25 and standing at 0.2 or less, so a strafe slides in
// the standing pose for a moment before the legs follow. With snappier movement on the
// slow ones are quickened, never to a pop. (Until 2026-12-11 this took the speed for a
// time and cut it to a quarter: every change of pose lagged, strafing by 22 frames.)
constexpr uint32_t kPlayMotion = 0x00212590u;
constexpr uint32_t kLocoFirst = 0x0021CC10u;
constexpr uint32_t kLocoLast = 0x0021E190u;
constexpr float kBlendFaster = 2.0f;
constexpr float kBlendMost = 0.5f;
PS2Runtime::RecompiledFunction g_playMotion = nullptr;
std::atomic<bool> g_snappy{true};

void playMotion(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    const uint32_t motion = rg::companiontalk::motion(getRegU32(ctx, 4), getRegU32(ctx, 6));
    if (motion != getRegU32(ctx, 6))
    {
        static const bool talkProbe = std::getenv("RG_TALK_AT") != nullptr;
        if (talkProbe)
            std::fprintf(stderr, "[talk] play %s from %06X flags %u\n",
                         reinterpret_cast<const char *>(rdram + (getRegU32(ctx, 6) & 0x1FFFFFFFu)), ra, getRegU32(ctx, 7));
        if (rg::companiontalk::motionHeld(rdram, getRegU32(ctx, 4)))
        {
            ctx->pc = ra;
            return;
        }
        ctx->r[6] = _mm_set_epi64x(0, motion);
    }
    if (g_snappy.load(std::memory_order_relaxed) && ra >= kLocoFirst && ra < kLocoLast && ctx->f[12] > 0.0f)
    {
        ctx->f[12] = std::max(ctx->f[12], std::min(ctx->f[12] * kBlendFaster, kBlendMost));
    }
    if (g_probe && getRegU32(ctx, 4) == g_leader)
    {
        char name[24] = {};
        const uint32_t at = getRegU32(ctx, 6) & 0x1FFFFFFFu;
        if (at != 0u && at + sizeof(name) < PS2_RAM_SIZE)
            std::memcpy(name, rdram + at, sizeof(name) - 1);
        // The action it plays for (+0xA0C, the act.cfg's name) too.
        char action[40] = {};
        uint32_t words = 0u;
        std::memcpy(&words, rdram + ((g_leader + 0xA0Cu) & 0x1FFFFFFFu), sizeof(words));
        words &= 0x1FFFFFFFu;
        if (words != 0u && words + sizeof(action) < PS2_RAM_SIZE)
            std::memcpy(action, rdram + words, sizeof(action) - 1);
        std::fprintf(stderr, "[motion] ra %06X %s blend %.3f action %s\n", ra, name, static_cast<double>(ctx->f[12]), action);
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
    uint32_t mode = 0u;
    int32_t locked = -1;
    read(rdram, 0x004B51A0u, mode);   // 6 exploring, 7 a battle
    read(rdram, 0x00482A4Cu, locked); // the locked enemy
    if (mode == 7u)
    {
        rg::debug::battleBegan();
        // RG_UNHURT=1: hits do not land on the leader, so every run measures the same thing.
        static const bool unhurt = std::getenv("RG_UNHURT") != nullptr;
        const float always = 1000.0f;
        if (unhurt)
            std::memcpy(const_cast<uint8_t *>(rdram) + (g_leader & 0x1FFFFFFFu) + 0xAE0u, &always, sizeof(always));
        // RG_LIFT_NEAR=1: while Guard is held and nothing is carried, an enemy (ids 0x80 to 0x9B) is
        // kept in front of the leader, to try lifting and throwing; the allies are kept far away.
        static const bool liftNear = std::getenv("RG_LIFT_NEAR") != nullptr;
        uint32_t doing = 0u, words = 0u; // the action's name: "#" and the kanji for holding
        read(rdram, g_leader + 0xA0Cu, words);
        read(rdram, words, doing);
        const bool guard = (ps2_stubs::getPadDebugSnapshot().ports[0][0].lastData[3] & 0x08u) == 0u;
        const bool place = liftNear && guard && (doing & 0xFFFFFFu) != 0x9D8E23u;
        // One enemy after another, a new one each time Guard is pressed: some are too heavy.
        static uint32_t turn = 0u, enemies = 1u;
        static bool wasGuard = false;
        turn += guard && !wasGuard ? 1u : 0u;
        wasGuard = guard;
        uint32_t nth = 0u;
        // The leader's place in the battle's list (node: before, next, then the character).
        uint32_t node = g_leader - 0x10u, before = 0u;
        for (int i = 0; liftNear && i < 64 && read(rdram, node, before) && before != 0u; ++i)
            node = before;
        for (int i = 0; liftNear && i < 64 && node != 0u; ++i)
        {
            int16_t id = -1;
            read(rdram, node + 0x10u + 0x424u, id);
            if (id >= 0x80 && id < 0x9C)
            {
                const float there[3] = {pos[0] + 22.0f * std::sin(rot[1]), pos[1], pos[2] + 22.0f * std::cos(rot[1])};
                if (place && nth++ == turn % enemies)
                    std::memcpy(const_cast<uint8_t *>(rdram) + ((node + 0x10u + kPos) & 0x1FFFFFFFu), there, sizeof(there));
            }
            else if (id >= 0 && id < 12 && node + 0x10u != g_leader)
            {
                const float away[3] = {pos[0] + 3000.0f, pos[1], pos[2] + 3000.0f};
                std::memcpy(const_cast<uint8_t *>(rdram) + ((node + 0x10u + kPos) & 0x1FFFFFFFu), away, sizeof(away));
            }
            if (!read(rdram, node + 4u, node))
                break;
        }
        enemies = nth != 0u ? nth : enemies;
    }
    const auto &pad = ps2_stubs::getPadDebugSnapshot().ports[0][0].lastData;
    static const auto start = std::chrono::steady_clock::now();
    const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    uint64_t asked = 0u;   // the commands this frame (CharaSetFlags)
    int16_t heldKind = -1; // what is carried: a target's kind, 2 an enemy, 8 a thing of the map
    read(rdram, g_leader + 0x568u, asked);
    read(rdram, g_leader + 0x9DCu, heldKind);
    // One line, for tools/feel/feel_report.py: host time, the pad's buttons (active low)
    // and left stick, then the leader.
    std::fprintf(stderr,
                 "[move] t %.4f btn %02X%02X lx %u ly %u | %u stick %.2f %.2f yaw %.3f pos %.1f %.1f %.1f speed %.2f "
                 "motion %s %.3f mode %u lock %d asked %llX held %d\n",
                 t, pad[2], pad[3], pad[6], pad[7], frame, stick[0], stick[1], rot[1], pos[0], pos[1], pos[2], speed,
                 motion, motionFrame, mode, locked, static_cast<unsigned long long>(asked), heldKind);
}

void jumpFrame(uint8_t *rdram);
void momentumFrame(uint8_t *rdram);

void control(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_control(rdram, ctx, runtime);
    momentumFrame(rdram);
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

// A blow struck on the run: the game stops the leader dead for it (STOP_XZ), which is what
// made attacking out of a sprint feel heavy. The run is carried into the swing instead and
// eases out (attack_momentum_logic.h), toward the locked target or the way they face, as
// part of the motion's own movement, so walls and enemies still stop it; the first swing is
// quicker by the same speed (attackRush), and the string's next blows step in a little while
// the stick is held.
momentum::logic::Carry g_blow;
float g_blowStep[2] = {}; // this frame's, taken once by addActMove
float g_blowSwing = 1.0f; // how much quicker this blow swings
momentum::logic::Way g_runWay, g_blowRunWay; // where the run went: the last frame's, and as the blow began
float g_runs[6] = {};     // the last frames' speeds, units a second
char g_blowName[24] = {};

// A blow on the ground with the first weapon: 攻撃 or 蹴り, not ジャ (the air) nor ため (a charge).
bool isBlow(const char *name)
{
    return (std::strstr(name, "\x8D\x55\x8C\x82") != nullptr || std::strstr(name, "\x8F\x52\x82\xE8") != nullptr) &&
           std::strstr(name, "\x83\x57\x83\x83") == nullptr && std::strstr(name, "\x82\xBD\x82\xDF") == nullptr &&
           name[0] == '1';
}

void momentumFrame(uint8_t *rdram)
{
    static float was[3] = {};
    static bool struck = false;
    static std::chrono::steady_clock::time_point last;
    const auto now = std::chrono::steady_clock::now();
    const float seconds = std::clamp(std::chrono::duration<float>(now - last).count(), 0.004f, 0.05f);
    last = now;
    float at[3] = {};
    uint32_t mode = 0u, name = 0u;
    g_blowStep[0] = g_blowStep[1] = 0.0f;
    if (g_leader == 0u || !read(rdram, g_leader + kPos, at))
    {
        return;
    }
    const float moved = std::hypot(at[0] - was[0], at[2] - was[2]), ran = moved / seconds;
    const momentum::logic::Way went = moved > 0.05f ? momentum::logic::Way{(at[0] - was[0]) / moved, (at[2] - was[2]) / moved}
                                                    : momentum::logic::Way{};
    std::memcpy(was, at, sizeof(was));
    char motion[24] = {};
    if (!g_snappy.load(std::memory_order_relaxed) || !read(rdram, 0x004B51A0u, mode) || mode != 7u ||
        !read(rdram, g_leader + kMotionName, name) || !read(rdram, name, motion))
    {
        g_blow = momentum::logic::Carry{};
        g_blowSwing = 1.0f;
        struck = false;
        return;
    }
    motion[sizeof(motion) - 1u] = '\0';
    if (!isBlow(motion))
    {
        struck = false;
        g_blow = momentum::logic::Carry{};
        g_blowSwing = 1.0f;
        std::memmove(g_runs, g_runs + 1, sizeof(g_runs) - sizeof(float));
        g_runs[std::size(g_runs) - 1u] = ran < 600.0f ? ran : 0.0f; // not a warp
        if (ran >= momentum::logic::kLeastRun && ran < 600.0f)
            g_runWay = went;
        return;
    }
    if (!struck || std::strcmp(motion, g_blowName) != 0)
    {
        float stick[2] = {};
        read(rdram, g_leader + kStick, stick);
        const float running = *std::max_element(std::begin(g_runs), std::end(g_runs));
        momentum::logic::begin(g_blow, running, !struck, std::hypot(stick[0], stick[1]) > 0.5f);
        g_blowSwing = struck ? 1.0f : momentum::logic::swing(running);
        g_blowRunWay = struck ? momentum::logic::Way{} : g_runWay;
        if (g_probe)
        {
            std::fprintf(stderr, "[blow] %s at %.0f a second, carry %.0f, swing %.2f\n", struck ? "next" : "first",
                         static_cast<double>(running), static_cast<double>(g_blow.speed), static_cast<double>(g_blowSwing));
        }
        struck = true;
        std::memcpy(g_blowName, motion, sizeof(g_blowName));
        std::fill(std::begin(g_runs), std::end(g_runs), 0.0f);
    }
    float dir[2] = {}, aim[3] = {}, gap = -1.0f;
    read(rdram, g_leader + 0x440u, dir[0]);
    read(rdram, g_leader + 0x448u, dir[1]);
    if (rg::lockon::reticle(aim))
    {
        const float dx = aim[0] - at[0], dz = aim[2] - at[2];
        const float apart = std::hypot(dx, dz);
        // Only ahead: a blow the player turns away from the target goes their way.
        if (apart > 1.0f && dx * dir[0] + dz * dir[1] > 0.5f * apart)
        {
            gap = apart;
            dir[0] = dx / apart;
            dir[1] = dz / apart;
        }
    }
    const momentum::logic::Way to =
        momentum::logic::turned(g_blowRunWay, {dir[0], dir[1]}, g_blow.age / momentum::logic::kCarrySeconds);
    const float way = momentum::logic::step(g_blow, seconds, gap);
    g_blowStep[0] = to.x * way;
    g_blowStep[1] = to.z * way;
    if (g_probe && way > 0.0f)
        std::fprintf(stderr, "[blow] step %.2f in %.4f s\n", static_cast<double>(way), static_cast<double>(seconds));
}

void addActMove(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t chara = getRegU32(ctx, 4);
    const uint32_t at = getRegU32(ctx, 5) & 0x1FFFFFFFu;
    float move[3] = {};
    if ((g_blowStep[0] != 0.0f || g_blowStep[1] != 0.0f) && chara != 0u && chara == g_leader && read(rdram, at, move))
    {
        move[0] += g_blowStep[0];
        move[2] += g_blowStep[1];
        std::memcpy(rdram + at, move, sizeof(move));
        g_blowStep[0] = g_blowStep[1] = 0.0f;
    }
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

// CharaSetVelocity (a0 the character, f12 f13 f14): as a jump begins CharaActMoveMotion
// stops the character dead, then gives a run's speed back if the stick counts as held by
// then. With snappier movement on and the stick held, the leader keeps the speed it had.
// (The spot the jump stuck to for 3 frames is common.cfg's: combo_routes.cpp.)
constexpr uint32_t kSetVelocity = 0x00238770u;
constexpr uint32_t kJumpStopReturn = 0x0021B3E0u;
PS2Runtime::RecompiledFunction g_setVelocity = nullptr;
// The take-off's speed, held for the first frames of the jump: the game then sets the
// run's own, and a sprint (faster) dipped by a third before it built up again.
constexpr int kCarryFrames = 10;
float g_carry[2] = {};
int g_carryFrames = 0;
float g_lastStep = 0.0f; // how far the leader went across the ground in the last frame

void setVelocity(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t chara = getRegU32(ctx, 4);
    if (getRegU32(ctx, 31) == kJumpStopReturn && chara != 0u && chara == g_leader &&
        g_modernJump.load(std::memory_order_relaxed))
    {
        float speed[3] = {}, stick[2] = {};
        read(rdram, chara + 0x80u, speed);
        read(rdram, chara + kStick, stick);
        if (g_probe)
            std::fprintf(stderr, "[takeoff] speed %.2f %.2f stick %.2f %.2f\n", static_cast<double>(speed[0]),
                         static_cast<double>(speed[2]), static_cast<double>(stick[0]), static_cast<double>(stick[1]));
        if (stick[0] * stick[0] + stick[1] * stick[1] > 0.25f)
        {
            // At least the pace really run: a sprint's is more than +0x80 says. The game's
            // speeds are a 30th of a second's, a step here a 60th's.
            const float kept = std::hypot(speed[0], speed[2]);
            const float share = kept > 0.1f ? std::clamp(g_lastStep * 2.0f / kept, 1.0f, 1.6f) : 1.0f;
            ctx->f[12] = speed[0] * share;
            ctx->f[14] = speed[2] * share;
            g_carry[0] = ctx->f[12];
            g_carry[1] = ctx->f[14];
            g_carryFrames = kCarryFrames;
        }
    }
    g_setVelocity(rdram, ctx, runtime);
}

// Once a frame, after the leader's control: the fast float and the harder fall.
// (ジャ発 holds its last frame through the fall; the fall is +0x84 going negative.)
void jumpFrame(uint8_t *rdram)
{
    {
        static float was[3] = {};
        float at[3] = {};
        if (g_leader != 0u && read(rdram, g_leader + kPos, at))
        {
            g_lastStep = std::hypot(at[0] - was[0], at[2] - was[2]);
            std::memcpy(was, at, sizeof(was));
        }
    }
    if (g_carryFrames > 0 && g_leader != 0u)
    {
        --g_carryFrames;
        const uint32_t at = (g_leader & 0x1FFFFFFFu) + 0x80u;
        float stick[2] = {}, speed[3] = {};
        read(rdram, g_leader + kStick, stick);
        read(rdram, g_leader + 0x80u, speed);
        const float now = std::hypot(speed[0], speed[2]), kept = std::hypot(g_carry[0], g_carry[1]);
        if (g_probe)
            std::fprintf(stderr, "[carry] %.2f of %.2f\n", static_cast<double>(now), static_cast<double>(kept));
        if (std::hypot(stick[0], stick[1]) < 0.5f)
            g_carryFrames = 0;
        else if (now > 0.1f && now < kept) // a wall's stop stays a stop
        {
            speed[0] *= kept / now;
            speed[2] *= kept / now;
            std::memcpy(rdram + at, speed, sizeof(speed));
        }
    }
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
        !rg::timing::hookFunction(runtime, kAddActMove, &addActMove, g_addActMove) ||
        !rg::timing::hookFunction(runtime, kSetVelocity, &setVelocity, g_setVelocity))
    {
        std::fprintf(stderr, "[rg] smooth movement: hooks missing\n");
    }
}

float attackRush()
{
    return g_blowSwing;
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
