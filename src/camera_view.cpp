#include "camera_view.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <utility>

#include "ps2_runtime.h"
#include "field_pace.h"
#include "return_hook.h"
#include "scene_timing.h"

namespace rg::cameraview
{
namespace
{

constexpr uint32_t kViewSetProjection = 0x00143000u;
constexpr uint32_t kCameraSetPresetParams = 0x00309100u;
constexpr uint32_t kCameraSetDefaultParams = 0x00309260u;
// The other writers of a camera's distances: a mode's (CameraModeSetupZoom and
// CameraModeSetupMaybe, through CameraApplyMode) and a whole camera's copy
// (CameraObjAssign, dst a0, src a1). Unseen, they put the game's own distances back
// and the setting went with them until the next area.
constexpr uint32_t kCameraModeSetupZoom = 0x00308A60u;
constexpr uint32_t kCameraModeSetupMaybe = 0x00308DF0u;
constexpr uint32_t kCameraObjAssign = 0x002F72A0u;
constexpr uint32_t kCameraOrbitControl = 0x00161260u;
// The sticks, left and right and up and down (PadGetAnalogLXNorm, LYNorm,
// RXNorm and RYNorm), and the calls to them of the cameras that turn by a
// stick a frame's worth each frame, by where they return to. The battle
// camera locked on a target (CameraModeLockTargetUpdate) turns by the right
// stick's left and right; its up and down zooms past a threshold and stays
// as it is. The one following it (CameraTargetFollowUpdate) turns by the
// same; its tilt eases toward the right stick's up and down times 15
// degrees (+0x40 of its parameters), a tilt the stick holds whatever the
// frame rate, so it stays as it is too. The first-person view
// (CameraFirstPersonUpdate, camera mode 1, R3 exploring or in battle)
// turns and tilts by both sticks added.
constexpr uint32_t kPadReads[] = {0x00183AF0u, 0x00183A50u, 0x00183C30u, 0x00183B90u};
constexpr uint32_t kTurnReturns[] = {
    0x003065E0u, // CameraModeLockTargetUpdate: the right stick's left and right
    0x003073ACu, // CameraTargetFollowUpdate: the same
    0x00307F98u, // CameraFirstPersonUpdate: the left stick's left and right,
    0x00307FA8u, // the right stick's,
    0x00307FB8u, // the left stick's up and down
    0x00307FC8u, // and the right stick's
};
// The block CameraSetDefaultParams writes the distances into, in the camera.
constexpr uint32_t kDistanceBlock = 0x15Cu;
constexpr uint32_t kGameMode = 0x004B51A0u;
constexpr uint32_t kModeField = 6u;
constexpr uint32_t kModeBattle = 7u;
constexpr int kGameFieldOfView = 52;
constexpr float kPi = 3.14159265358979f;

PS2Runtime::RecompiledFunction g_viewSetProjection = nullptr;
PS2Runtime::RecompiledFunction g_cameraSetPresetParams = nullptr;
PS2Runtime::RecompiledFunction g_cameraSetDefaultParams = nullptr;
PS2Runtime::RecompiledFunction g_cameraOrbitControl = nullptr;
PS2Runtime::RecompiledFunction g_cameraModeSetupZoom = nullptr;
PS2Runtime::RecompiledFunction g_cameraModeSetupMaybe = nullptr;
PS2Runtime::RecompiledFunction g_cameraObjAssign = nullptr;
PS2Runtime::RecompiledFunction g_padReads[std::size(kPadReads)] = {};
std::atomic<int> g_fieldOfView{kGameFieldOfView};
std::atomic<int> g_distance{100};
std::atomic<bool> g_fasterTurn{false};

// A camera's distances as the game last wrote them, and the percentage of
// them its block holds now. The game keeps two cameras (0x4B5950 and
// 0x4B6220); the game thread's alone.
struct Distances
{
    uint32_t block = 0u;
    float base[2] = {};
    int applied = 100;
    uint64_t used = 0u;
};
// Enough for every camera block the game writes over a session (it copies cameras into
// passing ones too); the one used longest ago makes room. With 4, taken in turn, the
// field camera was pushed out by the copies: the setting no longer reached it, and a copy
// from it was taken for the game's own distances and scaled a second time.
std::array<Distances, 32> g_cameras{};
uint64_t g_cameraClock = 0u;

Distances &cameraFor(uint32_t block)
{
    Distances *oldest = &g_cameras[0];
    for (Distances &known : g_cameras)
    {
        if (known.block == block)
        {
            known.used = ++g_cameraClock;
            return known;
        }
        if (known.used < oldest->used)
            oldest = &known;
    }
    *oldest = Distances{};
    oldest->block = block;
    oldest->used = ++g_cameraClock;
    return *oldest;
}

void writeDistances(uint8_t *rdram, Distances &camera, int percent)
{
    float distances[2];
    for (int index = 0; index < 2; ++index)
    {
        distances[index] = camera.base[index] * static_cast<float>(percent) / 100.0f;
    }
    std::memcpy(rdram + camera.block, distances, sizeof(distances));
    camera.applied = percent;
}

// The game has just written a camera's nearest (+0x0) and farthest (+0x4)
// distances at `block`: they are kept as its base and scaled.
void distancesWritten(uint8_t *rdram, uint32_t block)
{
    block &= 0x1FFFFFFFu;
    if (block == 0u || block + 8u > PS2_RAM_SIZE)
    {
        return;
    }
    Distances *camera = &cameraFor(block);
    std::memcpy(camera->base, rdram + block, sizeof(camera->base));
    writeDistances(rdram, *camera, g_distance.load(std::memory_order_relaxed));
}

// The camera distance moved in the menu: the cameras take it now. A block
// still holding what was last written says it is the same camera; one the
// game has let go or set again is forgotten.
void followDistance(uint8_t *rdram, uint32_t mode)
{
    const int percent = g_distance.load(std::memory_order_relaxed);
    if (mode != kModeField && mode != kModeBattle)
    {
        return;
    }
    for (Distances &camera : g_cameras)
    {
        if (camera.block == 0u || camera.applied == percent)
        {
            continue;
        }
        float distances[2];
        std::memcpy(distances, rdram + camera.block, sizeof(distances));
        bool same = true;
        for (int index = 0; index < 2; ++index)
        {
            const float expected = camera.base[index] * static_cast<float>(camera.applied) / 100.0f;
            same = same && std::fabs(distances[index] - expected) <= 0.01f;
        }
        // Changed by the game where no hook sees it: what it holds now is the game's, the
        // base the setting applies to. (Only when the setting moves: each frame, a game
        // easing toward its distance would compound.)
        if (!same)
        {
            std::memcpy(camera.base, distances, sizeof(camera.base));
        }
        writeDistances(rdram, camera, percent);
    }
}

// FovHorizToVert's: the angle up a 4:3 picture whose width spans `degrees`.
float vertical(int degrees)
{
    return 2.0f * std::atan(std::tan(static_cast<float>(degrees) * kPi / 360.0f) * 0.75f);
}

void viewSetProjection(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    uint32_t mode = 0u;
    std::memcpy(&mode, rdram + kGameMode, sizeof(mode));
    const int degrees = g_fieldOfView.load(std::memory_order_relaxed);
    if (degrees != kGameFieldOfView)
    {
        static const float game = vertical(kGameFieldOfView);
        if ((mode == kModeField || mode == kModeBattle) && std::fabs(ctx->f[12] - game) < 1e-3f)
        {
            ctx->f[12] = vertical(degrees);
        }
    }
    followDistance(rdram, mode);
    g_viewSetProjection(rdram, ctx, runtime);
}

// The battle camera's: 150 to 190 up, 120 to 160 down.
void cameraSetPresetParams(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t block = getRegU32(ctx, 4);
    g_cameraSetPresetParams(rdram, ctx, runtime);
    distancesWritten(rdram, block);
}

// Every camera's first, the field's for good: 65 to 120.
void cameraSetDefaultParams(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t camera = getRegU32(ctx, 4);
    g_cameraSetDefaultParams(rdram, ctx, runtime);
    distancesWritten(rdram, camera + kDistanceBlock);
}

void cameraModeSetupZoom(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t camera = getRegU32(ctx, 4);
    g_cameraModeSetupZoom(rdram, ctx, runtime);
    distancesWritten(rdram, camera + kDistanceBlock);
}

void cameraModeSetupMaybe(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t camera = getRegU32(ctx, 4);
    g_cameraModeSetupMaybe(rdram, ctx, runtime);
    distancesWritten(rdram, camera + kDistanceBlock);
}

// A camera copied onto another: the copy's distances are the source's, at the
// source's percentage, so it takes the source's base too.
void cameraObjAssign(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t to = (getRegU32(ctx, 4) + kDistanceBlock) & 0x1FFFFFFFu;
    const uint32_t from = (getRegU32(ctx, 5) + kDistanceBlock) & 0x1FFFFFFFu;
    g_cameraObjAssign(rdram, ctx, runtime);
    if (to == 0u || to + 8u > PS2_RAM_SIZE || to == from)
    {
        return;
    }
    const Distances *source = nullptr;
    for (const Distances &known : g_cameras)
    {
        if (known.block == from)
        {
            source = &known;
        }
    }
    if (!source)
    {
        distancesWritten(rdram, to);
        return;
    }
    const Distances copy = *source;
    Distances &into = cameraFor(to);
    std::memcpy(into.base, copy.base, sizeof(into.base));
    writeDistances(rdram, into, g_distance.load(std::memory_order_relaxed));
}

// What a frame's turn by the stick is multiplied by: the frame's share of a
// step in the 60 fps mode (a half at full rate), so the camera turns at the
// console's speed, and twice that with "Faster camera rotation".
float turnFactor(const uint8_t *rdram, const R5900Context *ctx)
{
    float factor = g_fasterTurn.load(std::memory_order_relaxed) ? 2.0f : 1.0f;
    if (rg::timing::sixtyFps() && rg::timing::stepFix(rg::timing::StepFix::Camera))
    {
        // The frame's share alone, as the free camera takes it: the game's
        // slow motion (the step's base) never slowed the camera's turn.
        factor *= std::min(rg::timing::sceneScale(rdram, ctx), 1.0f);
    }
    return factor;
}

// The field camera's block (CameraOrbitControl): +0x0 and +0x4 how near and far it keeps,
// +0x10 its height above what it looks at, +0x14 and +0x18 the limits of that (60 and -20),
// +0x1C and +0x20 where it drifts back to with the stick let go (40 and -10). The ground
// (CameraCollideGround) puts the camera back on it and the height with it.
//
// "Camera Look Up", as an orbit camera does it: while the function runs the lower limit is
// far down, so the camera goes down until the ground stops it. Tilting on from there brings
// it a little nearer and aims it a little higher, so that from the ground it looks up past
// what it follows, which stays in view. Tilting back undoes that first. The block is as it
// was afterwards.
constexpr uint32_t kOrbitNear = 0x0u;
constexpr uint32_t kOrbitFar = 0x4u;
constexpr uint32_t kOrbitHeight = 0x10u;
constexpr uint32_t kOrbitHighest = 0x14u;
constexpr uint32_t kOrbitLowest = 0x18u;
constexpr uint32_t kOrbitDriftHigh = 0x1Cu;
constexpr uint32_t kOrbitDriftLow = 0x20u;
constexpr float kOrbitLowered = -75.0f;
// With no turn this frame the function looks for a clear way round (CameraFindClearYaw),
// unless this bit of the camera's flags is set; from low down the ground itself would
// swing the camera about.
constexpr uint32_t kCameraFlags = 0x214u;
constexpr uint32_t kCameraNoClearYaw = 0x80u;
// How much tilt past the ground brings it all the way in, and how near that is.
constexpr float kMostPull = 45.0f;
// Nearer than this the game fades the character out. What it looks at (+0xE0, made afresh
// each frame) rises as well, by up to kMostAim, for more of the sky above the character.
constexpr float kNearestShare = 0.72f;
constexpr float kMostAim = 5.0f;
// Down there the camera is at the floor: this high over it (the block's +0x24, the game's
// clearance, eased to this), and over the leader's feet, in place of kEyeAboveFeet.
constexpr uint32_t kOrbitClearance = 0x24u;
constexpr float kFloorEye = 5.0f;
// With the camera on the ground (this flag) and the stick still pushed, the game lifts what
// it looks at by this much more each frame, to twice the leader's height: the sky, with the
// party at the bottom edge (Dah, 2026-12-16). Cleared, it keeps to the leader.
constexpr uint32_t kOnGround = 0x00481120u, kAimLift = 0x0048111Cu;
constexpr uint32_t kCameraLookAtY = 0xE4u;
std::atomic<bool> g_lookUpEnabled{true};

// "Modern Camera": CameraFollowLeaderStep (0x3081E0, a0 the camera) aims at the leader
// (+0xE0) and leaves the eye (+0xF0) where it was unless it is nearer or farther than the
// orbit allows, so a leader running across the view is turned after, and the camera
// swings round toward wherever they go. Here the eye is carried along by the leader's
// own move before the step, as far across and along as they went, so the camera keeps
// its direction and only the stick (or the mouse) turns it; and with no turn it doesn't
// look for a clear way round by itself (kCameraNoClearYaw), it only comes nearer.
constexpr uint32_t kFollowLeaderStep = 0x003081E0u;
constexpr uint32_t kCameraLookAt = 0xE0u;
constexpr uint32_t kCameraEye = 0xF0u;
constexpr uint32_t kCharaX = 0x70u, kCharaY = 0x74u, kCharaZ = 0x78u;
// The eye is kept this far above the leader's feet (half a metre): where it would go
// lower (tilted down onto a floor the game's ground test misses, as in the Daytron
// hall) it slides in along its line to what it looks at instead, so pushing down
// brings it nearer, as a modern camera does, rather than through the floor.
constexpr float kEyeAboveFeet = 10.0f;
// And no nearer than this to what it looks at (a metre and a half).
constexpr float kNearestEye = 30.0f;
// Walls: the game brings the eye in at once where a wall comes between it and the leader,
// and lets it out again at once. In is kept (it would see through the wall otherwise);
// back out is eased over kWallEase seconds.
constexpr float kWallEase = 0.3f;
// Over the shoulder: in the field the view is moved this far to the right (0.35 m), eye
// and aim together, so the leader stands a little left of the middle and more of what is
// ahead shows. RG_CAMERA_SHOULDER sets another distance (units of 5 cm), 0 none.
float g_shoulder = 7.0f;
float g_shownShoulder = 0.0f;
float g_wallDistance = -1.0f;
// The view offsets put on after the game's step, taken off again before the next.
float g_eyeOffset[3] = {0.0f, 0.0f, 0.0f};
float g_atOffset[3] = {0.0f, 0.0f, 0.0f};
uint32_t g_offsetCamera = 0u;
// A move past this in one frame is a warp, not a step.
constexpr float kMostStep = 120.0f;
PS2Runtime::RecompiledFunction g_followLeaderStep = nullptr;
std::atomic<bool> g_modernCamera{true};
// The follow is eased: what the camera looks at trails the leader by a moment (kLagSeconds
// to close most of a gap, never more than kMostLag behind), eye and aim moved together so
// the direction holds. It is taken off again before the game's step, which works from the
// true places. RG_CAMERA_LAG=0 for none.
constexpr float kLagSeconds = 0.07f;
constexpr float kMostLag = 22.0f;
float g_lag[2] = {0.0f, 0.0f};
float g_trueAt[2] = {0.0f, 0.0f};
uint32_t g_lagCamera = 0u;
bool g_lagOn = true;
std::chrono::steady_clock::time_point g_lagClock;

// Back from a battle the eye stays where the battle camera left it (farther and
// higher): the game places it from the field orbit again only when the camera turns,
// and the modern camera keeps it where it is otherwise. So the first few field turns
// after a battle get a turn too small to see (1e-4 rad), and the camera takes its
// field place at once (Dah 2026-11-20: "pulled away ... returned to normal when I moved it").
uint32_t g_lastStepMode = 0u;
int g_settleTurns = 0;
constexpr int kSettleTurns = 3;
constexpr float kSettleTurn = 1.0e-4f;
float g_settleFrom = -1.0f;
// The steady distance: the game lets the eye sit anywhere between the orbit's nearest
// and farthest and places it only when the camera turns, so it wandered (at 150% between
// about 5 and 9 m) and looked pulled out at random (Dah 2026-11-20). Each turn's
// placement is kept as a share of the orbit's farthest, and the field step eases the
// eye toward it (walls and the floor still bring it in; they apply after).
float g_restShare = -1.0f;
// Not the game's placement after all: it follows the tilt (1.9 to 9.4 m at 155% in Dah's
// play, 2026-11-20). The distance is the one the game places a level camera at (84% of
// the orbit's farthest, measured: 5.0 m at 100%), so the Camera Distance setting alone
// decides it; the ground pull-in (g_pull) still brings it nearer.
constexpr float kRestShare = 0.84f;
float g_pull = 0.0f;
int g_loggedPercent = -1;
bool g_turnGiven = false;
constexpr float kRestEase = 0.35f;

float readFloat(const uint8_t *rdram, uint32_t address)
{
    float value = 0.0f;
    std::memcpy(&value, rdram + address, sizeof(value));
    return value;
}

// A height the eye is kept above the floor, lower the further the camera is pulled in down there.
float lowEye(float height)
{
    return height + (std::min(height, kFloorEye) - height) * g_pull / kMostPull;
}

void shiftCamera(uint8_t *rdram, uint32_t camera, float x, float z)
{
    for (const uint32_t field : {kCameraLookAt, kCameraEye})
    {
        float v[3];
        std::memcpy(v, rdram + camera + field, sizeof(v));
        v[0] += x;
        v[2] += z;
        std::memcpy(rdram + camera + field, v, sizeof(v));
    }
}

float g_probeTurn[2] = {0.0f, 0.0f};

void afterFollowStep(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t data)
{
    // The flag as it was.
    const uint32_t camera = data & 0x1FFFFFFCu, had = data & 1u;
    if (camera != 0u && camera + 0x300u <= PS2_RAM_SIZE && g_lagOn)
    {
        // How far the leader went this step, left behind and then caught up with.
        float at[3];
        std::memcpy(at, rdram + camera + kCameraLookAt, sizeof(at));
        const auto now = std::chrono::steady_clock::now();
        const float seconds = std::clamp(std::chrono::duration<float>(now - g_lagClock).count(), 0.0f, 0.1f);
        g_lagClock = now;
        const float keep = std::exp(-seconds / kLagSeconds);
        const float moved[2] = {at[0] - g_trueAt[0], at[2] - g_trueAt[1]};
        const bool same = g_lagCamera == camera && std::hypot(moved[0], moved[1]) < kMostStep;
        for (int i = 0; i < 2; ++i)
        {
            g_lag[i] = same ? (g_lag[i] - moved[i]) * keep : 0.0f;
        }
        const float length = std::hypot(g_lag[0], g_lag[1]);
        if (length > kMostLag)
        {
            g_lag[0] *= kMostLag / length;
            g_lag[1] *= kMostLag / length;
        }
        g_trueAt[0] = at[0];
        g_trueAt[1] = at[2];
        g_lagCamera = camera;
        shiftCamera(rdram, camera, g_lag[0], g_lag[1]);
    }
    // The ground limit.
    if (const uint32_t leader = rg::fieldpace::leader() & 0x1FFFFFFFu;
        camera != 0u && camera + 0x300u <= PS2_RAM_SIZE && leader != 0u && leader + 0x80u <= PS2_RAM_SIZE)
    {
        float at[3], eye[3], feet = 0.0f;
        std::memcpy(at, rdram + camera + kCameraLookAt, sizeof(at));
        std::memcpy(eye, rdram + camera + kCameraEye, sizeof(eye));
        std::memcpy(&feet, rdram + leader + kCharaY, sizeof(feet));
        const float floor = feet + lowEye(kEyeAboveFeet);
        if (std::isfinite(feet) && std::isfinite(eye[1]) && eye[1] < floor && at[1] > floor)
        {
            // Along the line from what it looks at to the eye, to where it is at floor height.
            const float t = (at[1] - floor) / (at[1] - eye[1]);
            const float d[3] = {eye[0] - at[0], eye[1] - at[1], eye[2] - at[2]};
            const float length = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            float keep = std::clamp(t, 0.0f, 1.0f);
            if (length > 0.0f && keep * length < kNearestEye)
            {
                keep = std::min(1.0f, kNearestEye / length);
            }
            for (int i = 0; i < 3; ++i)
            {
                eye[i] = at[i] + d[i] * keep;
            }
            eye[1] = std::max(eye[1], floor);
            std::memcpy(rdram + camera + kCameraEye, eye, sizeof(eye));
        }
    }
    // Walls eased out, and the shoulder.
    if (camera != 0u && camera + 0x300u <= PS2_RAM_SIZE && g_modernCamera.load(std::memory_order_relaxed))
    {
        float at[3], eye[3];
        std::memcpy(at, rdram + camera + kCameraLookAt, sizeof(at));
        std::memcpy(eye, rdram + camera + kCameraEye, sizeof(eye));
        const float d[3] = {eye[0] - at[0], eye[1] - at[1], eye[2] - at[2]};
        const float distance = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        static auto clock = std::chrono::steady_clock::now();
        const auto now = std::chrono::steady_clock::now();
        const float seconds = std::clamp(std::chrono::duration<float>(now - clock).count(), 0.0f, 0.1f);
        clock = now;
        float offsetEye[3] = {0.0f, 0.0f, 0.0f}, offsetAt[3] = {0.0f, 0.0f, 0.0f};
        if (distance > 1.0f && std::isfinite(distance))
        {
            if (g_wallDistance < 0.0f || g_offsetCamera != camera || distance < g_wallDistance)
            {
                g_wallDistance = distance;
            }
            else
            {
                g_wallDistance += (distance - g_wallDistance) * (1.0f - std::exp(-seconds / kWallEase));
            }
            const float k = g_wallDistance / distance - 1.0f;
            for (int i = 0; i < 3; ++i)
            {
                offsetEye[i] = d[i] * k;
            }
            // The shoulder, in the field only (in battle the lock-on keeps the target ahead),
            // eased in and out.
            uint32_t mode = 0u;
            std::memcpy(&mode, rdram + kGameMode, sizeof(mode));
            const float want = mode == kModeField ? g_shoulder : 0.0f;
            g_shownShoulder += (want - g_shownShoulder) * (1.0f - std::exp(-seconds / 0.4f));
            const float flat = std::hypot(d[0], d[2]);
            if (flat > 1.0f)
            {
                // Right of the view: forward (at - eye) turned a quarter.
                const float rx = d[2] / flat, rz = -d[0] / flat;
                offsetEye[0] += rx * g_shownShoulder;
                offsetEye[2] += rz * g_shownShoulder;
                offsetAt[0] = rx * g_shownShoulder;
                offsetAt[2] = rz * g_shownShoulder;
            }
        }
        for (int i = 0; i < 3; ++i)
        {
            eye[i] += offsetEye[i];
            at[i] += offsetAt[i];
            g_eyeOffset[i] = offsetEye[i];
            g_atOffset[i] = offsetAt[i];
        }
        g_offsetCamera = camera;
        std::memcpy(rdram + camera + kCameraEye, eye, sizeof(eye));
        std::memcpy(rdram + camera + kCameraLookAt, at, sizeof(at));
    }
    // RG_CAMERA_PROBE=1: a line a step, for measuring the camera (tools/feel/camera_report.py).
    static const bool probe = std::getenv("RG_CAMERA_PROBE") != nullptr;
    if (const uint32_t leader = rg::fieldpace::leader() & 0x1FFFFFFFu;
        probe && camera != 0u && camera + 0x300u <= PS2_RAM_SIZE && leader != 0u && leader + 0x80u <= PS2_RAM_SIZE)
    {
        float at[3], eye[3], who[3];
        std::memcpy(at, rdram + camera + kCameraLookAt, sizeof(at));
        std::memcpy(eye, rdram + camera + kCameraEye, sizeof(eye));
        std::memcpy(who, rdram + leader + kCharaX, sizeof(who));
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
        std::fprintf(stderr, "[cam] %.1f at %.2f %.2f %.2f eye %.2f %.2f %.2f who %.2f %.2f %.2f turn %.5f %.5f pull %.2f height %.2f\n", ms,
                     at[0], at[1], at[2], eye[0], eye[1], eye[2], who[0], who[1], who[2], g_probeTurn[0], g_probeTurn[1],
                     g_pull, readFloat(rdram, camera + kDistanceBlock + kOrbitHeight));
    }
    if (camera != 0u && camera + kCameraFlags + 4u <= PS2_RAM_SIZE && had == 0u)
    {
        uint32_t flags = 0u;
        std::memcpy(&flags, rdram + camera + kCameraFlags, sizeof(flags));
        flags &= ~kCameraNoClearYaw;
        std::memcpy(rdram + camera + kCameraFlags, &flags, sizeof(flags));
    }
}

void followLeaderStep(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t camera = getRegU32(ctx, 4) & 0x1FFFFFFFu;
    const uint32_t leader = rg::fieldpace::leader() & 0x1FFFFFFFu;
    uint32_t mode = 0u;
    std::memcpy(&mode, rdram + kGameMode, sizeof(mode));
    if (!g_modernCamera.load(std::memory_order_relaxed) || (mode != kModeField && mode != kModeBattle) ||
        camera == 0u || leader == 0u || (camera & 3u) != 0u || camera + 0x300u > PS2_RAM_SIZE ||
        leader + 0x80u > PS2_RAM_SIZE)
    {
        g_followLeaderStep(rdram, ctx, runtime);
        return;
    }
    if (mode == kModeField && (g_lastStepMode != kModeField || g_restShare < 0.0f) && g_settleTurns == 0)
    {
        g_settleTurns = kSettleTurns;
    }
    g_lastStepMode = mode;
    followDistance(rdram, mode);
    // The view offsets of the step before come off first, then its ease: the true places.
    if (g_offsetCamera == camera)
    {
        float v[3];
        std::memcpy(v, rdram + camera + kCameraEye, sizeof(v));
        for (int i = 0; i < 3; ++i)
            v[i] -= g_eyeOffset[i];
        std::memcpy(rdram + camera + kCameraEye, v, sizeof(v));
        std::memcpy(v, rdram + camera + kCameraLookAt, sizeof(v));
        for (int i = 0; i < 3; ++i)
            v[i] -= g_atOffset[i];
        std::memcpy(rdram + camera + kCameraLookAt, v, sizeof(v));
    }
    g_eyeOffset[0] = g_eyeOffset[1] = g_eyeOffset[2] = 0.0f;
    g_atOffset[0] = g_atOffset[1] = g_atOffset[2] = 0.0f;
    if (g_lagCamera == camera && (g_lag[0] != 0.0f || g_lag[1] != 0.0f))
    {
        shiftCamera(rdram, camera, -g_lag[0], -g_lag[1]);
    }
    float at[3], eye[3], x = 0.0f, z = 0.0f;
    std::memcpy(at, rdram + camera + kCameraLookAt, sizeof(at));
    std::memcpy(eye, rdram + camera + kCameraEye, sizeof(eye));
    std::memcpy(&x, rdram + leader + kCharaX, sizeof(x));
    std::memcpy(&z, rdram + leader + kCharaZ, sizeof(z));
    const float dx = x - at[0], dz = z - at[2];
    if (std::isfinite(dx) && std::isfinite(dz) && std::hypot(dx, dz) < kMostStep)
    {
        eye[0] += dx;
        eye[2] += dz;
        std::memcpy(rdram + camera + kCameraEye, eye, sizeof(eye));
    }
    if (mode == kModeField && camera + kDistanceBlock + 8u <= PS2_RAM_SIZE)
    {
        static auto restClock = std::chrono::steady_clock::now();
        const auto now = std::chrono::steady_clock::now();
        const float seconds = std::clamp(std::chrono::duration<float>(now - restClock).count(), 0.0f, 0.1f);
        restClock = now;
        float farthest = 0.0f;
        std::memcpy(&farthest, rdram + camera + kDistanceBlock + kOrbitFar, sizeof(farthest));
        std::memcpy(at, rdram + camera + kCameraLookAt, sizeof(at));
        std::memcpy(eye, rdram + camera + kCameraEye, sizeof(eye));
        const float d[3] = {eye[0] - at[0], eye[1] - at[1], eye[2] - at[2]};
        const float current = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (std::isfinite(farthest) && farthest > 1.0f && current > 1.0f && std::isfinite(current))
        {
            float nearest = 0.0f;
            std::memcpy(&nearest, rdram + camera + kDistanceBlock + kOrbitNear, sizeof(nearest));
            const float target = std::max(kRestShare * farthest, std::isfinite(nearest) ? nearest : 0.0f) *
                                 (1.0f - (1.0f - kNearestShare) * g_pull / kMostPull);
            if (const int percent = g_distance.load(std::memory_order_relaxed); percent != g_loggedPercent)
            {
                std::fprintf(stderr, "[camera] steady distance %.1f m, setting %d%%\n",
                             kRestShare * farthest / 20.0f, percent);
                g_loggedPercent = percent;
            }
            const float next = current + (target - current) * (1.0f - std::exp(-seconds / kRestEase));
            for (int i = 0; i < 3; ++i)
                eye[i] = at[i] + d[i] * (next / current);
            std::memcpy(rdram + camera + kCameraEye, eye, sizeof(eye));
        }
    }
    // Lock-on: the camera comes round behind the leader, the locked enemy ahead, and stays
    // there (kLockTurn a second), so the enemy is never out of view and forward is toward it.
    {
        static const float kLockTurn = 3.5f;
        static auto clock = std::chrono::steady_clock::now();
        const auto now = std::chrono::steady_clock::now();
        const float seconds = std::clamp(std::chrono::duration<float>(now - clock).count(), 0.0f, 0.1f);
        clock = now;
        float tx = 0.0f, tz = 0.0f;
        if (mode == kModeBattle && rg::fieldpace::lockedTarget(rdram, tx, tz))
        {
            std::memcpy(eye, rdram + camera + kCameraEye, sizeof(eye));
            const float ex = eye[0] - x, ez = eye[2] - z;
            const float radius = std::hypot(ex, ez);
            const float wx = x - tx, wz = z - tz;
            if (radius > 1.0f && std::hypot(wx, wz) > 20.0f)
            {
                const float pi = 3.14159265f;
                const float current = std::atan2(ex, ez);
                float turn = std::atan2(wx, wz) - current;
                while (turn > pi)
                {
                    turn -= 2.0f * pi;
                }
                while (turn < -pi)
                {
                    turn += 2.0f * pi;
                }
                const float step = kLockTurn * seconds;
                const float angle = current + std::clamp(turn, -step, step);
                eye[0] = x + radius * std::sin(angle);
                eye[2] = z + radius * std::cos(angle);
                std::memcpy(rdram + camera + kCameraEye, eye, sizeof(eye));
            }
        }
    }
    uint32_t flags = 0u;
    std::memcpy(&flags, rdram + camera + kCameraFlags, sizeof(flags));
    const uint32_t had = (flags & kCameraNoClearYaw) != 0u ? 1u : 0u;
    flags |= kCameraNoClearYaw;
    std::memcpy(rdram + camera + kCameraFlags, &flags, sizeof(flags));
    rg::hooks::callThen(g_followLeaderStep, rdram, ctx, runtime, &afterFollowStep, (camera & 0x1FFFFFFCu) | had);
}
constexpr float kTurnEase = 0.05f;
float eyeDistance(const uint8_t *rdram, uint32_t camera)
{
    float at[3], eye[3];
    std::memcpy(at, rdram + camera + kCameraLookAt, sizeof(at));
    std::memcpy(eye, rdram + camera + kCameraEye, sizeof(eye));
    return std::sqrt((eye[0] - at[0]) * (eye[0] - at[0]) + (eye[1] - at[1]) * (eye[1] - at[1]) +
                     (eye[2] - at[2]) * (eye[2] - at[2]));
}

struct OrbitCall
{
    bool active = false;
    float near = 0.0f;
    float far = 0.0f;
    float lowest = 0.0f;
    float height = 0.0f;
    float tilt = 0.0f;
    float clearance = 0.0f;
    bool flagsChanged = false;
    uint32_t flags = 0u;
};
OrbitCall g_orbit;

void writeFloat(uint8_t *rdram, uint32_t address, float value)
{
    std::memcpy(rdram + address, &value, sizeof(value));
}

// data the camera's block.
void afterOrbitControl(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t block)
{
    if (g_turnGiven && block >= kDistanceBlock && block + 8u <= PS2_RAM_SIZE)
    {
        g_turnGiven = false;
        const float farthest = readFloat(rdram, block + kOrbitFar);
        const float placed = eyeDistance(rdram, block - kDistanceBlock);
        if (std::isfinite(farthest) && farthest > 1.0f && std::isfinite(placed) && placed > 1.0f)
        {
            const float share = std::clamp(placed / farthest, 0.2f, 1.0f);
            g_restShare = share;
        }
    }
    if (!g_orbit.active)
    {
        return;
    }
    g_orbit.active = false;
    // The tilt the ground took away goes into bringing the camera nearer.
    if (g_orbit.tilt < 0.0f)
    {
        const float stopped = readFloat(rdram, block + kOrbitHeight) - (g_orbit.height + g_orbit.tilt);
        if (stopped > 0.01f)
        {
            g_pull = std::min(g_pull + std::min(stopped, -g_orbit.tilt), kMostPull);
        }
    }
    if (g_pull > 0.0f)
    {
        const uint32_t lookAt = block - kDistanceBlock + kCameraLookAtY;
        writeFloat(rdram, lookAt, readFloat(rdram, lookAt) + kMostAim * g_pull / kMostPull);
    }
    writeFloat(rdram, block + kOrbitNear, g_orbit.near);
    writeFloat(rdram, block + kOrbitFar, g_orbit.far);
    writeFloat(rdram, block + kOrbitLowest, g_orbit.lowest);
    writeFloat(rdram, block + kOrbitClearance, g_orbit.clearance);
    if (g_orbit.flagsChanged)
    {
        std::memcpy(rdram + block - kDistanceBlock + kCameraFlags, &g_orbit.flags, sizeof(g_orbit.flags));
    }
}

constexpr uint32_t kTurnRecentre = 0x8u; // after the turn and the tilt: its button was pressed

// The field camera's turn this frame: a1 points at the stick's turn and
// tilt (two floats), which it adds as they are.
void cameraOrbitControl(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    // The distance setting, taken up as soon as it moves: ViewSetProjection (its only
    // caller before) runs only when the view changes (sprinting, a new area), so a change
    // made in the menu waited for one of those and looked random.
    {
        uint32_t mode = 0u;
        std::memcpy(&mode, rdram + kGameMode, sizeof(mode));
        followDistance(rdram, mode);
    }
    const float factor = turnFactor(rdram, ctx);
    const uint32_t input = getRegU32(ctx, 5) & 0x1FFFFFFFu;
    const uint32_t camera = getRegU32(ctx, 4) & 0x1FFFFFFFu;
    const uint32_t block = camera + kDistanceBlock;
    float turn[2] = {};
    const bool haveInput = input != 0u && input + 8u <= PS2_RAM_SIZE;
    // R2 is the game's "camera behind the leader" too: each sprint swung the view round and
    // the stick did nothing until it was there (140 degrees in a quarter second, 2026-12-16).
    if (input != 0u && input + kTurnRecentre + 4u <= PS2_RAM_SIZE && rg::fieldpace::sprintEnabled())
    {
        const uint32_t none = 0u;
        std::memcpy(rdram + input + kTurnRecentre, &none, sizeof(none));
    }
    if (haveInput)
    {
        std::memcpy(turn, rdram + input, sizeof(turn));
        for (float &value : turn)
        {
            value *= factor;
        }
        // Eased: a turn starts and stops over about a twentieth of a second, so keys
        // (all or nothing) turn the camera with some weight instead of snapping.
        static float eased[2] = {0.0f, 0.0f};
        static auto clock = std::chrono::steady_clock::now();
        const auto now = std::chrono::steady_clock::now();
        const float seconds = std::clamp(std::chrono::duration<float>(now - clock).count(), 0.0f, 0.1f);
        clock = now;
        if (g_modernCamera.load(std::memory_order_relaxed))
        {
            const float follow = 1.0f - std::exp(-seconds / kTurnEase);
            for (int i = 0; i < 2; ++i)
            {
                eased[i] += (turn[i] - eased[i]) * follow;
                if (turn[i] == 0.0f && std::fabs(eased[i]) < 1.0e-3f)
                {
                    eased[i] = 0.0f;
                }
                turn[i] = eased[i];
            }
        }
    }
    g_orbit.active = false;
    const bool lookUp = g_lookUpEnabled.load(std::memory_order_relaxed);
    if (!lookUp)
    {
        g_pull = 0.0f;
    }
    if (lookUp && camera != 0u && block + kOrbitDriftLow + 4u <= PS2_RAM_SIZE)
    {
        const float highest = readFloat(rdram, block + kOrbitHighest);
        const float lowest = readFloat(rdram, block + kOrbitLowest);
        if (highest > lowest)
        {
            if (turn[1] > 0.0f && g_pull > 0.0f)
            {
                const float back = std::min(turn[1], g_pull);
                g_pull -= back;
                turn[1] -= back;
            }
            g_orbit.active = true;
            g_orbit.near = readFloat(rdram, block + kOrbitNear);
            g_orbit.far = readFloat(rdram, block + kOrbitFar);
            g_orbit.lowest = lowest;
            g_orbit.height = readFloat(rdram, block + kOrbitHeight);
            g_orbit.tilt = turn[1];
            const float share = 1.0f - (1.0f - kNearestShare) * g_pull / kMostPull;
            writeFloat(rdram, block + kOrbitNear, g_orbit.near * share);
            writeFloat(rdram, block + kOrbitFar, g_orbit.far * share);
            writeFloat(rdram, block + kOrbitLowest, std::min(lowest, kOrbitLowered));
            g_orbit.clearance = readFloat(rdram, block + kOrbitClearance);
            writeFloat(rdram, block + kOrbitClearance, lowEye(g_orbit.clearance));
            const uint32_t offGround = 0u;
            std::memcpy(rdram + kOnGround, &offGround, sizeof(offGround));
            writeFloat(rdram, kAimLift, 0.0f);
            g_orbit.flagsChanged = g_pull > 0.0f || g_orbit.height < lowest;
            if (g_orbit.flagsChanged)
            {
                std::memcpy(&g_orbit.flags, rdram + camera + kCameraFlags, sizeof(g_orbit.flags));
                const uint32_t flags = g_orbit.flags | kCameraNoClearYaw;
                std::memcpy(rdram + camera + kCameraFlags, &flags, sizeof(flags));
            }
            // Where it was left, it stays.
            writeFloat(rdram, block + kOrbitDriftHigh, highest);
            writeFloat(rdram, block + kOrbitDriftLow, std::min(lowest, kOrbitLowered));
        }
    }
    if (haveInput && g_settleTurns > 0 && camera != 0u && camera + 0x300u <= PS2_RAM_SIZE)
    {
        if (g_settleTurns == kSettleTurns)
        {
            g_settleFrom = eyeDistance(rdram, camera);
        }
        --g_settleTurns;
        if (turn[0] == 0.0f && turn[1] == 0.0f)
        {
            turn[0] = kSettleTurn;
        }
    }
    g_probeTurn[0] = turn[0];
    g_probeTurn[1] = turn[1];
    g_turnGiven = haveInput && (turn[0] != 0.0f || turn[1] != 0.0f);
    if (haveInput)
    {
        std::memcpy(rdram + input, turn, sizeof(turn));
    }
    rg::hooks::callThen(g_cameraOrbitControl, rdram, ctx, runtime, &afterOrbitControl, block);
}

// A stick's push (f0), when a camera reads it to turn: the reads are leaves
// and return to the hook.
template <size_t Index>
void padRead(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t returnPc = getRegU32(ctx, 31);
    g_padReads[Index](rdram, ctx, runtime);
    for (uint32_t site : kTurnReturns)
    {
        if (returnPc == site)
        {
            ctx->f[0] *= turnFactor(rdram, ctx);
            break;
        }
    }
}

template <size_t... Index>
bool installPadReads(PS2Runtime &runtime, std::index_sequence<Index...>)
{
    bool complete = true;
    ((complete &= rg::timing::hookFunction(runtime, kPadReads[Index], &padRead<Index>, g_padReads[Index])), ...);
    return complete;
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (const char *value = std::getenv("RG_CAMERA_SHOULDER"))
    {
        g_shoulder = static_cast<float>(std::atof(value));
    }
    if (const char *value = std::getenv("RG_FIELD_OF_VIEW"))
    {
        setFieldOfView(std::atoi(value));
    }
    if (const char *value = std::getenv("RG_CAMERA_DISTANCE"))
    {
        setDistance(std::atoi(value));
    }
    if (const char *value = std::getenv("RG_FASTER_CAMERA"))
    {
        setFasterTurn(*value && *value != '0');
    }
    if (!rg::timing::hookFunction(runtime, kViewSetProjection, &viewSetProjection, g_viewSetProjection))
    {
        std::fprintf(stderr, "[rg] the field of view stays the game's\n");
    }
    if (!rg::timing::hookFunction(runtime, kCameraSetPresetParams, &cameraSetPresetParams, g_cameraSetPresetParams) ||
        !rg::timing::hookFunction(runtime, kCameraSetDefaultParams, &cameraSetDefaultParams, g_cameraSetDefaultParams) ||
        !rg::timing::hookFunction(runtime, kCameraModeSetupZoom, &cameraModeSetupZoom, g_cameraModeSetupZoom) ||
        !rg::timing::hookFunction(runtime, kCameraModeSetupMaybe, &cameraModeSetupMaybe, g_cameraModeSetupMaybe) ||
        !rg::timing::hookFunction(runtime, kCameraObjAssign, &cameraObjAssign, g_cameraObjAssign))
    {
        std::fprintf(stderr, "[rg] the camera distance stays the game's\n");
    }
    if (const char *value = std::getenv("RG_CAMERA_LAG"))
    {
        g_lagOn = *value != '0';
    }
    if (const char *value = std::getenv("RG_MODERN_CAMERA"))
    {
        g_modernCamera.store(*value != '0', std::memory_order_relaxed);
    }
    if (!rg::timing::hookFunction(runtime, kFollowLeaderStep, &followLeaderStep, g_followLeaderStep))
    {
        std::fprintf(stderr, "[rg] the camera follows as the game's does\n");
    }
    if (!rg::timing::hookFunction(runtime, kCameraOrbitControl, &cameraOrbitControl, g_cameraOrbitControl) ||
        !installPadReads(runtime, std::make_index_sequence<std::size(kPadReads)>{}))
    {
        std::fprintf(stderr, "[rg] the camera turns at the game's speed\n");
    }
}

void setModern(bool on)
{
    g_modernCamera.store(on, std::memory_order_relaxed);
}

void setFieldOfView(int degrees)
{
    if (degrees > 0)
    {
        g_fieldOfView.store(degrees, std::memory_order_relaxed);
    }
}

void setDistance(int percent)
{
    if (percent > 0)
    {
        g_distance.store(percent, std::memory_order_relaxed);
    }
}

void setLookUp(bool on)
{
    g_lookUpEnabled.store(on, std::memory_order_relaxed);
}

void setFasterTurn(bool on)
{
    g_fasterTurn.store(on, std::memory_order_relaxed);
}

} // namespace rg::cameraview
