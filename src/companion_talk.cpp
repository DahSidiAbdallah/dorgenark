#include "companion_talk.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "field_pace.h"
#include "game_call.h"
#include "scene_timing.h"
#include "travel_talk.h"

namespace rg::companiontalk
{
namespace
{

using Clock = std::chrono::steady_clock;

using rg::traveltalk::Hold;
using rg::traveltalk::Line;

constexpr uint32_t kGetDataMgr = 0x001FEDE0u, kCharaRecordById = 0x003A8C60u, kProgressValueGet = 0x003CD2C0u;
// InvHasItemInCategory(party, item, kind, 0); the Cancer King's Key Piece, the Leo and Libra Kings' after it.
constexpr uint32_t kHasItemInCategory = 0x003C7F40u, kFirstKeyPiece = 0x4178u;
// MesSlot0ShowText: a0 the text, a1 the speaker's name or 0, a2 the frames it stays, f12 f13
// its place, negative for its own.
constexpr uint32_t kMesShowText = 0x00278E90u, kMesClose = 0x00278E40u, kMesState = 0x00278DF0u;
constexpr uint32_t kMesAllShown = 3u;
// CameraPushTwoTarget(record: the two people's ids, +0xA 0 for people), and the mode it
// pushes; its pop, as the game's talk ends (CharaInteractScriptEnd).
constexpr uint32_t kCameraPushTwo = 0x00309C30u, kCameraPop = 0x00309BF0u, kCameraMode = 0x00309370u;
constexpr uint32_t kTwoPeople = 4u;
constexpr uint32_t kScene = 0x001F5BE0u, kSceneCamera = 0x001C3BC0u, kSceneCameraId = 0x4344u;
constexpr uint32_t kSetDir = 0x00213B30u, kPlayMotion = 0x00212590u;
constexpr uint32_t kPartyAt = 0x00483820u;
constexpr uint32_t kPartyCount = 0x18Cu, kPartyLeader = 0x18Eu, kPartyIds = 0x190u;
constexpr uint32_t kCharaPos = 0x70u, kCharaUnit = 0x424u, kCharaMotion = 0xA8Cu, kCharaPlayed = 0x3FCu, kCharaModel = 0x3F4u;
// The game's camera for the two (CameraTwoTargetFollow, a0 the camera) stands behind the
// leader, who then hides a companion standing close, and drifts. While it is ours the view
// is set here instead: over the leader's shoulder onto the speaker, glided to and back.
constexpr uint32_t kTwoFollow = 0x00307B40u, kCompassDraw = 0x001F6F60u;
constexpr uint32_t kCameraAtNow = 0x50u, kCameraEyeNow = 0x60u, kCameraAt = 0xE0u, kCameraEye = 0xF0u;
constexpr uint32_t kCharaFocus = kCharaPos; // where they stand: the feet
// How high each one's face is, in the map's units of 5 cm.
struct Stature
{
    const char *who;
    float face;
};
constexpr Stature kStatures[] = {{"Kisala", 29.0f}, {"Lilika", 33.0f}, {"Zegram", 34.0f}, {"Deego", 36.0f},
                                 {"Steve", 34.0f},  {"Simon", 23.0f},  {"Jupis", 25.0f}};
constexpr float kFace = 32.0f;
constexpr float kShotFar = 58.0f, kShotNearest = 26.0f, kShotAngle = 0.5f, kShotUp = 5.0f, kAimDown = 6.0f;
constexpr float kGlideIn = 0.55f, kGlideOut = 0.4f;
// A wider swing round the leader than this (rad) would sweep through whoever stands there: a cut.
constexpr float kMostSwing = 1.4f;
// The map's collision triangles in a box, and a line against them, as the AI's own line
// check does it (AiCmdMapRaycast). Their room: EE kernel space (main.cpp's layout).
constexpr uint32_t kCollInBox = 0x001FF270u, kRayTris = 0x0016F610u;
constexpr uint32_t kTris = 0x00070000u, kMostTris = 0x100u;
constexpr float kWallGap = 7.0f;
// The talking motion every party member's field model has, and standing (Shift-JIS).
constexpr char kTalkMotion[] = "\x89\xEF\x98\x62", kStandMotion[] = "\x97\xA7\x82\xBF";
// Further than this the two would not be talking: the box alone.
constexpr float kNear = 90.0f;
constexpr uint32_t kTextBytes = 256u, kBlockBytes = kTextBytes + 0xC0u;
constexpr uint32_t kRecordAt = kTextBytes, kTalkAt = kTextBytes + 0x20u, kStandAt = kTextBytes + 0x30u,
                   kDirAt = kTextBytes + 0x40u, kRayAt = kTextBytes + 0x60u;
// Further than this from the leader they may still be walking up; standing is so many frames in
// one place, waited for no longer than this.
constexpr float kWalkingUp = 30.0f, kStandsWithin = 0.12f;
constexpr int kStandsFrames = 5;
constexpr auto kWalkMost = std::chrono::milliseconds(2500);
constexpr auto kBlendIn = std::chrono::milliseconds(150);
constexpr auto kLeast = std::chrono::milliseconds(500);
constexpr auto kUntyped = std::chrono::milliseconds(2500);
constexpr auto kMost = std::chrono::seconds(15);
// Longer than this between field frames and something else took over (a battle, a scene).
constexpr auto kGone = std::chrono::milliseconds(500);

struct Vec
{
    float x, y, z, w;
};
uint32_t g_block = 0u;
uint32_t g_camera = 0u;
Vec g_fromAt{}, g_fromEye{}, g_toAt{}, g_toEye{};
bool g_closing = false, g_cut = false;
// The talk is played once, as the game's own talks with the party do, then they stand: how
// far it is (0 to 1), whether its middle has been seen (the first frames still show the
// motion before it), and whether it is done.
float g_played = 0.0f;
bool g_begun = false, g_said = false;
float g_face = kFace;
Clock::time_point g_closed;
// The shot follows them: the side of the leader it is from, how far back it may go, and where the
// speaker stood when the walls were last looked at.
float g_side = kShotAngle, g_reach = kShotFar;
Vec g_lookedAt{};
// The speaker still on the way to us: the talk's pose waits until they stand.
bool g_walking = false;
Vec g_stoodAt{};
int g_still = 0;
// What others would show in the box or close while we talk: the last shown, for afterwards.
struct Shown
{
    bool up = false;
    uint32_t text = 0u, name = 0u, frames = 0u;
    float x = -1.0f, y = -1.0f;
};
Shown g_theirs;
bool g_ours = false; // our own use of the box
PS2Runtime::RecompiledFunction g_twoFollow = nullptr, g_compassDraw = nullptr, g_showText = nullptr, g_closeText = nullptr;
bool g_on = false;
bool g_posed = false;
uint32_t g_leader = 0u, g_speaker = 0u;
Clock::time_point g_since, g_lastFrame;
std::atomic<int64_t> g_seen{0};  // the last frame of a talk, for the drawing
bool g_hold = false;             // the pad is the talk's
bool g_pressed = false, g_down = true;
int g_asked = 0, g_askedWhen = -1;

template <typename T> T read(const uint8_t *rdram, uint32_t address)
{
    T value{};
    address &= 0x1FFFFFFFu;
    if (address != 0u && address + sizeof(T) <= PS2_RAM_SIZE)
        std::memcpy(&value, rdram + address, sizeof(T));
    return value;
}

template <typename T> void write(uint8_t *rdram, uint32_t address, const T &value)
{
    std::memcpy(rdram + (address & 0x1FFFFFFFu), &value, sizeof(T));
}

std::string gameText(const uint8_t *rdram, uint32_t address)
{
    address &= 0x1FFFFFFFu;
    if (address == 0u || address + 32u > PS2_RAM_SIZE)
        return {};
    const char *const at = reinterpret_cast<const char *>(rdram + address);
    return std::string(at, strnlen(at, 31u));
}

// The name the game's scripts use (EvCmdMesWinSetCharaName): the character table's record
// for the id, then its own name function (+0x60 of its vtable).
uint32_t nameOf(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, int id)
{
    const uint32_t table = read<uint32_t>(rdram, callGame(rdram, ctx, runtime, kGetDataMgr, {}) + 0x14u);
    const uint32_t record =
        table != 0u ? callGame(rdram, ctx, runtime, kCharaRecordById, {table, static_cast<uint32_t>(id)}) : 0u;
    const uint32_t methods = record != 0u ? read<uint32_t>(rdram, record) : 0u;
    const uint32_t naming = methods != 0u ? read<uint32_t>(rdram, methods + 0x60u) : 0u;
    return naming != 0u ? callGame(rdram, ctx, runtime, naming, {record}) : 0u;
}

// The character's line: one of this moment first, then one for any time.
uint32_t camera(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t scene = callGame(rdram, ctx, runtime, kScene, {});
    return scene != 0u
               ? callGame(rdram, ctx, runtime, kSceneCamera, {scene, read<uint32_t>(rdram, scene + kSceneCameraId)})
               : 0u;
}

void aim(uint8_t *rdram, uint32_t address, const Vec &at, const Vec &eye)
{
    write(rdram, address + kCameraAt, at);
    write(rdram, address + kCameraAtNow, at);
    write(rdram, address + kCameraEye, eye);
    write(rdram, address + kCameraEyeNow, eye);
}

// How much of the line from a to b is clear of the map's walls, 0 to 1.
float clearShare(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, const Vec &a, const Vec &b)
{
    const uint32_t at = g_block + kRayAt;
    const Vec most{std::max(a.x, b.x) + 2.0f, std::max(a.y, b.y) + 2.0f, std::max(a.z, b.z) + 2.0f, 1.0f};
    const Vec least{std::min(a.x, b.x) - 2.0f, std::min(a.y, b.y) - 2.0f, std::min(a.z, b.z) - 2.0f, 1.0f};
    write(rdram, at, most);
    write(rdram, at + 0x10u, least);
    write(rdram, at + 0x20u, a);
    write(rdram, at + 0x30u, b);
    const uint32_t count = callGame(rdram, ctx, runtime, kCollInBox, {kTris, kMostTris, at, 0xFFFFFFFFu});
    if (static_cast<int32_t>(count) <= 0 ||
        static_cast<int32_t>(callGame(rdram, ctx, runtime, kRayTris,
                                      {kTris, count, at + 0x20u, at + 0x30u, at + 0x40u, 1u, 0u})) < 0)
        return 1.0f;
    const Vec hit = read<Vec>(rdram, at + 0x40u);
    const float whole = std::hypot(b.x - a.x, b.y - a.y, b.z - a.z);
    return whole > 0.0f ? std::clamp(std::hypot(hit.x - a.x, hit.y - a.y, hit.z - a.z) / whole, 0.0f, 1.0f) : 1.0f;
}

// The shot: on the speaker from the leader's side of them, to the left or the right of the
// leader, whichever no wall and no one else stands in, else the shorter way from here.
void frameShot(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, const std::vector<uint32_t> &others)
{
    Vec who = read<Vec>(rdram, g_speaker + kCharaFocus);
    who.y += g_face;
    const Vec by = read<Vec>(rdram, g_leader + kCharaFocus);
    const float back = std::atan2(by.x - who.x, by.z - who.z);
    float best = -1.0e9f;
    for (const float side : {-kShotAngle, kShotAngle})
    {
        const float angle = back + side;
        Vec eye{who.x + std::sin(angle) * kShotFar, who.y + kShotUp, who.z + std::cos(angle) * kShotFar, 1.0f};
        const float share = clearShare(rdram, ctx, runtime, who, eye);
        const float reach = share < 1.0f ? std::max(share * kShotFar - kWallGap, kShotNearest) : kShotFar;
        eye.x = who.x + std::sin(angle) * reach;
        eye.z = who.z + std::cos(angle) * reach;
        float score = reach - 0.1f * std::hypot(eye.x - g_fromEye.x, eye.z - g_fromEye.z);
        for (const uint32_t other : others)
        {
            // How far the other stands from the line of sight, where it passes them.
            const Vec at = read<Vec>(rdram, other + kCharaFocus);
            const float along = std::clamp((at.x - who.x) * std::sin(angle) + (at.z - who.z) * std::cos(angle), 0.0f, reach);
            const float off = std::hypot(at.x - who.x - std::sin(angle) * along, at.z - who.z - std::cos(angle) * along);
            score -= along > 0.0f && off < 16.0f ? 40.0f : 0.0f;
        }
        std::fprintf(stderr, "[story] shot %+.1f: clear %.2f, reach %.0f, score %.0f\n", side, share, reach, score);
        if (score > best)
        {
            best = score;
            g_toEye = eye;
            g_side = side;
            g_reach = reach;
        }
    }
    g_toAt = {who.x, who.y - kAimDown, who.z, 1.0f};
    g_lookedAt = who;
    g_cut = std::fabs(std::remainder(std::atan2(g_toEye.x - by.x, g_toEye.z - by.z) -
                                         std::atan2(g_fromEye.x - by.x, g_fromEye.z - by.z),
                                     6.2831853f)) > kMostSwing;
}

// The speaker or the leader has moved since: the same shot from where they are now, eased.
void keepFramed(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, float seconds)
{
    Vec who = read<Vec>(rdram, g_speaker + kCharaFocus);
    who.y += g_face;
    const Vec by = read<Vec>(rdram, g_leader + kCharaFocus);
    const float angle = std::atan2(by.x - who.x, by.z - who.z) + g_side;
    if (std::hypot(who.x - g_lookedAt.x, who.z - g_lookedAt.z) > 6.0f)
    {
        const Vec far{who.x + std::sin(angle) * kShotFar, who.y + kShotUp, who.z + std::cos(angle) * kShotFar, 1.0f};
        const float share = clearShare(rdram, ctx, runtime, who, far);
        g_reach = share < 1.0f ? std::max(share * kShotFar - kWallGap, kShotNearest) : kShotFar;
        g_lookedAt = who;
    }
    const float by1 = 1.0f - std::exp(-9.0f * seconds);
    const auto near = [by1](float &value, float to) { value += (to - value) * by1; };
    near(g_toEye.x, who.x + std::sin(angle) * g_reach);
    near(g_toEye.y, who.y + kShotUp);
    near(g_toEye.z, who.z + std::cos(angle) * g_reach);
    near(g_toAt.x, who.x);
    near(g_toAt.y, who.y - kAimDown);
    near(g_toAt.z, who.z);
}

// MesSlot0ShowText and MesSlot0Close: the field's prompts ("Use transporter") use the same box,
// and one raised as we spoke took the words' place. They wait until we are done.
void showText(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_ours)
    {
        g_theirs = {true, getRegU32(ctx, 4), getRegU32(ctx, 5), getRegU32(ctx, 6), ctx->f[12], ctx->f[13]};
        if (g_on)
        {
            ctx->pc = getRegU32(ctx, 31);
            return;
        }
    }
    g_showText(rdram, ctx, runtime);
}
void closeText(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_ours)
    {
        g_theirs.up = false;
        if (g_on)
        {
            ctx->pc = getRegU32(ctx, 31);
            return;
        }
    }
    g_closeText(rdram, ctx, runtime);
}
void closeBox(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_ours = true;
    callGame(rdram, ctx, runtime, kMesClose, {});
    g_ours = false;
}
void openBox(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, const Shown &what)
{
    const float x = ctx->f[12], y = ctx->f[13];
    ctx->f[12] = what.x;
    ctx->f[13] = what.y;
    g_ours = true;
    callGame(rdram, ctx, runtime, kMesShowText, {what.text, what.name, what.frames});
    g_ours = false;
    ctx->f[12] = x;
    ctx->f[13] = y;
}

// CameraTwoTargetFollow: ours while we talk.
void twoFollow(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_on || !g_posed || getRegU32(ctx, 4) != g_camera)
    {
        g_twoFollow(rdram, ctx, runtime);
        return;
    }
    const auto now = Clock::now();
    const auto share = [](float t) { t = std::clamp(t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); };
    const float in = share(std::chrono::duration<float>(now - g_since).count() / kGlideIn);
    const float out = g_closing ? share(std::chrono::duration<float>(now - g_closed).count() / kGlideOut) : 0.0f;
    const float t = g_cut ? (g_closing ? 0.0f : 1.0f) : in * (1.0f - out);
    const auto mix = [t](float a, float b) { return a + (b - a) * t; };
    const Vec at{mix(g_fromAt.x, g_toAt.x), mix(g_fromAt.y, g_toAt.y), mix(g_fromAt.z, g_toAt.z), 1.0f};
    // The eye goes round the leader, not through them.
    const Vec by = read<Vec>(rdram, g_leader + kCharaFocus);
    const float a0 = std::atan2(g_fromEye.x - by.x, g_fromEye.z - by.z), a1 = std::atan2(g_toEye.x - by.x, g_toEye.z - by.z);
    const float angle = a0 + std::remainder(a1 - a0, 6.2831853f) * t;
    const float far = mix(std::hypot(g_fromEye.x - by.x, g_fromEye.z - by.z), std::hypot(g_toEye.x - by.x, g_toEye.z - by.z));
    aim(rdram, g_camera, at, {by.x + std::sin(angle) * far, mix(g_fromEye.y, g_toEye.y), by.z + std::cos(angle) * far, 1.0f});
    ctx->pc = getRegU32(ctx, 31);
}

void compassDraw(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (talking())
    {
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    g_compassDraw(rdram, ctx, runtime);
}

void face(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t chara, uint32_t other)
{
    const float dir[4] = {read<float>(rdram, other + kCharaPos) - read<float>(rdram, chara + kCharaPos), 0.0f,
                          read<float>(rdram, other + kCharaPos + 8u) - read<float>(rdram, chara + kCharaPos + 8u), 0.0f};
    if (dir[0] * dir[0] + dir[2] * dir[2] < 1.0f)
        return;
    write(rdram, g_block + kDirAt, dir);
    callGame(rdram, ctx, runtime, kSetDir, {chara, g_block + kDirAt});
}

void play(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t chara, uint32_t name)
{
    const float blend = ctx->f[12];
    ctx->f[12] = 0.2f;
    callGame(rdram, ctx, runtime, kPlayMotion, {chara, read<uint32_t>(rdram, chara + kCharaModel), name, 0u});
    ctx->f[12] = blend;
}

void end(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, bool here)
{
    const uint32_t speaker = g_speaker;
    g_on = false;
    g_closing = false;
    g_speaker = 0u;
    g_seen.store(0, std::memory_order_relaxed);
    if (!here)
        closeBox(rdram, ctx, runtime);
    else if (g_theirs.up)
        openBox(rdram, ctx, runtime, g_theirs); // the prompt that waited
    if (g_posed)
    {
        const uint32_t now = camera(rdram, ctx, runtime);
        if (now == g_camera && callGame(rdram, ctx, runtime, kCameraMode, {now}) == kTwoPeople)
        {
            if (here)
                aim(rdram, g_camera, g_fromAt, g_fromEye);
            callGame(rdram, ctx, runtime, kCameraPop, {});
        }
        if (here && !g_walking)
            play(rdram, ctx, runtime, speaker, g_block + kStandAt);
    }
    g_posed = false;
    g_walking = false;
    std::fprintf(stderr, "[story] talk over after %.1f s%s\n",
                 std::chrono::duration<float>(Clock::now() - g_since).count(), here ? "" : " (the field was left)");
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_block = runtime.guestCalloc(1, kBlockBytes, 64u);
    if (g_block == 0u)
    {
        std::fprintf(stderr, "[rg] companions have no room to talk\n");
        return;
    }
    uint8_t *const rdram = runtime.memory().getRDRAM();
    write(rdram, g_block + kTalkAt, kTalkMotion);
    write(rdram, g_block + kStandAt, kStandMotion);
    if (!rg::timing::hookFunction(runtime, kMesShowText, &showText, g_showText) ||
        !rg::timing::hookFunction(runtime, kMesClose, &closeText, g_closeText))
    {
        std::fprintf(stderr, "[rg] the field's prompts may take a companion's place in the box\n");
    }
    if (!rg::timing::hookFunction(runtime, kTwoFollow, &twoFollow, g_twoFollow) ||
        !rg::timing::hookFunction(runtime, kCompassDraw, &compassDraw, g_compassDraw))
    {
        std::fprintf(stderr, "[rg] a companion's talk keeps the game's camera or compass\n");
    }
}

rg::traveltalk::Moment moment(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    rg::traveltalk::Moment now;
    const uint32_t progress = read<uint32_t>(rdram, callGame(rdram, ctx, runtime, kGetDataMgr, {}) + 0x10u);
    if (progress != 0u)
    {
        now.chapter = read<int16_t>(rdram, progress + 8u);
        now.step = static_cast<int32_t>(callGame(rdram, ctx, runtime, kProgressValueGet,
                                                 {progress, static_cast<uint32_t>(now.chapter), 0u}));
    }
    // The Key Pieces held (chapter 8), asked for as SaveHeaderBuild does (0x3E5858).
    if (const uint32_t party = read<uint32_t>(rdram, kPartyAt);
        party != 0u && now.chapter == rg::traveltalk::kPieceChapter)
    {
        for (uint32_t i = 0u; i < 3u; ++i)
            if (callGame(rdram, ctx, runtime, kHasItemInCategory, {party, kFirstKeyPiece + i, 3u, 0u}) != 0u)
                now.pieces |= 1 << i;
    }
    // Tests: RG_TALK_AT=chapter,step plays another moment's lines.
    static const char *const at = std::getenv("RG_TALK_AT");
    if (at != nullptr)
    {
        static bool told = false;
        for (int c = 1; c <= 13 && progress != 0u && !told; ++c)
            std::fprintf(stderr, "[story] chapter %d stands at %d\n", c,
                         static_cast<int32_t>(callGame(rdram, ctx, runtime, kProgressValueGet,
                                                       {progress, static_cast<uint32_t>(c), 0u})));
        told = true;
        std::sscanf(at, "%d,%d", &now.chapter, &now.step);
    }
    return now;
}

bool start(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, Hold hold, bool aboard, int planet)
{
    const uint32_t party = read<uint32_t>(rdram, kPartyAt);
    if (g_block == 0u || g_on || party == 0u || rg::traveltalk::tableFor(hold).count == 0u)
        return false;

    const rg::traveltalk::Moment now = moment(rdram, ctx, runtime);
    // Waiting for the helm names it only where the story's goal is known to need the ship
    // (or is on another planet); staying away from the goal's planet says no goal's words.
    const rg::traveltalk::Goal goal = rg::traveltalk::goalFrom(now, planet);
    const rg::traveltalk::Table table = rg::traveltalk::tableFor(hold, goal);
    const rg::traveltalk::Moment said = rg::traveltalk::wordsAt(hold, goal, now);
    const int chapter = said.chapter, step = said.step;

    const int leaderId = read<int16_t>(rdram, party + kPartyLeader);
    const bool toJaster = gameText(rdram, nameOf(rdram, ctx, runtime, leaderId)) == "Jaster";
    struct Voice
    {
        uint32_t name;
        uint32_t chara;
        const Line *line;
    };
    std::vector<Voice> voices;
    for (int i = 0; i < std::min<int>(read<int16_t>(rdram, party + kPartyCount), 8); ++i)
    {
        const int id = read<int16_t>(rdram, party + kPartyIds + 2u * static_cast<uint32_t>(i));
        if (id < 0 || id == leaderId)
            continue;
        const uint32_t name = nameOf(rdram, ctx, runtime, id);
        if (const Line *line = rg::traveltalk::lineFor(table, gameText(rdram, name), chapter, step, toJaster, aboard))
            voices.push_back({name, rg::fieldpace::member(rdram, id), line});
    }
    // The one it concerns first; asked again in the same moment, the next.
    std::stable_sort(voices.begin(), voices.end(),
                     [](const Voice &a, const Voice &b) { return (a.line->chapter != 0) > (b.line->chapter != 0); });
    const int when = (chapter * 1000 + step) * 8 + static_cast<int>(hold) * 2 + (aboard ? 1 : 0);
    g_asked = when == g_askedWhen ? g_asked + 1 : 0;
    g_askedWhen = when;
    // Nobody to say it: the words alone (every table ends with one said by nobody, anywhere).
    const Line *const alone = rg::traveltalk::lineFor(table, "", 0, 0, false, aboard);
    if (voices.empty() && alone == nullptr)
        return false;
    const Voice nobody{0u, 0u, alone};
    const Voice voice = voices.empty() ? nobody : voices[static_cast<size_t>(g_asked) % voices.size()];

    char text[kTextBytes] = {};
    std::snprintf(text, sizeof(text), "%s", voice.line->text);
    write(rdram, g_block, text);

    g_leader = rg::fieldpace::leader();
    g_speaker = voice.chara;
    float apart = -1.0f;
    if (g_leader != 0u && g_speaker != 0u)
        apart = std::hypot(read<float>(rdram, g_leader + kCharaPos) - read<float>(rdram, g_speaker + kCharaPos),
                           read<float>(rdram, g_leader + kCharaPos + 8u) - read<float>(rdram, g_speaker + kCharaPos + 8u));
    g_camera = camera(rdram, ctx, runtime);
    g_posed = apart > 1.0f && apart < kNear && g_camera != 0u;
    if (g_posed)
    {
        const int16_t record[16] = {read<int16_t>(rdram, g_leader + kCharaUnit),
                                    read<int16_t>(rdram, g_speaker + kCharaUnit)};
        write(rdram, g_block + kRecordAt, record);
        g_walking = apart > kWalkingUp;
        g_stoodAt = read<Vec>(rdram, g_speaker + kCharaPos);
        g_still = 0;
        face(rdram, ctx, runtime, g_leader, g_speaker);
        if (!g_walking)
            face(rdram, ctx, runtime, g_speaker, g_leader);
        g_fromAt = read<Vec>(rdram, g_camera + kCameraAt);
        g_fromEye = read<Vec>(rdram, g_camera + kCameraEye);
        std::vector<uint32_t> others;
        for (const Voice &other : voices)
            if (other.chara != 0u && other.chara != g_speaker)
                others.push_back(other.chara);
        g_face = kFace;
        for (const Stature &one : kStatures)
            if (gameText(rdram, voice.name) == one.who)
                g_face = one.face;
        frameShot(rdram, ctx, runtime, others);
        callGame(rdram, ctx, runtime, kCameraPushTwo, {g_block + kRecordAt});
        if (!g_walking)
            play(rdram, ctx, runtime, g_speaker, g_block + kTalkAt);
    }
    openBox(rdram, ctx, runtime, {true, g_block, voice.name, 3600u, -1.0f, -1.0f});

    g_played = 0.0f;
    g_begun = g_said = false;
    g_on = true;
    g_hold = true;
    g_pressed = false;
    g_down = true;
    g_since = g_lastFrame = Clock::now();
    g_seen.store(g_since.time_since_epoch().count(), std::memory_order_relaxed);
    std::fprintf(stderr, "[story] chapter %d step %d, %s%s: '%s' speaks, %.0f away%s, %zu could\n", chapter, step,
                 rg::traveltalk::nameOf(hold), aboard ? " (aboard)" : "", gameText(rdram, voice.name).c_str(),
                 static_cast<double>(apart), g_posed ? "" : " (box only)", voices.size());
    return true;
}

void frame(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_on)
        return;
    const auto now = Clock::now();
    if (now - g_lastFrame > kGone)
    {
        end(rdram, ctx, runtime, false);
        g_hold = false;
        return;
    }
    const float seconds = std::chrono::duration<float>(now - g_lastFrame).count();
    g_lastFrame = now;
    g_seen.store(now.time_since_epoch().count(), std::memory_order_relaxed);
    if (g_posed && g_walking)
    {
        // Standing now, or long enough waited: they turn to us and talk.
        const Vec at = read<Vec>(rdram, g_speaker + kCharaPos);
        g_still = std::hypot(at.x - g_stoodAt.x, at.z - g_stoodAt.z) < kStandsWithin ? g_still + 1 : 0;
        g_stoodAt = at;
        if (g_still >= kStandsFrames || now - g_since > kWalkMost)
        {
            g_walking = false;
            play(rdram, ctx, runtime, g_speaker, g_block + kTalkAt);
        }
    }
    if (g_posed)
    {
        if (!g_closing)
            keepFramed(rdram, ctx, runtime, seconds);
        face(rdram, ctx, runtime, g_leader, g_speaker);
        if (!g_walking)
            face(rdram, ctx, runtime, g_speaker, g_leader);
    }
    if (g_posed && !g_walking && !g_said)
    {
        const float played = read<float>(rdram, g_speaker + kCharaPlayed);
        g_begun = g_begun || (played > 0.1f && played < 0.6f && g_played <= played && now - g_since > kBlendIn);
        if (g_begun && (played > 0.96f || played < g_played - 0.5f))
        {
            g_said = true;
            play(rdram, ctx, runtime, g_speaker, g_block + kStandAt);
        }
        g_played = played;
    }
    static const bool probe = std::getenv("RG_TALK_AT") != nullptr;
    if (probe && g_speaker != 0u)
        std::fprintf(stderr, "[talk] %s frame %.2f gait %d a38 %d pos %.1f %.1f\n", gameText(rdram, g_speaker + kCharaMotion).c_str(),
                     static_cast<double>(read<float>(rdram, g_speaker + 0x3FCu)), read<int16_t>(rdram, g_speaker + 0xA34u),
                     read<int16_t>(rdram, g_speaker + 0xA38u), static_cast<double>(read<float>(rdram, g_speaker + kCharaPos)),
                     static_cast<double>(read<float>(rdram, g_speaker + kCharaPos + 8u)));
    const auto on = now - g_since;
    const bool pressed = g_pressed;
    g_pressed = false;
    if ((pressed && on > kLeast &&
         (on > kUntyped || callGame(rdram, ctx, runtime, kMesState, {}) == kMesAllShown)) ||
        on > kMost)
    {
        if (!g_closing)
        {
            g_closing = true;
            g_closed = now;
            closeBox(rdram, ctx, runtime);
        }
    }
    if (g_closing && (!g_posed || g_cut || now - g_closed > std::chrono::duration<float>(kGlideOut)))
        end(rdram, ctx, runtime, true);
}

bool talking()
{
    const int64_t seen = g_seen.load(std::memory_order_relaxed);
    return seen != 0 && Clock::now().time_since_epoch().count() - seen < Clock::duration(kGone).count();
}

void holdPad(uint8_t *report)
{
    if (!g_hold)
        return;
    // Active low: Circle 0x20 and Cross 0x40 of the second byte.
    const bool down = (report[3] & 0x60u) != 0x60u;
    if (down && !g_down)
        g_pressed = true;
    g_down = down;
    // A field left mid-talk (a battle) gives the pad back at once.
    if ((!g_on && !down) || (g_on && !talking()))
    {
        g_hold = false;
        return;
    }
    report[2] = report[3] = 0xFFu;
    std::memset(report + 4, 0x80, 4);
}

uint32_t motion(uint32_t chara, uint32_t name)
{
    return g_on && g_posed && !g_walking && chara == g_speaker && talking() ? g_block + (g_said ? kStandAt : kTalkAt) : name;
}

bool motionHeld(const uint8_t *rdram, uint32_t chara)
{
    const uint32_t name = (chara & 0x1FFFFFFFu) + kCharaMotion;
    const char *const held = g_said ? kStandMotion : kTalkMotion;
    return g_on && g_posed && !g_walking && chara == g_speaker && talking() && name + sizeof(kTalkMotion) <= PS2_RAM_SIZE &&
           std::memcmp(rdram + name, held, sizeof(kTalkMotion)) == 0;
}

} // namespace rg::companiontalk
