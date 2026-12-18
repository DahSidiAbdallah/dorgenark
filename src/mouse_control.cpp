#include "mouse_control.h"

#include "menu_rows.h"

#include <SDL3/SDL.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

#include "gfx/backends/sdlgpu/sdlgpu_backend.h"
#include "gfx/backends/sdlgpu/sdlgpu_input.h"
#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::mousecontrol
{
namespace
{

constexpr uint32_t kGameMode = 0x004B51A0u;
constexpr uint32_t kModeField = 6u;
constexpr uint32_t kModeBattle = 7u;
constexpr uint32_t kGridCursorInput = 0x0028E170u;
constexpr uint32_t kPad = 0x004B2570u;
constexpr uint32_t kPadButtons = 0x4u;
constexpr uint32_t kPadPrevious = 0x5Cu;
constexpr uint32_t kPadUp = 0x1000u;
constexpr uint32_t kPadRight = 0x2000u;
constexpr uint32_t kPadDown = 0x4000u;
constexpr uint32_t kPadLeft = 0x8000u;
constexpr int kScreenWidth = 512;
constexpr int kScreenHeight = 448;

// PadGetAnalogRXNorm and RYNorm: f0 the stick, leaves returning at once. The game's own
// dead zone (under 0x32 of 0x80) is inside them, so the mouse is added after it.
constexpr uint32_t kPadRightX = 0x00183C30u;
constexpr uint32_t kPadRightY = 0x00183B90u;
PS2Runtime::RecompiledFunction g_padRightX = nullptr;
PS2Runtime::RecompiledFunction g_padRightY = nullptr;
std::atomic<float> g_turnX{0.0f};
std::atomic<float> g_turnY{0.0f};
PS2Runtime::RecompiledFunction g_gridInput = nullptr;
uint8_t *g_rdram = nullptr;
std::atomic<bool> g_enabled{true};
std::atomic<int> g_speed{100};
// The pointer in the game's 512 by 448, and how many times it has moved: the cursor
// follows only a pointer in motion, so the arrow keys keep working.
std::atomic<int> g_pointerX{0};
std::atomic<int> g_pointerY{0};
std::atomic<uint32_t> g_pointerMoves{0u};
bool g_logGrids = false;

// The lists the pointer moves the cursor on, by the tag of their grid entry, as measured
// on the 512 by 448 screen: the first cell's middle and the cells' size. A list isn't here
// because its numbers aren't the screen's; the pointer leaves it alone.
struct Hover
{
    uint16_t tag;
    int16_t x;
    int16_t y;
    int16_t width;
    int16_t height;
};
constexpr Hover kHovers[] = {
    {0x7531u, 256, 322, 0, 24},  // The title screen.
    {0x7534u, 270, 132, 0, 120}, // The Load list.
    {0x7536u, 326, 106, 80, 30}, // The title screen's Settings.
    {0x1u, 80, 93, 0, 38},       // The main menu.
    {0x3u, 147, 121, 42, 50},    // Items.
    {0x13u, 135, 233, 64, 64},   // Allies: the equipment slots.
    {0x1Du, 326, 106, 80, 30},   // Settings.
    {0x15u, 115, 115, 44, 50},   // Allies: an equipment slot's list.
    {0x23u, 160, 258, 0, 27},    // Strategy: the abilities.
};
// Allies: the party's three cards across the top, the five in reserve below.
constexpr uint16_t kMemberTag = 0x10u;
constexpr uint16_t kTacticsMemberTag = 0x1Fu;
constexpr int kReserveFromY = 330;
uint32_t g_movesSeen = 0u;

uint32_t readU32(const uint8_t *rdram, uint32_t address)
{
    uint32_t value = 0u;
    address &= 0x1FFFFFFFu;
    if (address != 0u && address + sizeof(value) <= PS2_RAM_SIZE)
    {
        std::memcpy(&value, rdram + address, sizeof(value));
    }
    return value;
}

int16_t readS16(const uint8_t *rdram, uint32_t address)
{
    int16_t value = 0;
    address &= 0x1FFFFFFFu;
    if (address != 0u && address + sizeof(value) <= PS2_RAM_SIZE)
    {
        std::memcpy(&value, rdram + address, sizeof(value));
    }
    return value;
}

void padRightX(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_padRightX(rdram, ctx, runtime);
    ctx->f[0] += g_turnX.load(std::memory_order_relaxed);
}

void padRightY(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_padRightY(rdram, ctx, runtime);
    ctx->f[0] += g_turnY.load(std::memory_order_relaxed);
}

// a0 the grid list, a1 the pad.
void gridInput(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t list = getRegU32(ctx, 4);
    const uint32_t entry = readU32(rdram, list + 0xCu);
    const uint32_t node = entry != 0u ? readU32(rdram, entry) : 0u;
    if (g_logGrids && node != 0u)
    {
        static std::map<uint32_t, int> seen;
        const uint32_t key = (list << 8u) ^ static_cast<uint16_t>(readS16(rdram, node));
        if (seen[key]++ == 0)
        {
            std::fprintf(stderr, "[mouse] grid tag %x from %08x: first %d,%d cell %d,%d last %d,%d cursor %d,%d scroll %d,%d\n",
                         static_cast<uint16_t>(readS16(rdram, node)), getRegU32(ctx, 31), readS16(rdram, entry + 4u),
                         readS16(rdram, entry + 6u), readS16(rdram, entry + 8u), readS16(rdram, entry + 0xAu),
                         readS16(rdram, entry + 0xCu), readS16(rdram, entry + 0xEu), readS16(rdram, entry + 0x14u),
                         readS16(rdram, entry + 0x16u), readS16(rdram, entry + 0x18u), readS16(rdram, entry + 0x1Au));
        }
    }
    const uint32_t moves = g_pointerMoves.load(std::memory_order_relaxed);
    const bool playing = readU32(rdram, kGameMode) == kModeField || readU32(rdram, kGameMode) == kModeBattle;
    if (node != 0u && !playing && g_enabled.load(std::memory_order_relaxed))
    {
        // Walking: a move just made, or one still on its way there.
        // A step taken is one row nearer; a pointer that stays still and still isn't reached
        // is let go, so a list never runs on by itself.
        static bool walking = false;
        static int steps = 0;
        constexpr int kMostSteps = 48;
        if (moves != g_movesSeen)
        {
            walking = true;
            steps = 0;
        }
        g_movesSeen = moves;
        const uint16_t tag = static_cast<uint16_t>(readS16(rdram, node));
        const int lastColumn = readS16(rdram, entry + 0xCu), lastRow = readS16(rdram, entry + 0xEu);
        const Hover *hover = nullptr;
        for (const Hover &candidate : kHovers)
        {
            if (candidate.tag == tag)
            {
                hover = &candidate;
            }
        }
        int firstX = 0, firstY = 0, cellW = 0, cellH = 0;
        if (hover != nullptr)
        {
            firstX = hover->x;
            firstY = hover->y;
            cellW = hover->width;
            cellH = hover->height;
        }
        else if (tag == kMemberTag || tag == kTacticsMemberTag)
        {
            const bool reserve = g_pointerY.load(std::memory_order_relaxed) >= kReserveFromY;
            firstX = reserve ? 123 : 151;
            firstY = reserve ? 376 : 136;
            cellW = reserve ? 80 : 131;
            cellH = 240;
        }
        else
        {
            walking = false;
        }
        if (walking)
        {
            const int x = g_pointerX.load(std::memory_order_relaxed) - firstX;
            const int y = g_pointerY.load(std::memory_order_relaxed) - firstY;
            const int column = cellW > 0 ? (x + cellW / 2 + cellW * 64) / cellW - 64 : 0;
            const int row = cellH > 0 ? (y + cellH / 2 + cellH * 64) / cellH - 64 : 0;
            const int atColumn = readS16(rdram, entry + 0x14u), atRow = readS16(rdram, entry + 0x16u);
            uint32_t press = 0u;
            int step = 0;
            if (tag == 0x1u && rg::menurows::mainMenuInput(list, getRegU32(ctx, 31)) &&
                rg::menurows::pointerStep(g_pointerY.load(std::memory_order_relaxed), atRow, step))
            {
                press = step < 0 ? kPadUp : step > 0 ? kPadDown : 0u;
            }
            else if (column >= 0 && column <= lastColumn && row >= 0 && row <= lastRow)
            {
                press = row < atRow ? kPadUp : row > atRow ? kPadDown : column < atColumn ? kPadLeft
                        : column > atColumn ? kPadRight : 0u;
            }
            if (press != 0u && ++steps <= kMostSteps)
            {
                const uint32_t buttons = readU32(rdram, kPad + kPadButtons) | press;
                const uint32_t previous = readU32(rdram, kPad + kPadPrevious) & ~press;
                std::memcpy(rdram + kPad + kPadButtons, &buttons, sizeof(buttons));
                std::memcpy(rdram + kPad + kPadPrevious, &previous, sizeof(previous));
            }
            else
            {
                walking = false;
            }
        }
    }
    g_gridInput(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_rdram = runtime.memory().getRDRAM();
    g_logGrids = std::getenv("RG_MOUSE_LOG") != nullptr;
    if (const char *value = std::getenv("RG_MOUSE"))
    {
        setEnabled(*value != '0');
    }
    if (!rg::timing::hookFunction(runtime, kPadRightX, &padRightX, g_padRightX) ||
        !rg::timing::hookFunction(runtime, kPadRightY, &padRightY, g_padRightY) ||
        !rg::timing::hookFunction(runtime, kGridCursorInput, &gridInput, g_gridInput))
    {
        std::fprintf(stderr, "[rg] the mouse won't move the menus' cursors\n");
    }
}

void update(dq8::gfx::SdlGpuBackend &backend, bool menuOpen)
{
    using dq8::gfx::PadInput;
    using dq8::gfx::padButtonMask;
    dq8::gfx::SdlPadInput &pad = backend.padInput();
    SDL_Window *window = backend.window();
    if (window == nullptr || g_rdram == nullptr)
    {
        return;
    }
    const uint32_t mode = readU32(g_rdram, kGameMode);
    const bool enabled = g_enabled.load(std::memory_order_relaxed) && !menuOpen;
    const bool focused = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0u;
    const bool playing = mode == kModeField || mode == kModeBattle;
    const bool look = enabled && focused && playing;
    static bool looking = false;
    if (look != looking)
    {
        looking = look;
        SDL_SetWindowRelativeMouseMode(window, look);
    }
    dq8::gfx::MouseMapping mapping;
    mapping.look = look;
    mapping.speed = static_cast<float>(g_speed.load(std::memory_order_relaxed)) / 100.0f;
    if (enabled && playing)
    {
        // Measured in battle: Cross swings the main weapon (and talks and uses things
        // in the field), Square fires the second, Circle jumps.
        mapping.left = padButtonMask(PadInput::Cross);
        mapping.right = padButtonMask(PadInput::Square);
        mapping.middle = padButtonMask(PadInput::Circle);
    }
    else if (enabled)
    {
        mapping.left = padButtonMask(PadInput::Cross);
        mapping.right = padButtonMask(PadInput::Circle);
        mapping.wheelUp = padButtonMask(PadInput::L1);
        mapping.wheelDown = padButtonMask(PadInput::R1);
    }
    pad.setMouseMapping(mapping);
    g_turnX.store(pad.mouseTurnX(), std::memory_order_relaxed);
    g_turnY.store(pad.mouseTurnY(), std::memory_order_relaxed);
    if (enabled && !playing)
    {
        float x = 0.0f, y = 0.0f;
        SDL_GetMouseState(&x, &y);
        const float density = SDL_GetWindowPixelDensity(window);
        const dq8::gfx::SdlGpuRect rect = backend.displayRect();
        if (rect.width != 0u && rect.height != 0u)
        {
            const int gameX = static_cast<int>((x * density - static_cast<float>(rect.x)) * kScreenWidth /
                                               static_cast<float>(rect.width));
            const int gameY = static_cast<int>((y * density - static_cast<float>(rect.y)) * kScreenHeight /
                                               static_cast<float>(rect.height));
            if (gameX != g_pointerX.load(std::memory_order_relaxed) ||
                gameY != g_pointerY.load(std::memory_order_relaxed))
            {
                g_pointerX.store(gameX, std::memory_order_relaxed);
                g_pointerY.store(gameY, std::memory_order_relaxed);
                g_pointerMoves.fetch_add(1u, std::memory_order_relaxed);
            }
        }
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

void setSpeed(int percent)
{
    g_speed.store(percent, std::memory_order_relaxed);
}

} // namespace rg::mousecontrol
