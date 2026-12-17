#include "field_pace.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "combo_routes.h"
#include "smooth_move.h"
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
// A sprinting follower further behind than kFollowGap runs faster, by up to kCatchUpBoost once
// kCatchUpRange further back (units on the ground; they follow some 26 to 35 behind).
constexpr float kFollowGap = 35.0f, kCatchUpRange = 40.0f, kCatchUpBoost = 0.35f;
// The character's clock (CharaGetEffectiveSpeedScale, 0x213DD0, which SceneObjsStep
// steps it by) is the same speed scale: its legs would whirl as if fast-forwarded. While
// sprinting it gets this much of the boost instead, so strides lengthen more than they
// quicken, as a sprinter's do.
constexpr uint32_t kEffectiveSpeedScale = 0x00213DD0u;
constexpr float kStrideBoost = 1.35f;
// A sprinter leans into the run: the character's pitch (+0x60; +0x64 its facing, +0x68
// its roll), which the game leaves at 0 for the party, tipped forward with the sprint.
constexpr uint32_t kCharaPitch = 0x60u;
constexpr float kSprintLean = 0.22f;
// And banks into turns (+0x68, its roll): radians per radian a second of turn, at most.
constexpr uint32_t kCharaRoll = 0x68u;
constexpr float kBankPerTurn = 0.06f, kMostBank = 0.22f, kBankSeconds = 0.15f;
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
    g_walking = g_field && g_sprintOn.load(std::memory_order_relaxed) && (toggles ? g_walkLatched : (buttons & kButtonL2) != 0u);
    // In battle too: R2 is free there (2026-11-07).
    g_sprintWanted = !g_walking && (buttons & kButtonR2) != 0u && g_sprintOn.load(std::memory_order_relaxed);
}

float eased(float share)
{
    return share * share * (3.0f - 2.0f * share);
}

// The party follows at the leader's pace: in the field, each other member's speed scale
// (+0x414, 1 as the game leaves it, the move and the clock alike) is the leader's sprint,
// and its clock the stride's share, as the leader's. Members are the party's ids (party at
// 0x483820, its count at +0x18C, its ids from +0x190, the leader's at +0x18E), each
// character's at +0xC.
constexpr uint32_t kParty = 0x00483820u;
constexpr uint32_t kPartyCount = 0x18Cu, kPartyLeader = 0x18Eu, kPartyIds = 0x190u;
[[maybe_unused]] constexpr uint32_t kCharaId = 0xCu;
constexpr uint32_t kCharaSpeedScale = 0x414u;
constexpr int kMostMembers = 8;

bool g_alliesFollow = std::getenv("RG_ALLIES_FOLLOW") == nullptr || *std::getenv("RG_ALLIES_FOLLOW") != '0';

// Each party member's character, as ActionMgrFindById last answered for its id.
uint32_t g_memberChara[kMostMembers] = {};
int16_t g_memberId[kMostMembers] = {-1, -1, -1, -1, -1, -1, -1, -1};

int memberSlot(const uint8_t *rdram, int32_t id)
{
    uint32_t party = 0u;
    int16_t count = 0;
    if (id < 0 || !readGuest(rdram, kParty, party) || party == 0u || !readGuest(rdram, party + kPartyCount, count))
    {
        return -1;
    }
    for (int i = 0; i < std::min<int>(count, kMostMembers); ++i)
    {
        int16_t member = -1;
        if (readGuest(rdram, party + kPartyIds + uint32_t(i) * 2u, member) && member == id)
        {
            return i;
        }
    }
    return -1;
}

bool follower(const uint8_t *rdram, uint32_t chara)
{
    uint32_t party = 0u;
    int16_t count = 0, leaderId = -1;
    if (!readGuest(rdram, kParty, party) || party == 0u || !readGuest(rdram, party + kPartyCount, count) ||
        !readGuest(rdram, party + kPartyLeader, leaderId))
    {
        return false;
    }
    for (int i = 0; i < std::min<int>(count, kMostMembers); ++i)
    {
        int16_t member = -1;
        if (g_memberChara[i] == chara && readGuest(rdram, party + kPartyIds + uint32_t(i) * 2u, member) &&
            member == g_memberId[i] && member != leaderId)
        {
            return true;
        }
    }
    return false;
}
// Their running is the AI's: AiMoveRunToTarget (0x2BE160) and AiMoveWalkOrRunToTarget
// (0x2BE310), (ai, &chara, target, direction), set the AI's speed scale (+0x280) each step
// from how far behind they are. While the leader sprints, a follower's is that times the
// sprint, after the game has set it.
constexpr uint32_t kAiRunTo = 0x002BE160u, kAiWalkOrRunTo = 0x002BE310u;
constexpr uint32_t kAiSpeedScale = 0x280u;
constexpr uint32_t kCharaMoveFlags = 0x568u;
constexpr uint64_t kMoveFlagMoving = 1u, kMoveFlagRunning = 2u;
PS2Runtime::RecompiledFunction g_aiRunTo = nullptr;
PS2Runtime::RecompiledFunction g_aiWalkOrRunTo = nullptr;
uint32_t g_aiChara = 0u;

void afterAiMove(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t ai)
{
    ai &= 0x1FFFFFFFu;
    if (g_sprint <= 0.0f || ai == 0u || ai + kAiSpeedScale + 4u > PS2_RAM_SIZE || !follower(rdram, g_aiChara))
    {
        return;
    }
    float scale = 0.0f;
    std::memcpy(&scale, rdram + ai + kAiSpeedScale, sizeof(scale));
    const float before = scale;
    // The sprint's pace comes once, from the character's own speed scale (+0x414, set each
    // frame in effectiveSpeedScale). Multiplying the AI's speed too made followers run at the
    // boost squared: they overshot the leader, the game's catch-up braked them, and they
    // surged and stalled every few frames (measured 2026-11-12: 0.1 to 2.4 a frame against
    // the leader's steady 3.15), which looked like lag.
    // Close behind, the game moves them at a jog (the move flag, 1, without the run's, 2,
    // at +0x568); at the sprint's pace that is a jog's legs over a run's ground, and they
    // looked to lag. Moving at all, they run.
    const uint32_t chara = g_aiChara & 0x1FFFFFFFu;
    uint64_t flags = 0u;
    if (chara != 0u && chara + kCharaMoveFlags + 8u <= PS2_RAM_SIZE && readGuest(rdram, chara + kCharaMoveFlags, flags) &&
        (flags & kMoveFlagMoving) != 0u && eased(g_sprint) > 0.5f)
    {
        flags |= kMoveFlagRunning;
        std::memcpy(rdram + chara + kCharaMoveFlags, &flags, sizeof(flags));
    }
    static const bool log = std::getenv("RG_ALLY_LOG") != nullptr;
    if (log)
    {
        static uint32_t first = 0u;
        static int n = 0;
        if (first == 0u)
        {
            first = g_aiChara;
        }
        if (g_aiChara == first && ++n % 4 == 0)
        {
            float x = 0, z = 0, lx = 0, lz = 0;
            readGuest(rdram, g_aiChara + 0x70u, x);
            readGuest(rdram, g_aiChara + 0x78u, z);
            readGuest(rdram, g_leader + 0x70u, lx);
            readGuest(rdram, g_leader + 0x78u, lz);
            std::printf("[ally] game %.2f -> %.2f, %.0f behind\n", before, scale, std::hypot(x - lx, z - lz));
        }
    }
}

template <PS2Runtime::RecompiledFunction *Original>
void aiMove(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t charaAt = getRegU32(ctx, 5) & 0x1FFFFFFFu;
    if (!g_alliesFollow || !g_field || g_sprint <= 0.0f || charaAt == 0u || charaAt + 4u > PS2_RAM_SIZE)
    {
        (*Original)(rdram, ctx, runtime);
        return;
    }
    uint32_t chara = 0u;
    std::memcpy(&chara, rdram + charaAt, sizeof(chara));
    g_aiChara = chara;
    rg::hooks::callThen(*Original, rdram, ctx, runtime, &afterAiMove, getRegU32(ctx, 4));
}

// A follower's facing (sine and cosine at +0x440 and +0x448, copied at +0x450 and +0x458)
// changes only on the AI's logic frames, every other frame, while the leader's changes every
// frame: running through a turn, an ally's body swung in 30 fps steps, "as if on a lower
// frame rate" (Dah; RG_ALLY_DUMP, 2026-11-12). On the frame the game turns it, the halfway
// facing is shown; the next frame, the game's own, before its next logic frame reads it.
constexpr uint32_t kFacing[4] = {0x440u, 0x448u, 0x450u, 0x458u};
struct Facing
{
    uint32_t chara = 0u;
    float shownSin = 0.0f, shownCos = 0.0f; // what was left in the record last frame
    float targetSin = 0.0f, targetCos = 0.0f;
    bool pending = false, known = false;
};
Facing g_facing[4];

void smoothFacing(uint8_t *rdram, uint32_t c)
{
    Facing *slot = nullptr;
    for (Facing &f : g_facing)
    {
        if (f.chara == c)
        {
            slot = &f;
            break;
        }
    }
    if (!slot)
    {
        for (Facing &f : g_facing)
        {
            if (f.chara == 0u)
            {
                slot = &f;
                break;
            }
        }
        if (!slot)
        {
            slot = &g_facing[0];
        }
        *slot = Facing{};
        slot->chara = c;
    }
    float s = 0.0f, k = 0.0f;
    readGuest(rdram, c + kFacing[0], s);
    readGuest(rdram, c + kFacing[1], k);
    const auto write = [&](float ws, float wk) {
        for (int i = 0; i < 4; i += 2)
        {
            std::memcpy(rdram + c + kFacing[i], &ws, sizeof(ws));
            std::memcpy(rdram + c + kFacing[i + 1], &wk, sizeof(wk));
        }
        slot->shownSin = ws;
        slot->shownCos = wk;
    };
    const bool gameTurned = !slot->known || s != slot->shownSin || k != slot->shownCos;
    if (gameTurned && slot->known)
    {
        // Halfway, on the unit circle; a turn of more than about a right angle is a new
        // heading (a stop, a reversal) and is taken at once.
        const float dot = s * slot->shownSin + k * slot->shownCos;
        if (dot > 0.7f)
        {
            float hs = s + slot->shownSin, hk = k + slot->shownCos;
            const float length = std::sqrt(hs * hs + hk * hk);
            if (length > 1e-4f)
            {
                slot->targetSin = s;
                slot->targetCos = k;
                slot->pending = true;
                write(hs / length, hk / length);
                return;
            }
        }
        slot->pending = false;
        slot->shownSin = s;
        slot->shownCos = k;
        return;
    }
    if (!slot->known)
    {
        slot->known = true;
        slot->shownSin = s;
        slot->shownCos = k;
        return;
    }
    if (slot->pending)
    {
        slot->pending = false;
        write(slot->targetSin, slot->targetCos);
    }
}

// The followers' speed scales last written here, the field's alone: a battle that starts
// mid-sprint would otherwise keep a follower at the sprint's speed (up to about 2.4x, its
// moves and its clock) for the whole fight, as nothing in battle writes it back.
struct WrittenSpeed
{
    uint32_t chara = 0u;
    float speed = 1.0f;
};
WrittenSpeed g_writtenSpeeds[8];

void writeFollowerSpeed(uint8_t *rdram, uint32_t chara, float speed)
{
    const uint32_t c = chara & 0x1FFFFFFFu;
    std::memcpy(rdram + c + kCharaSpeedScale, &speed, sizeof(speed));
    WrittenSpeed *slot = nullptr;
    for (WrittenSpeed &written : g_writtenSpeeds)
    {
        if (written.chara == c)
        {
            slot = &written;
            break;
        }
        if (slot == nullptr && written.chara == 0u)
            slot = &written;
    }
    if (slot == nullptr)
        slot = &g_writtenSpeeds[0];
    *slot = WrittenSpeed{c, speed};
}

// Out of the field: a follower's speed scale back to the game's 1, once, if it is still the
// one written here (anything the game set since is left alone).
void followerSpeedBack(uint8_t *rdram, uint32_t chara)
{
    const uint32_t c = chara & 0x1FFFFFFFu;
    for (WrittenSpeed &written : g_writtenSpeeds)
    {
        if (written.chara != c || c == 0u)
            continue;
        float now = 0.0f;
        if (written.speed != 1.0f && readGuest(rdram, c + kCharaSpeedScale, now) && now == written.speed)
        {
            const float one = 1.0f;
            std::memcpy(rdram + c + kCharaSpeedScale, &one, sizeof(one));
        }
        written = WrittenSpeed{};
    }
}

// The leader's clock while sprinting: the stride's boost, not the speed's.
void effectiveSpeedScale(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t chara = getRegU32(ctx, 4);
    if (!g_field && (chara & 0x1FFFFFFFu) + 0x420u <= PS2_RAM_SIZE)
        followerSpeedBack(rdram, chara);
    bool leader = g_sprint > 0.0f && chara == g_leader && g_leader != 0u;
    if (!leader && g_field && chara != g_leader && (chara & 3u) == 0u &&
        (chara & 0x1FFFFFFFu) + 0x420u <= PS2_RAM_SIZE && follower(rdram, chara & 0x1FFFFFFFu))
    {
        // Running, every frame: the AI sets its run only on the logic frames, and a
        // frame between with a jog's flags showed as a stutter in the stride.
        {
            const uint32_t c = chara & 0x1FFFFFFFu;
            uint64_t moveFlags = 0u;
            if (eased(g_sprint) > 0.5f && readGuest(rdram, c + kCharaMoveFlags, moveFlags) && (moveFlags & kMoveFlagMoving) != 0u)
            {
                moveFlags |= kMoveFlagRunning;
                std::memcpy(rdram + c + kCharaMoveFlags, &moveFlags, sizeof(moveFlags));
            }
            static const bool smooth = std::getenv("RG_ALLY_SMOOTH") == nullptr || *std::getenv("RG_ALLY_SMOOTH") != '0';
            if (smooth)
                smoothFacing(rdram, c);
        }
        // RG_ALLY_FRAMES: the first follower's place at each call, with the time, to see whether
        // it moves every frame or every other.
        static const bool frameLog = std::getenv("RG_ALLY_FRAMES") != nullptr;
        if (frameLog)
        {
            static uint32_t first = 0u;
            static int lines = 0;
            if (first == 0u)
            {
                first = chara;
            }
            if (chara == first && lines < 240 && g_sprint > 0.5f)
            {
                ++lines;
                float x = 0.0f, z = 0.0f, lx = 0.0f, lz = 0.0f;
                readGuest(rdram, (chara & 0x1FFFFFFFu) + 0x70u, x);
                readGuest(rdram, (chara & 0x1FFFFFFFu) + 0x78u, z);
                readGuest(rdram, (g_leader & 0x1FFFFFFFu) + 0x70u, lx);
                readGuest(rdram, (g_leader & 0x1FFFFFFFu) + 0x78u, lz);
                const auto now = std::chrono::steady_clock::now().time_since_epoch();
                std::fprintf(stderr, "[allyframe] %lld ally %.2f %.2f leader %.2f %.2f sprint %.2f\n",
                             static_cast<long long>(std::chrono::duration_cast<std::chrono::microseconds>(now).count()),
                             x, z, lx, lz, g_sprint);
                // RG_ALLY_DUMP: both records' first 0x800 bytes, to find what changes at half rate.
                static const bool dump = std::getenv("RG_ALLY_DUMP") != nullptr;
                for (const uint32_t who : {chara & 0x1FFFFFFFu, g_leader & 0x1FFFFFFFu})
                {
                    if (!dump || who + 0x800u > PS2_RAM_SIZE)
                        continue;
                    static char text[16 + 0x200 * 9 + 2];
                    size_t at = static_cast<size_t>(std::snprintf(text, sizeof(text), "[allydump] %s",
                                                                  who == (g_leader & 0x1FFFFFFFu) ? "L" : "A"));
                    static const char hex[] = "0123456789abcdef";
                    for (uint32_t i = 0; i < 0x800u; i += 4u)
                    {
                        uint32_t v = 0u;
                        std::memcpy(&v, rdram + who + i, 4u);
                        text[at++] = ' ';
                        for (int s = 28; s >= 0; s -= 4)
                            text[at++] = hex[(v >> s) & 0xFu];
                    }
                    text[at++] = '\n';
                    std::fwrite(text, 1, at, stderr);
                }
                if (lines == 240)
                {
                    std::fflush(stderr);
                }
            }
        }
        // Their speed each step: the leader's sprint, or the game's 1 again.
        float speed = 1.0f + (g_sprintBoost - 1.0f) * eased(g_sprint);
        // Catching up: at the same boost a follower ran 2.9 a frame to the sprinting leader's
        // 3.15, and set off ten frames late, so the gap grew from 26 to 69 (RG_ALLY_FRAMES,
        // 2026-11-12). Past the usual following distance it runs up to a third faster, more
        // the further behind it is.
        if (g_sprint > 0.0f && g_leader != 0u)
        {
            float ax = 0.0f, az = 0.0f, lx = 0.0f, lz = 0.0f;
            readGuest(rdram, (chara & 0x1FFFFFFFu) + 0x70u, ax);
            readGuest(rdram, (chara & 0x1FFFFFFFu) + 0x78u, az);
            readGuest(rdram, (g_leader & 0x1FFFFFFFu) + 0x70u, lx);
            readGuest(rdram, (g_leader & 0x1FFFFFFFu) + 0x78u, lz);
            const float behind = std::clamp((std::hypot(ax - lx, az - lz) - kFollowGap) / kCatchUpRange, 0.0f, 1.0f);
            speed *= 1.0f + kCatchUpBoost * behind * eased(g_sprint);
        }
        if (!g_alliesFollow)
        {
            writeFollowerSpeed(rdram, chara, 1.0f);
            g_effectiveSpeedScale(rdram, ctx, runtime);
            return;
        }
        writeFollowerSpeed(rdram, chara, speed);
        static const bool log = std::getenv("RG_SPRINT_LOG") != nullptr;
        if (log && g_leader != 0u)
        {
            static auto last = std::chrono::steady_clock::now();
            const auto now = std::chrono::steady_clock::now();
            if (now - last > std::chrono::milliseconds(700))
            {
                last = now;
                float ax = 0, az = 0, lx = 0, lz = 0;
                readGuest(rdram, (chara & 0x1FFFFFFFu) + 0x70u, ax);
                readGuest(rdram, (chara & 0x1FFFFFFFu) + 0x78u, az);
                readGuest(rdram, g_leader + 0x70u, lx);
                readGuest(rdram, g_leader + 0x78u, lz);
                std::printf("[sprint] ally %.0f behind, sprint %.2f\n", std::hypot(ax - lx, az - lz), g_sprint);
            }
        }
        leader = g_sprint > 0.0f;
    }
    if (!leader)
    {
        uint32_t name = 0u;
        float at = 0.0f;
        const uint32_t c = chara & 0x1FFFFFFFu;
        if (!g_field && c != 0u && chara == rg::smoothmove::leader() && readGuest(rdram, c + 0x404u, name) &&
            readGuest(rdram, c + 0x3FCu, at) && (name &= 0x1FFFFFFFu) != 0u && name + 24u <= PS2_RAM_SIZE)
        {
            char motion[25] = {};
            std::memcpy(motion, rdram + name, 24u);
            const float pace = rg::comboroutes::attackPace(motion, at) * rg::smoothmove::attackRush();
            if (pace != 1.0f)
            {
                rg::hooks::callThen(
                    g_effectiveSpeedScale, rdram, ctx, runtime,
                    [](uint8_t *, R5900Context *cpu, PS2Runtime *, uint32_t percent) {
                        cpu->f[0] *= static_cast<float>(percent) / 100.0f;
                    },
                    static_cast<uint32_t>(pace * 100.0f + 0.5f));
                return;
            }
        }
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

// data: the id, and 0x10000 when it is the locked target's; the slot in the party above.
void afterFind(uint8_t *, R5900Context *ctx, PS2Runtime *, uint32_t data)
{
    const uint32_t found = getRegU32(ctx, 2) & 0x1FFFFFFFu;
    const int32_t id = static_cast<int16_t>(data & 0xFFFFu);
    if (data & 0x10000u)
    {
        g_target = found;
        g_targetId = id;
    }
    const int slot = static_cast<int>((data >> 20) & 0xFu) - 1;
    if (slot >= 0 && slot < kMostMembers)
    {
        g_memberChara[slot] = found;
        g_memberId[slot] = static_cast<int16_t>(id);
    }
}

void findById(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    int32_t locked = -1;
    readGuest(rdram, kLockedTarget, locked);
    const int32_t id = static_cast<int32_t>(getRegU32(ctx, 5));
    const bool target = g_lockFace && locked >= 0 && id == locked;
    const int slot = memberSlot(rdram, id);
    if (!target && slot < 0)
    {
        g_findById(rdram, ctx, runtime);
        return;
    }
    const uint32_t data = (static_cast<uint32_t>(id) & 0xFFFFu) | (target ? 0x10000u : 0u) |
                          (static_cast<uint32_t>(slot + 1) << 20);
    rg::hooks::callThen(g_findById, rdram, ctx, runtime, &afterFind, data);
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

// The lock-on marker (the cursor model TargetMngDraw1 sets over the target) drawn larger
// in battle, so it reads at a glance: ModelSetScale (0x150FF0, a1 the scale) from there,
// and lifted by as much so it stays above the target. RG_LOCK_MARKER=1 for the game's size.
constexpr uint32_t kModelSetScale = 0x00150FF0u, kModelSetPos = 0x00151110u;
constexpr uint32_t kMarkerScaleReturn = 0x0031F2B4u, kMarkerPosReturn = 0x0031F1DCu;
constexpr float kMarkerGrow = 1.9f, kMarkerLift = 8.0f;
PS2Runtime::RecompiledFunction g_modelSetScale = nullptr;
PS2Runtime::RecompiledFunction g_modelSetPos = nullptr;
bool g_bigMarker = true;

bool battleNow(const uint8_t *rdram)
{
    uint8_t battle = 0u;
    readGuest(rdram, kInBattle, battle);
    return battle != 0u;
}

void modelSetScale(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t at = getRegU32(ctx, 5) & 0x1FFFFFFFu;
    if (!g_bigMarker || getRegU32(ctx, 31) != kMarkerScaleReturn || !battleNow(rdram) || at == 0u ||
        at + 12u > PS2_RAM_SIZE)
    {
        g_modelSetScale(rdram, ctx, runtime);
        return;
    }
    float scale[3];
    std::memcpy(scale, rdram + at, sizeof(scale));
    static const bool log = std::getenv("RG_LOCK_LOG") != nullptr;
    if (log)
    {
        static int count = 0;
        if (++count % 120 == 1)
        {
            std::fprintf(stderr, "[lock] marker scale %.2f %.2f %.2f, grown\n", scale[0], scale[1], scale[2]);
        }
    }
    for (float &s : scale)
    {
        s *= kMarkerGrow;
    }
    std::memcpy(rdram + at, scale, sizeof(scale));
    g_modelSetScale(rdram, ctx, runtime);
}

void modelSetPos(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t at = getRegU32(ctx, 5) & 0x1FFFFFFFu;
    if (g_bigMarker && getRegU32(ctx, 31) == kMarkerPosReturn && battleNow(rdram) && at != 0u &&
        at + 8u <= PS2_RAM_SIZE)
    {
        float y = 0.0f;
        std::memcpy(&y, rdram + at + 4u, sizeof(y));
        y += kMarkerLift;
        std::memcpy(rdram + at + 4u, &y, sizeof(y));
    }
    g_modelSetPos(rdram, ctx, runtime);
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
        // In battle the sprint is back twice as soon, so it flows on after a blow.
        g_sprint = sprinting ? std::min(1.0f, g_sprint + seconds / (g_field ? kSpeedUpSeconds : 0.5f * kSpeedUpSeconds))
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
        // Banking into a turn: the roll follows how fast the facing turns, eased, as a
        // runner leans into a curve; more the faster the sprint.
        {
            static float lastYaw = 0.0f, bank = 0.0f;
            float yaw = 0.0f;
            readGuest(rdram, chara + 0x64u, yaw);
            float turn = yaw - lastYaw;
            while (turn > 3.14159265f)
            {
                turn -= 6.2831853f;
            }
            while (turn < -3.14159265f)
            {
                turn += 6.2831853f;
            }
            lastYaw = yaw;
            const float rate = seconds > 0.0f ? turn / seconds : 0.0f;
            const float wanted = std::clamp(-rate * kBankPerTurn, -kMostBank, kMostBank) * eased(g_sprint);
            bank += (wanted - bank) * std::min(1.0f, seconds / kBankSeconds);
            if (g_sprint > 0.0f || std::fabs(bank) > 0.001f)
            {
                std::memcpy(rdram + ((chara + kCharaRoll) & 0x1FFFFFFFu), &bank, sizeof(bank));
            }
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
    if (player && g_field && length > 0.001f && g_sprintOn.load(std::memory_order_relaxed))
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
    if (!rg::timing::hookFunction(runtime, kAiRunTo, &aiMove<&g_aiRunTo>, g_aiRunTo) ||
        !rg::timing::hookFunction(runtime, kAiWalkOrRunTo, &aiMove<&g_aiWalkOrRunTo>, g_aiWalkOrRunTo))
    {
        std::fprintf(stderr, "[rg] the party doesn't sprint with the leader\n");
    }
    g_bigMarker = std::getenv("RG_LOCK_MARKER") == nullptr;
    if (!rg::timing::hookFunction(runtime, kModelSetScale, &modelSetScale, g_modelSetScale) ||
        !rg::timing::hookFunction(runtime, kModelSetPos, &modelSetPos, g_modelSetPos))
    {
        std::fprintf(stderr, "[rg] the lock-on marker keeps its size\n");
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

uint32_t member(const uint8_t *rdram, int id)
{
    const int slot = memberSlot(rdram, id);
    return slot >= 0 && g_memberId[slot] == id ? g_memberChara[slot] : 0u;
}

bool sprintEnabled()
{
    return g_sprintOn.load(std::memory_order_relaxed);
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
