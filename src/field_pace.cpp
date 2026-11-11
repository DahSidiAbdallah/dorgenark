#include "field_pace.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ps2_runtime.h"
#include "return_hook.h"
#include "scene_timing.h"

namespace rg::fieldpace
{
namespace
{

constexpr uint32_t kStickX = 0x00183AF0u;
constexpr uint32_t kStickY = 0x00183A50u;
constexpr uint32_t kPlayerStickXReturn = 0x001FC85Cu;
constexpr uint32_t kPlayerStickYReturn = 0x001FC868u;
constexpr uint32_t kInBattle = 0x004821B8u;
// Pad 1's buttons this frame (L2 0x1).
constexpr uint32_t kPad1Buttons = 0x004B2574u;
constexpr uint32_t kButtonL2 = 0x1u;
// How far a walk tilts the stick, of a full push: below where the game runs.
// The X read's return keeps it in f21.
constexpr float kWalkTilt = 0.35f;
// R2 (0x2) sprints: CharaSetSpeedScale (0x238230, f12 to the character's +0x414) as
// PlayerControlUpdate sets the leader's each frame, from either of its two calls,
// times the sprint's boost. The boost comes and goes over a moment, as a body speeds
// up and slows down, never at once.
constexpr uint32_t kButtonR2 = 0x2u;
constexpr uint32_t kSetSpeedScale = 0x00238230u;
constexpr uint32_t kFromPlayerControlA = 0x001FCD7Cu;
constexpr uint32_t kFromPlayerControlB = 0x001FCD90u;
constexpr float kSprintBoost = 1.8f;
// The character's clock (CharaGetEffectiveSpeedScale, 0x213DD0, which SceneObjsStep
// steps it by) is the same speed scale: its legs would whirl as if fast-forwarded. While
// sprinting it gets this much of the boost instead, so strides lengthen more than they
// quicken, as a sprinter's do.
constexpr uint32_t kEffectiveSpeedScale = 0x00213DD0u;
constexpr float kStrideBoost = 1.35f;
// A sprinter leans into the run: the character's pitch (+0x60; +0x64 its facing, +0x68
// its roll), which the game leaves at 0 for the party, tipped forward with the sprint.
constexpr uint32_t kCharaPitch = 0x60u;
constexpr float kSprintLean = 0.26f;
constexpr float kSpeedUpSeconds = 0.45f;
constexpr float kSlowDownSeconds = 0.3f;
// How far the stick is pushed for a sprint: a run.
constexpr float kSprintTilt = 0.6f;

PS2Runtime::RecompiledFunction g_stickX = nullptr;
PS2Runtime::RecompiledFunction g_stickY = nullptr;
PS2Runtime::RecompiledFunction g_setSpeedScale = nullptr;
PS2Runtime::RecompiledFunction g_effectiveSpeedScale = nullptr;
uint32_t g_leader = 0u;
float g_strideBoost = kStrideBoost;
float g_lean = kSprintLean;
// Whose pitch is ours to put back, and what it was.
uint32_t g_leaned = 0u;
std::atomic<bool> g_sprintOn{true};
float g_sprintBoost = kSprintBoost;
// The game thread's: whether R2 asks for a sprint and the stick runs, and how far
// into the sprint the leader is (0 to 1).
bool g_sprintWanted = false;
bool g_running = false;
float g_sprint = 0.0f;
std::chrono::steady_clock::time_point g_sprintClock{};

std::atomic<bool> g_walkToggles{false};

// The game thread's alone: the buttons last frame, whether walking is
// toggled on, and whether this frame is in the field and walks.
uint32_t g_lastButtons = 0u;
bool g_walkLatched = false;
bool g_field = false;
bool g_walking = false;

template <typename T>
bool readGuest(const uint8_t *rdram, uint32_t address, T &out)
{
    address &= 0x1FFFFFFFu;
    if (address == 0u || address + sizeof(T) > PS2_RAM_SIZE)
    {
        return false;
    }
    std::memcpy(&out, rdram + address, sizeof(T));
    return true;
}

// Once a frame, as the player's stick is read: what L2 asks for.
void readButtons(const uint8_t *rdram)
{
    uint32_t buttons = 0u;
    uint8_t battle = 0u;
    readGuest(rdram, kPad1Buttons, buttons);
    readGuest(rdram, kInBattle, battle);
    const uint32_t pressed = buttons & ~g_lastButtons;
    g_lastButtons = buttons;
    const bool toggles = g_walkToggles.load(std::memory_order_relaxed);
    g_walkLatched = toggles && (g_walkLatched != ((pressed & kButtonL2) != 0u));
    g_field = battle == 0u;
    g_walking = g_field && (toggles ? g_walkLatched : (buttons & kButtonL2) != 0u);
    // In battle too: R2 is free there (2026-11-07).
    g_sprintWanted = !g_walking && (buttons & kButtonR2) != 0u && g_sprintOn.load(std::memory_order_relaxed);
}

float eased(float share)
{
    return share * share * (3.0f - 2.0f * share);
}

// The leader's clock while sprinting: the stride's boost, not the speed's.
void effectiveSpeedScale(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const bool leader = g_sprint > 0.0f && getRegU32(ctx, 4) == g_leader && g_leader != 0u;
    if (!leader)
    {
        g_effectiveSpeedScale(rdram, ctx, runtime);
        return;
    }
    rg::hooks::callThen(
        g_effectiveSpeedScale, rdram, ctx, runtime,
        [](uint8_t *, R5900Context *c, PS2Runtime *, uint32_t) {
            const float share = eased(g_sprint);
            const float speed = 1.0f + (g_sprintBoost - 1.0f) * share;
            const float stride = 1.0f + (g_strideBoost - 1.0f) * share;
            c->f[0] *= stride / speed;
        },
        0u);
}

// Lock-on faces its target: in battle, with a target locked (TargetMngGetTargetId's word,
// 0x482A4C, -1 for none) and the stick let go, the leader turns to it, at kFaceRate, where
// the game left them facing wherever they last ran. Running is left alone: the game has no
// sidestep to show. The target's character is whatever ActionMgrFindById (0x233B50, a1 the
// id) last answered for that id. A turn is CharaSetYaw's stores: the yaw at +0x64 and
// +0x14, its direction at +0x440 and +0x450. RG_LOCK_FACE=0 for the game's.
constexpr uint32_t kFindById = 0x00233B50u;
constexpr uint32_t kLockedTarget = 0x00482A4Cu;
constexpr uint32_t kCharaYaw = 0x64u, kCharaBaseYaw = 0x14u, kCharaDirA = 0x440u, kCharaDirB = 0x450u;
constexpr uint32_t kCharaPosX = 0x70u, kCharaPosZ = 0x78u;
constexpr float kFaceRate = 9.0f;
PS2Runtime::RecompiledFunction g_findById = nullptr;
uint32_t g_target = 0u;
int32_t g_targetId = -1;
bool g_lockFace = true;

void afterFind(uint8_t *, R5900Context *ctx, PS2Runtime *, uint32_t id)
{
    g_target = getRegU32(ctx, 2) & 0x1FFFFFFFu;
    g_targetId = static_cast<int32_t>(id);
}

void findById(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    int32_t locked = -1;
    readGuest(rdram, kLockedTarget, locked);
    if (locked < 0 || static_cast<int32_t>(getRegU32(ctx, 5)) != locked || !g_lockFace)
    {
        g_findById(rdram, ctx, runtime);
        return;
    }
    rg::hooks::callThen(g_findById, rdram, ctx, runtime, &afterFind, static_cast<uint32_t>(locked));
}

void faceTarget(uint8_t *rdram, uint32_t chara, float seconds)
{
    int32_t locked = -1;
    readGuest(rdram, kLockedTarget, locked);
    chara &= 0x1FFFFFFFu;
    if (!g_lockFace || g_field || g_running || locked < 0 || locked != g_targetId || g_target == 0u ||
        g_target == chara || chara == 0u || chara + 0x460u > PS2_RAM_SIZE || g_target + 0x80u > PS2_RAM_SIZE)
    {
        return;
    }
    float x = 0.0f, z = 0.0f, tx = 0.0f, tz = 0.0f, yaw = 0.0f;
    readGuest(rdram, chara + kCharaPosX, x);
    readGuest(rdram, chara + kCharaPosZ, z);
    readGuest(rdram, g_target + kCharaPosX, tx);
    readGuest(rdram, g_target + kCharaPosZ, tz);
    readGuest(rdram, chara + kCharaYaw, yaw);
    const float dx = tx - x, dz = tz - z;
    if (!std::isfinite(dx) || !std::isfinite(dz) || !std::isfinite(yaw) || std::hypot(dx, dz) < 1.0f)
    {
        return;
    }
    const float pi = 3.14159265f;
    float turn = std::atan2(dx, dz) - yaw;
    while (turn > pi)
    {
        turn -= 2.0f * pi;
    }
    while (turn < -pi)
    {
        turn += 2.0f * pi;
    }
    static const bool log = std::getenv("RG_LOCK_LOG") != nullptr;
    if (log)
    {
        static int count = 0;
        if (++count % 60 == 1)
        {
            std::fprintf(stderr, "[lock] target %d, turn %.2f\n", locked, turn);
        }
    }
    const float step = kFaceRate * seconds;
    yaw += std::clamp(turn, -step, step);
    const float dir[4] = {std::sin(yaw), 0.0f, std::cos(yaw), 0.0f};
    std::memcpy(rdram + chara + kCharaYaw, &yaw, sizeof(yaw));
    std::memcpy(rdram + chara + kCharaBaseYaw, &yaw, sizeof(yaw));
    std::memcpy(rdram + chara + kCharaDirA, dir, sizeof(dir));
    std::memcpy(rdram + chara + kCharaDirB, dir, sizeof(dir));
}

// The leader's speed, as the game sets it, times the sprint's share of its boost.
void setSpeedScale(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t from = getRegU32(ctx, 31);
    if (from == kFromPlayerControlA || from == kFromPlayerControlB)
    {
        g_leader = getRegU32(ctx, 4);
        const auto now = std::chrono::steady_clock::now();
        float seconds = std::chrono::duration<float>(now - g_sprintClock).count();
        g_sprintClock = now;
        seconds = std::clamp(seconds, 0.0f, 0.1f);
        faceTarget(rdram, getRegU32(ctx, 4), seconds);
        const bool sprinting = g_sprintWanted && g_running;
        g_sprint = sprinting ? std::min(1.0f, g_sprint + seconds / kSpeedUpSeconds)
                             : std::max(0.0f, g_sprint - seconds / kSlowDownSeconds);
        static const bool log = std::getenv("RG_SPRINT_LOG") != nullptr;
        if (log)
        {
            static auto lastLog = now;
            if (now - lastLog >= std::chrono::milliseconds(500))
            {
                lastLog = now;
                float x = 0.0f, z = 0.0f;
                const uint32_t chara = getRegU32(ctx, 4);
                readGuest(rdram, chara + 0x70u, x);
                readGuest(rdram, chara + 0x78u, z);
                std::printf("[sprint] at %.1f %.1f, speed %.3f, sprint %.2f\n", x, z, ctx->f[12], g_sprint);

            }
        }
        const uint32_t chara = getRegU32(ctx, 4);
        if (g_leaned != 0u && g_leaned != chara)
        {
            const float level = 0.0f;
            std::memcpy(rdram + ((g_leaned + kCharaPitch) & 0x1FFFFFFFu), &level, sizeof(level));
            g_leaned = 0u;
        }
        if (g_sprint > 0.0f || g_leaned != 0u)
        {
            const float pitch = g_lean * eased(g_sprint);
            std::memcpy(rdram + ((chara + kCharaPitch) & 0x1FFFFFFFu), &pitch, sizeof(pitch));
            g_leaned = g_sprint > 0.0f ? chara : 0u;
        }
        if (g_sprint > 0.0f)
        {
            ctx->f[12] *= 1.0f + (g_sprintBoost - 1.0f) * eased(g_sprint);
        }
    }
    g_setSpeedScale(rdram, ctx, runtime);
}

void stickX(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const bool player = getRegU32(ctx, 31) == kPlayerStickXReturn;
    if (player)
    {
        readButtons(rdram);
    }
    g_stickX(rdram, ctx, runtime);
}

void stickY(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const bool player = getRegU32(ctx, 31) == kPlayerStickYReturn;
    g_stickY(rdram, ctx, runtime);
    // The X its caller keeps in f21 (0x1FC85C), and this Y: in the field the
    // stick's tilt becomes a walk's or at least a full push, its direction kept.
    const float x = ctx->f[21], y = ctx->f[0];
    const float length = std::sqrt(x * x + y * y);
    if (player)
    {
        g_running = length >= kSprintTilt;
    }
    if (player && g_field && length > 0.001f)
    {
        const float scale = (g_walking ? kWalkTilt : std::max(length, 1.0f)) / length;
        ctx->f[21] = x * scale;
        ctx->f[0] = y * scale;
    }
}

void setFrom(const char *name, void (*set)(int))
{
    if (const char *value = std::getenv(name))
    {
        set(std::atoi(value));
    }
}

} // namespace

void install(PS2Runtime &runtime)
{
    setFrom("RG_WALK_TOGGLES", [](int on) { setWalkToggles(on != 0); });
    if (const char *lean = std::getenv("RG_SPRINT_LEAN"))
    {
        g_lean = std::clamp(static_cast<float>(std::atof(lean)), -0.6f, 0.6f);
    }
    if (const char *stride = std::getenv("RG_SPRINT_STRIDE"))
    {
        g_strideBoost = std::clamp(static_cast<float>(std::atof(stride)), 1.0f, 3.0f);
    }
    if (const char *boost = std::getenv("RG_SPRINT_BOOST"))
    {
        g_sprintBoost = std::clamp(static_cast<float>(std::atof(boost)), 1.0f, 3.0f);
    }
    if (const char *value = std::getenv("RG_LOCK_FACE"))
    {
        g_lockFace = *value != '0';
    }
    if (!rg::timing::hookFunction(runtime, kFindById, &findById, g_findById))
    {
        std::fprintf(stderr, "[rg] lock-on doesn't turn the leader\n");
    }
    const bool complete =
        rg::timing::hookFunction(runtime, kStickX, &stickX, g_stickX) &&
        rg::timing::hookFunction(runtime, kStickY, &stickY, g_stickY) &&
        rg::timing::hookFunction(runtime, kSetSpeedScale, &setSpeedScale, g_setSpeedScale) &&
        rg::timing::hookFunction(runtime, kEffectiveSpeedScale, &effectiveSpeedScale, g_effectiveSpeedScale);
    if (!complete)
    {
        std::fprintf(stderr, "[rg] field pace: some hooks are missing, see above\n");
    }
}

bool lockedTarget(const uint8_t *rdram, float &x, float &z)
{
    int32_t locked = -1;
    readGuest(rdram, kLockedTarget, locked);
    if (!g_lockFace || g_field || locked < 0 || locked != g_targetId || g_target == 0u ||
        g_target + 0x80u > PS2_RAM_SIZE)
    {
        return false;
    }
    return readGuest(rdram, g_target + kCharaPosX, x) && readGuest(rdram, g_target + kCharaPosZ, z) &&
           std::isfinite(x) && std::isfinite(z);
}

uint32_t leader()
{
    return g_leader;
}

void setSprintEnabled(bool on)
{
    g_sprintOn.store(on, std::memory_order_relaxed);
}

void setWalkToggles(bool on)
{
    g_walkToggles.store(on, std::memory_order_relaxed);
}

} // namespace rg::fieldpace
