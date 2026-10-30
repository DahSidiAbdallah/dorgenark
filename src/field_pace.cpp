#include "field_pace.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ps2_runtime.h"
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
constexpr float kWalkTilt = 0.35f;

PS2Runtime::RecompiledFunction g_stickX = nullptr;
PS2Runtime::RecompiledFunction g_stickY = nullptr;

std::atomic<bool> g_walkOn{false};
std::atomic<bool> g_walkToggles{false};

// The game thread's alone: the buttons last frame, whether walking is
// toggled on, and whether this frame walks.
uint32_t g_lastButtons = 0u;
bool g_walkLatched = false;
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
    const bool walkOn = g_walkOn.load(std::memory_order_relaxed);
    const bool toggles = walkOn && g_walkToggles.load(std::memory_order_relaxed);
    g_walkLatched = toggles && (g_walkLatched != ((pressed & kButtonL2) != 0u));
    g_walking = battle == 0u && walkOn && (toggles ? g_walkLatched : (buttons & kButtonL2) != 0u);
}

void stickX(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const bool player = getRegU32(ctx, 31) == kPlayerStickXReturn;
    if (player)
    {
        readButtons(rdram);
    }
    g_stickX(rdram, ctx, runtime);
    if (player && g_walking)
    {
        ctx->f[0] *= kWalkTilt;
    }
}

void stickY(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const bool player = getRegU32(ctx, 31) == kPlayerStickYReturn;
    g_stickY(rdram, ctx, runtime);
    if (player && g_walking)
    {
        ctx->f[0] *= kWalkTilt;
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
    setFrom("RG_WALK", [](int on) { setWalk(on != 0); });
    setFrom("RG_WALK_TOGGLES", [](int on) { setWalkToggles(on != 0); });
    const bool complete =
        rg::timing::hookFunction(runtime, kStickX, &stickX, g_stickX) &&
        rg::timing::hookFunction(runtime, kStickY, &stickY, g_stickY);
    if (!complete)
    {
        std::fprintf(stderr, "[rg] field pace: some hooks are missing, see above\n");
    }
}

void setWalk(bool on)
{
    g_walkOn.store(on, std::memory_order_relaxed);
}

void setWalkToggles(bool on)
{
    g_walkToggles.store(on, std::memory_order_relaxed);
}

} // namespace rg::fieldpace
