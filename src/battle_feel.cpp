#include "battle_feel.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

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

// The dodge (Dah 2026-12-05: Circle is Jump, so R1 + a direction). In battle (game mode
// 7, at 0x4B51A0), R1 (guard) held with the stick pushed out, or R1 pressed with the
// stick already out, dodges that way, taken against where the leader faced when it was
// pressed (+0x440, held while the dodge waits its turn), or the locked enemy (+0x470):
// - sideways, the fighter's own battle step ("1ステ左/右", "2..." with the second weapon
//   set) started by CharaPlayMotion (0x212590: a0 the character, a1 its +0x3F4, a2 the
//   name, which it looks up at once, so a stack buffer does; a3 0, f12 the blend speed),
//   the first motion the game asks for meanwhile swapped for the step (the game applies
//   a motion through its own calls) and the rest dropped, so the step plays through once
//   (a hit ends the dodge), carried along through the movement the motions add
//   (CharaAddActMove, 0x238740: a0 the character, a1 the vector, moved with collision),
//   still facing the same way; at its end the motion the game last asked for (or the
//   battle stance) is played, or the leader would stay in the step's last pose;
// - back, the fighter's backflip ("1ばく宙"), played the same way;
// - forward, the game's own lunge attack (below). The leader's move
// word (CharaSetFlags, 0x212470: a0 the character, a1 the 64-bit word, from
// PlayerControlUpdate at 0x1FD340) loses its movement, attacks, jump and R1's guard
// meanwhile, and the guard stays off until R1 is let go. If the step's own movement goes
// against the stick (the side names the other way round), the sides are swapped.
constexpr uint32_t kScePadRead = 0x0012B800u;
constexpr uint32_t kGameMode = 0x004B51A0u;
constexpr uint32_t kModeBattle = 7u;
constexpr uint8_t kR1 = 0x08u;
constexpr uint32_t kSetFlags = 0x00212470u;
constexpr uint32_t kSetFlagsFromControl = 0x001FD340u;
constexpr uint32_t kAddActMove = 0x00238740u;
constexpr uint32_t kPlayMotion = 0x00212590u;
constexpr uint32_t kMotionBank = 0x3F4u;
constexpr uint32_t kMotionName = 0x404u;
constexpr uint32_t kPos = 0x70u;
constexpr uint32_t kFacing = 0x440u;
constexpr uint32_t kAim = 0x470u;
constexpr uint64_t kLockOn = 0x40000000ull;
constexpr uint64_t kMoving = 0x3ull;
constexpr uint64_t kGuard = 1ull << 32;
// Held off during the step: STEP, JUMP, ACTION; ATTACK_1/2/3,
// ACCUME, BALKAN and GUARD above.
constexpr uint64_t kHeldOff = 0x80000000ull | 0x10000ull | 0x2000ull |
                              ((0x00800000ull | 0x01000000ull | 0x02000000ull | 0x00400000ull | 0x10000000ull | 1ull)
                               << 32);
// Dah 2026-12-05 again: "way too far, too suddenly, too harshly", a dodge should feel
// natural: the side step now carries 0.7 m on top of the step's own 60 cm, eased in and
// out over most of the step (measured about 1.3-1.5 m in all). Back is the fighter's backflip (below) and forward the game's
// own lunge attack (each fighter's "ステップ攻撃", with whatever weapon), asked for through
// the move word: ATTACK_1|LOCKON|MOVE_CHR_F for a few frames.
constexpr float kDodgeDistance = 70.0f;  // centimetres, on top of the step's own 60
constexpr float kDodgeSeconds = 0.55f;
constexpr float kMoveSeconds = 0.42f;    // the distance covered in this, the rest the step's finish
constexpr float kDodgeEvery = 0.5f;     // seconds from one dodge to the next
constexpr float kAskSeconds = 0.10f;     // how long the lunge is asked for
// The backflip: every fighter's "1ばく宙" (the game's own needs STEP in the allowed word,
// which the battle stance masks), played like the side step. Played this way its launch
// is not applied (measured: no travel, no height), so it is carried back 1.8 m with a
// 50 cm arc over its flight (measured about 1.2 m and 40 cm, collisions and blends).
constexpr float kFlipSeconds = 0.75f;
constexpr float kFlipDistance = 180.0f;
constexpr float kFlipHeight = 50.0f;
constexpr float kFlipAirSeconds = 0.5f;
float g_flipRise = 0.0f;
constexpr uint64_t kAskForward = (0x00800000ull << 32) | kLockOn | 0x200ull;  // ATTACK_1, MOVE_CHR_F
constexpr uint64_t kMoveBits = 0x3ull | 0x4ull | 0x780ull;                     // speeds, stop, the four ways
constexpr float kStickOut = 0.5f, kStickIn = 0.3f; // a lighter push counts (Dah: "had to consciously push")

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
PS2Runtime::RecompiledFunction g_playMotion = nullptr;
std::atomic<bool> g_dodge{true};
std::atomic<bool> g_hitStop{true};
bool g_r1Held = false;
bool g_stickWasIn = true;
bool g_guardOff = false;        // R1's guard kept off until R1 is let go
bool g_dodgeAsked = false;      // from the pad, started at the next CharaSetFlags
Clock::time_point g_dodgeAskedAt{};
Clock::time_point g_dodgeStart{};
Clock::time_point g_dodgeUntil{};
Clock::time_point g_nextDodge{};
float g_dodgeDone = 0.0f;        // of the share of the distance
float g_way[2] = {0.0f, 0.0f};   // the step's way, in the world
float g_face[3] = {0.0f, 0.0f, 1.0f};
float g_lastFacing[3] = {0.0f, 0.0f, 1.0f};
bool g_lockedDodge = false;
char g_gameStep = 0;             // the side of a step the game itself just started ('L', 'R')
Clock::time_point g_gameStepAt{};
uint64_t g_ask = 0u;            // the backflip's or lunge's command, or 0 for the side step
Clock::time_point g_askUntil{};
bool g_sideStep = false, g_leftStep = false;
bool g_flip = false;             // the backflip, played like the side step
bool g_checkedSide = false;
bool g_sidesSwapped = false;
bool g_ours = false;             // our own CharaPlayMotion call
bool g_stepCommitted = false;    // the game's own call has started the step
// The motion names are handed over the way the game does it, in a buffer on the stack
// below the call (memory from the guest heap did not hold: the block was handed out again).
char g_stepText[16] = {};        // the step's name
// The motion the game last asked for during the dodge, played when the dodge ends: the
// game asks only when its state changes, so without it the leader stays in the dodge's
// last pose (and the next lunge is not taken).
char g_restoreText[16] = {};
bool g_haveRestore = false;
bool g_wasDodging = false;
int g_moves = 0;                 // CharaAddActMove calls in this step (the log)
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

// The side step under way (the backflip and the lunge are the game's own).
bool dodging(Clock::time_point now)
{
    return now < g_dodgeUntil;
}

bool asking(Clock::time_point now)
{
    return g_ask != 0u && now < g_askUntil;
}

// Where a name goes for a call made at this stack pointer: below the caller's frame and
// above the 0x400 callGame (or swapMotion) leaves for the callee's.
uint32_t nameSlot(uint32_t sp)
{
    return (sp - 0x100u) & ~0xFu;
}

// CharaPlayMotion with a name of ours.
void playNamed(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t chara, uint32_t bank,
               const char (&text)[16], float blend)
{
    const uint32_t at = nameSlot(getRegU32(ctx, 29));
    std::memcpy(rdram + (at & 0x1FFFFFFFu), text, sizeof(text));
    R5900Context call = *ctx;
    call.f[12] = blend;
    g_ours = true;
    callGame(rdram, &call, runtime, kPlayMotion, {chara, bank, at, 0u});
    g_ours = false;
}

// Starts the step's motion: way 'F', 'B', 'L' or 'R'.
void playStep(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t leader, char way)
{
    uint32_t name = 0u, bank = 0u;
    char set = '1';
    if (read(rdram, leader + kMotionName, name) && name != 0u)
        read(rdram, name, set);
    if (set != '1' && set != '2')
        set = '1';
    if (!read(rdram, leader + kMotionBank, bank))
        return;
    char text[16] = {};
    if (way == 'B')
        std::snprintf(text, sizeof(text), "%c\x82\xCE\x82\xAD\x92\x88", set); // the backflip, "1ばく宙"
    else
    {
        const char *word = way == 'F' ? "\x91\x4F" : way == 'L' ? "\x8D\xB6" : "\x89\x45";
        std::snprintf(text, sizeof(text), "%c\x83\x58\x83\x65%s", set, word);
    }
    std::memcpy(g_stepText, text, sizeof(text));
    playNamed(rdram, ctx, runtime, leader, bank, g_stepText, 0.2f);
}

char sideName(bool left)
{
    return (left != g_sidesSwapped) ? 'L' : 'R';
}

void startDodge(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t leader, bool lockedOn,
                Clock::time_point now)
{
    float stick[2] = {}, pos[3] = {}, aim[3] = {};
    if (!rg::smoothmove::stickWorld(stick) || !read(rdram, leader + kPos, pos))
        return;
    // Not in the victory pose ("1勝利"), which still counts as battle.
    char playingNow[16] = {};
    uint32_t playingAt = 0u;
    if (read(rdram, leader + kMotionName, playingAt) && playingAt != 0u &&
        (playingAt & 0x1FFFFFFFu) + sizeof(playingNow) < PS2_RAM_SIZE)
        std::memcpy(playingNow, rdram + (playingAt & 0x1FFFFFFFu), sizeof(playingNow) - 1);
    // Battle motions carry the weapon set first ('1' or '2'); field ones ("立ち") do not, and
    // have no steps: the battle is over. Not in the battle's opening either ("1戦入"): a
    // dodge there left the leader without the game's motions for the whole battle.
    if (std::string_view(playingNow).find("\x8F\x9F\x97\x98") != std::string_view::npos ||
        std::string_view(playingNow).find("\x90\xED\x93\xFC") != std::string_view::npos ||
        (playingNow[0] != '1' && playingNow[0] != '2'))
        return;
    const float length = std::hypot(stick[0], stick[1]);
    if (length < 0.1f)
        return;
    const float x = stick[0] / length, z = stick[1] / length;
    float fx = g_lastFacing[0], fz = g_lastFacing[2];
    if (lockedOn && read(rdram, leader + kAim, aim) && std::hypot(aim[0] - pos[0], aim[2] - pos[2]) > 1.0f)
    {
        fx = aim[0] - pos[0];
        fz = aim[2] - pos[2];
    }
    const float facingLength = std::hypot(fx, fz);
    if (facingLength < 0.001f)
        return;
    fx /= facingLength;
    fz /= facingLength;
    const float ahead = fx * x + fz * z;
    const float side = fx * z - fz * x;
    char way = 'F';
    g_sideStep = false;
    if (ahead > 0.7f)
    {
        g_way[0] = fx, g_way[1] = fz;
    }
    else if (ahead < -0.7f)
    {
        way = 'B';
        g_way[0] = -fx, g_way[1] = -fz;
    }
    else
    {
        g_sideStep = true;
        g_leftStep = side > 0.0f;
        // R1 + stick while locked on starts the game's own guard step first: its side name
        // is the right one for this way.
        if (g_gameStep != 0 && now - g_gameStepAt < std::chrono::milliseconds(120))
        {
            if (sideName(g_leftStep) != g_gameStep)
            {
                g_sidesSwapped = !g_sidesSwapped;
                std::fprintf(stderr, "[dodge] side names follow the game's step\n");
            }
        }
        g_gameStep = 0;
        way = sideName(g_leftStep);
        // Square to the facing, on the stick's side.
        const float sx = side > 0.0f ? -fz : fz, sz = side > 0.0f ? fx : -fx;
        g_way[0] = sx, g_way[1] = sz;
    }
    g_face[0] = fx, g_face[1] = 0.0f, g_face[2] = fz;
    g_lockedDodge = lockedOn;
    g_nextDodge = now + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(kDodgeEvery));
    if (way == 'F')
    {
        // The game's own lunge: asked for in the move word, nothing carried.
        g_ask = kAskForward;
        g_askUntil = now + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(kAskSeconds));
        std::fprintf(stderr, "[dodge] t %.3f %c locked %d pos %.0f %.0f (the game's own)\n",
                     std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(), way,
                     lockedOn ? 1 : 0, pos[0], pos[2]);
        return;
    }
    g_ask = 0u;
    g_checkedSide = !g_sideStep;
    g_dodgeDone = 0.0f;
    g_moves = 0;
    g_dodgeStart = now;
    g_stepCommitted = false;
    g_flip = way == 'B';
    // Back to the battle stance at the end unless the game asks for something meanwhile.
    std::memset(g_restoreText, 0, sizeof(g_restoreText));
    std::snprintf(g_restoreText, sizeof(g_restoreText), "%c\x90\xED\x97\xA7\x82\xBF",
                  playingNow[0] == '2' ? '2' : '1');
    g_haveRestore = true;
    g_flipRise = 0.0f;
    g_dodgeUntil = now + std::chrono::duration_cast<Clock::duration>(
                             std::chrono::duration<float>(g_flip ? kFlipSeconds : kDodgeSeconds));
    playStep(rdram, ctx, runtime, leader, way);
    uint32_t playing = 0u;
    char now_[12] = {};
    if (read(rdram, leader + kMotionName, playing) && playing != 0u)
        std::memcpy(now_, rdram + (playing & 0x1FFFFFFFu), sizeof(now_) - 1);
    std::fprintf(stderr, "[dodge] t %.3f %c locked %d pos %.0f %.0f way %.2f %.2f playing %s\n", std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(), way, lockedOn ? 1 : 0,
                 pos[0], pos[2], g_way[0], g_way[1], now_);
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
        const uint64_t original = word;
        if (!battle)
        {
            g_dodgeUntil = {};
            g_dodgeAsked = false;
            g_ask = 0u;
        }
        // Asked for: held until the leader may move (the last frame's allowed word,
        // +0x570, has the stick's movement in it), at most 0.6 s, so a dodge pressed
        // during a swing comes out as the swing lets go.
        if (g_dodgeAsked)
        {
            uint64_t allowed = 0u;
            read(rdram, chara + 0x570u, allowed);
            if (dodging(now) || now - g_dodgeAskedAt > std::chrono::milliseconds(600))
                g_dodgeAsked = false;
            else if ((allowed & kMoving) != 0u)
            {
                g_dodgeAsked = false;
                startDodge(rdram, ctx, runtime, chara, (word & kLockOn) != 0u, now);
            }
        }
        if (g_wasDodging && !dodging(now) && g_haveRestore && battle)
        {
            uint32_t bank = 0u;
            if (read(rdram, chara + kMotionBank, bank))
            {
                playNamed(rdram, ctx, runtime, chara, bank, g_restoreText, 0.15f);
            }
            g_haveRestore = false;
        }
        g_wasDodging = dodging(now);
        if (g_dodgeAsked || g_guardOff)
            word &= ~kGuard;
        if (battle && asking(now))
            word = (word & ~(kHeldOff | kMoveBits)) | g_ask;
        if (dodging(now))
        {
            word &= ~kHeldOff;
            if (!g_lockedDodge)
                std::memcpy(rdram + ((chara + kFacing) & 0x1FFFFFFFu), g_face, sizeof(g_face));
        }
        else if (g_dodgeAsked && (word & kLockOn) == 0u)
        {
            // Waiting for its turn: the leader would turn to the stick meanwhile and every
            // dodge would come out forward. The facing from the press is kept.
            std::memcpy(rdram + ((chara + kFacing) & 0x1FFFFFFFu), g_lastFacing, sizeof(g_lastFacing));
        }
        else
            read(rdram, chara + kFacing, g_lastFacing);
        if (word != original)
            ctx->r[5] = _mm_set_epi64x(_mm_extract_epi64(ctx->r[5], 1), static_cast<int64_t>(word));
    }
    g_setFlags(rdram, ctx, runtime);
}

// Every other motion held off the leader while the step plays.
void playMotion(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    static const bool log = std::getenv("RG_MOTION_LOG") != nullptr;
    if (log && getRegU32(ctx, 4) == rg::smoothmove::leader())
    {
        char name[16] = {};
        const uint32_t at = getRegU32(ctx, 6) & 0x1FFFFFFFu;
        if (at != 0u && at + sizeof(name) < PS2_RAM_SIZE)
            std::memcpy(name, rdram + at, sizeof(name) - 1);
        std::fprintf(stderr, "[motion] %s from %08X%s\n", name, getRegU32(ctx, 31),
                     g_ours ? " (dodge)" : dodging(Clock::now()) ? " held off" : "");
    }
    if (!g_ours && !dodging(Clock::now()) && getRegU32(ctx, 4) == rg::smoothmove::leader())
    {
        char name[8] = {};
        const uint32_t at = getRegU32(ctx, 6) & 0x1FFFFFFFu;
        if (at != 0u && at + sizeof(name) < PS2_RAM_SIZE)
            std::memcpy(name, rdram + at, sizeof(name) - 1);
        if (std::memcmp(name + 1, "\x83\x58\x83\x65", 4) == 0)
        {
            g_gameStep = std::memcmp(name + 5, "\x8D\xB6", 2) == 0 ? 'L' : std::memcmp(name + 5, "\x89\x45", 2) == 0 ? 'R' : 0;
            g_gameStepAt = Clock::now();
        }
    }
    // The game's own motion for the leader during the step: the step in its place
    // (the game applies a motion through its own calls), unless the leader is hit, which
    // ends the dodge.
    if (!g_ours && dodging(Clock::now()) && getRegU32(ctx, 4) == rg::smoothmove::leader())
    {
        char name[16] = {};
        const uint32_t at = getRegU32(ctx, 6) & 0x1FFFFFFFu;
        if (at != 0u && at + sizeof(name) < PS2_RAM_SIZE)
            std::memcpy(name, rdram + at, sizeof(name) - 1);
        const std::string_view text(name);
        if (text.find("\x83\x5F\x83\x81") != std::string_view::npos ||  // damage
            text.find("\x90\x81\x94\xF2") != std::string_view::npos ||  // blown away
            text.find("\x8E\x80") != std::string_view::npos ||            // death
            text.find("\x8F\x9F\x97\x98") != std::string_view::npos ||    // victory
            (name[0] != '1' && name[0] != '2'))                           // a field motion: the battle is over
        {
            // Dah 2026-12-05: a backflip as the battle ended dropped the victory and field
            // motions, and the leader stayed in the battle stance in the field.
            g_dodgeUntil = {};
            g_haveRestore = false;
        }
        else
        {
            // Kept for the dodge's end.
            std::memcpy(g_restoreText, name, sizeof(name));
            g_haveRestore = true;
        }
        if (dodging(Clock::now()) && !g_stepCommitted)
        {
            // Once: asked again every frame, the step would start over and stand still.
            g_stepCommitted = true;
            const __m128i sp = ctx->r[29];
            const uint32_t at = nameSlot(getRegU32(ctx, 29));
            std::memcpy(rdram + (at & 0x1FFFFFFFu), g_stepText, sizeof(g_stepText));
            ctx->r[29] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>((getRegU32(ctx, 29) - 0x400u) & ~0xFu)));
            ctx->r[6] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(at)));
            ctx->f[12] = 0.2f; // a blend speed (1 = at once); the game's own steps use 0.25
            g_playMotion(rdram, ctx, runtime);
            ctx->r[29] = sp;
            return;
        }
        else if (dodging(Clock::now()))
        {
            ctx->pc = getRegU32(ctx, 31);
            return;
        }
    }
    g_playMotion(rdram, ctx, runtime);
}

void padRead(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t port = getRegU32(ctx, 4);
    const uint32_t data = getRegU32(ctx, 6) & 0x1FFFFFFFu;
    g_padRead(rdram, ctx, runtime);
    uint32_t mode = 0u;
    if (port != 0u || data == 0u || data + 8u > PS2_RAM_SIZE || !read(rdram, kGameMode, mode))
        return;
    uint8_t *report = rdram + data;
    // Test aid (RG_DODGE_TEST=1): in battle, R1 + left, back, right, forward in turn, one a
    // second for a quarter second each, so a scripted run gets dodges however soon the
    // battle ends.
    static const bool test = std::getenv("RG_DODGE_TEST") != nullptr;
    if (test && mode == kModeBattle)
    {
        static const Clock::time_point start = Clock::now();
        const float t = std::chrono::duration<float>(Clock::now() - start).count();
        if (t - std::floor(t) < 0.25f)
        {
            static const uint8_t ways[4][2] = {{0, 128}, {128, 255}, {255, 128}, {128, 0}};
            const int i = static_cast<int>(t) % 4;
            report[3] = static_cast<uint8_t>(report[3] & ~kR1);
            report[6] = ways[i][0];
            report[7] = ways[i][1];
        }
    }
    // The report: byte 3 active-low (R1 0x08); bytes 6 and 7 the left stick (128 at rest).
    const bool r1 = (report[3] & kR1) == 0u;
    const float stick = std::hypot(float(int(report[6]) - 128), float(int(report[7]) - 128)) / 128.0f;
    const Clock::time_point now = Clock::now();
    if (mode == kModeBattle && g_dodge.load(std::memory_order_relaxed) && r1 && stick > kStickOut &&
        (!g_r1Held || g_stickWasIn) && now >= g_nextDodge && !dodging(now) && !asking(now) && !g_dodgeAsked)
    {
        g_dodgeAsked = true;
        g_dodgeAskedAt = now;
        g_guardOff = true;
    }
    if (!r1)
        g_guardOff = false;
    g_r1Held = r1;
    g_stickWasIn = stick < kStickIn;
}

// The step carried along its way: the share of the distance due by now, fast at first
// and easing to a stop, added to what the motions move the leader by.
void addActMove(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t vec = getRegU32(ctx, 5) & 0x1FFFFFFFu;
    const Clock::time_point now = Clock::now();
    const uint32_t leader = rg::smoothmove::leader();
    if (getRegU32(ctx, 4) == leader && leader != 0u && dodging(now) && vec != 0u && vec + 12u <= PS2_RAM_SIZE)
    {
        float move[3] = {};
        std::memcpy(move, rdram + vec, sizeof(move));
        // The step's own movement against the way wanted: the sides' names swapped.
        const float own = std::hypot(move[0], move[2]);
        if (!g_checkedSide && own > 0.01f)
        {
            g_checkedSide = true;
            if ((move[0] * g_way[0] + move[2] * g_way[1]) / own < -0.3f)
            {
                g_sidesSwapped = !g_sidesSwapped;
                std::fprintf(stderr, "[dodge] side steps swapped\n");
                playStep(rdram, ctx, runtime, leader, sideName(g_leftStep));
            }
        }
        const float u = std::min(1.0f, std::chrono::duration<float>(now - g_dodgeStart).count() /
                                           (g_flip ? kFlipAirSeconds : kMoveSeconds));
        // Eased in and out (smoothstep), not a burst: the body pushes off, then settles. The
        // backflip flies at an even pace on an arc.
        const float done = g_flip ? u : u * u * (3.0f - 2.0f * u);
        const float step = (done - g_dodgeDone) * (g_flip ? kFlipDistance : kDodgeDistance);
        g_dodgeDone = done;
        move[0] += g_way[0] * step;
        move[2] += g_way[1] * step;
        if (g_flip)
        {
            const float rise = 4.0f * kFlipHeight * u * (1.0f - u);
            move[1] += rise - g_flipRise;
            g_flipRise = rise;
        }
        std::memcpy(rdram + vec, move, sizeof(move));
        if (++g_moves == 1 || u >= 1.0f)
            std::fprintf(stderr, "[dodge] move %d own %.1f u %.2f\n", g_moves, own, u);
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
        !rg::timing::hookFunction(runtime, kSetFlags, &setFlags, g_setFlags) ||
        !rg::timing::hookFunction(runtime, kPlayMotion, &playMotion, g_playMotion))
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
