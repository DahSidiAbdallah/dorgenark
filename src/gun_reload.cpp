#include "gun_reload.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::gunreload
{
namespace
{

constexpr uint32_t kChargeUpdate = 0x003D27D0u;
constexpr uint32_t kReloadLimited = 0x003D2AB0u;
constexpr uint32_t kGaugeSpend = 0x003ABCA0u;



constexpr uint32_t kKindSubWeapon = 1u;
// The gun: its state. Emptied and reloading; a plain 0x2 is the moment after a shot.
constexpr uint32_t kGunState = 0x24u;
constexpr int16_t kStatesReloading = 0x1C;
constexpr float kReloadSpeed = 3.0f;

PS2Runtime::RecompiledFunction g_limited = nullptr;
PS2Runtime::RecompiledFunction g_spend = nullptr;
PS2Runtime::RecompiledFunction g_update = nullptr;
std::atomic<bool> g_enabled{true};
std::atomic<bool> g_separate{true};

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

// a0 the gun, f12 the time passed: its reload's clock.
void chargeUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t gun = getRegU32(ctx, 4);
    int16_t state = 0;
    if (g_enabled.load(std::memory_order_relaxed) && read(rdram, gun + kGunState, state) &&
        (state & kStatesReloading) != 0)
    {
        ctx->f[12] *= kReloadSpeed;
    }
    g_update(rdram, ctx, runtime);
}

// Whether the battle's limit on reloads applies to this gun; a leaf.
void limited(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_enabled.load(std::memory_order_relaxed))
    {
        setReturnS32(ctx, 0);
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    g_limited(rdram, ctx, runtime);
}

// a0 the character, a1 the kind: 1 the sub weapon.
void gaugeSpend(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_separate.load(std::memory_order_relaxed) && getRegU32(ctx, 5) == kKindSubWeapon)
    {
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    g_spend(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (const char *value = std::getenv("RG_GUN_RELOAD"))
    {
        g_enabled.store(*value != '0', std::memory_order_relaxed);
    }
    if (!rg::timing::hookFunction(runtime, kReloadLimited, &limited, g_limited) ||
        !rg::timing::hookFunction(runtime, kGaugeSpend, &gaugeSpend, g_spend) ||
        !rg::timing::hookFunction(runtime, kChargeUpdate, &chargeUpdate, g_update))
    {
        std::fprintf(stderr, "[rg] guns reload the game's way\n");
    }
}

void setSeparateGauge(bool on)
{
    g_separate.store(on, std::memory_order_relaxed);
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::gunreload
