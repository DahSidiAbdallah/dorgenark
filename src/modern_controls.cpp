#include "modern_controls.h"

#include "companion_talk.h"

#include <atomic>
#include <cstdio>
#include <cstring>

#include <SDL3/SDL_keyboard.h>

#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::moderncontrols
{
namespace
{

constexpr uint32_t kScePadRead = 0x0012B800u;
constexpr uint32_t kGameMode = 0x004B51A0u;
constexpr uint32_t kModeField = 6u;
// The pad report: buttons active low, Select and Start in the first byte, Triangle in
// the second.
constexpr int kFirst = 2;
constexpr int kSecond = 3;
constexpr uint8_t kSelect = 0x01u;
constexpr uint8_t kStart = 0x08u;
constexpr uint8_t kTriangle = 0x10u;
constexpr uint8_t kCircle = 0x20u;
// Esc is Circle's second key (back, in the menus); exploring, Circle jumps, so Esc there
// opens the menu, as Start does (upstream found the same, 2026-11).
bool g_escIsMenu = false;

PS2Runtime::RecompiledFunction g_scePadRead = nullptr;
std::atomic<bool> g_field{false};
// Moved buttons held since they were pressed in the field.
bool g_startIsMenu = false;
bool g_selectIsPause = false;
// Triangle, free while exploring (the menu is Start's): the game's Select, which opens
// and closes the whole map (FieldExploreModeUpdate, 0x283DC8 and 0x283E10).
bool g_triangleIsMap = false;

void scePadRead(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t port = getRegU32(ctx, 4);
    const uint32_t data = getRegU32(ctx, 6) & 0x1FFFFFFFu;
    g_scePadRead(rdram, ctx, runtime);
    if (port != 0u || data == 0u || data + 4u > PS2_RAM_SIZE)
    {
        return;
    }
    uint32_t mode = 0u;
    std::memcpy(&mode, rdram + kGameMode, sizeof(mode));
    const bool field = mode == kModeField;
    g_field.store(field, std::memory_order_relaxed);
    uint8_t *report = rdram + data;
    {
        const bool *keys = SDL_GetKeyboardState(nullptr);
        const bool esc = keys && keys[SDL_SCANCODE_ESCAPE];
        const bool otherCircleKey = keys && keys[SDL_SCANCODE_C];
        if (esc && field && !otherCircleKey)
        {
            g_escIsMenu = true;
        }
        else if (!esc)
        {
            g_escIsMenu = false;
        }
        if (g_escIsMenu && (report[kSecond] & kCircle) == 0u)
        {
            report[kSecond] |= kCircle;
            report[kFirst] &= static_cast<uint8_t>(~kStart);
        }
    }
    const bool start = (report[kFirst] & kStart) == 0u;
    const bool select = (report[kFirst] & kSelect) == 0u;
    // Taken in the field, kept until let go.
    if (start && field)
    {
        g_startIsMenu = true;
    }
    else if (!start)
    {
        g_startIsMenu = false;
    }
    if (select && field)
    {
        g_selectIsPause = true;
    }
    else if (!select)
    {
        g_selectIsPause = false;
    }
    const bool triangle = (report[kSecond] & kTriangle) == 0u;
    if (triangle && field)
    {
        g_triangleIsMap = true;
    }
    else if (!triangle)
    {
        g_triangleIsMap = false;
    }
    if (g_triangleIsMap)
    {
        report[kSecond] |= kTriangle;
    }
    if (g_startIsMenu)
    {
        report[kFirst] |= kStart;
        // Triangle only while still exploring: the menu that opens doesn't see it held.
        if (field)
        {
            report[kSecond] &= static_cast<uint8_t>(~kTriangle);
        }
    }
    if (g_selectIsPause)
    {
        report[kFirst] |= kSelect;
        if (field)
        {
            report[kFirst] &= static_cast<uint8_t>(~kStart);
        }
    }
    if (g_triangleIsMap && field)
    {
        report[kFirst] &= static_cast<uint8_t>(~kSelect);
    }
    if (data + 8u <= PS2_RAM_SIZE)
    {
        rg::companiontalk::holdPad(report);
    }
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (!rg::timing::hookFunction(runtime, kScePadRead, &scePadRead, g_scePadRead))
    {
        std::fprintf(stderr, "[rg] the field's menu stays on Triangle\n");
    }
}

bool fieldMenuOnStart()
{
    return g_field.load(std::memory_order_relaxed);
}

} // namespace rg::moderncontrols
