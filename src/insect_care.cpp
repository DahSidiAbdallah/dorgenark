#include "insect_care.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

#include <smmintrin.h>

#include "battle_hints.h"
#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::insectcare
{
namespace
{

constexpr uint32_t kSatietyUnderCap = 0x003D1510u;
constexpr uint32_t kAddLife = 0x003D1C50u;
constexpr uint32_t kTrapTick = 0x003D0630u;
constexpr uint32_t kSoundPlay = 0x001D05F0u;
// The placing cursor's Cross on a spot it refuses, and the sound it plays.
constexpr uint32_t kRefusedReturn = 0x0039AD1Cu;
constexpr uint32_t kRefusedSound = 6u;
// A trap's record, and in it the kind of Insector caught, or none.
constexpr uint32_t kTrapRecord = 0x18u;
constexpr uint32_t kRecordCaught = 0x4u;

PS2Runtime::RecompiledFunction g_satietyUnderCap = nullptr;
PS2Runtime::RecompiledFunction g_addLife = nullptr;
PS2Runtime::RecompiledFunction g_trapTick = nullptr;
PS2Runtime::RecompiledFunction g_soundPlay = nullptr;
// Whether each trap seen held a catch, which a change from none announces (the
// game thread's alone).
std::map<uint32_t, bool> g_trapCaught;
std::atomic<bool> g_enabled{true};

void satietyUnderCap(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_enabled.load(std::memory_order_relaxed))
    {
        g_satietyUnderCap(rdram, ctx, runtime);
        return;
    }
    setReturnS32(ctx, 1);
    ctx->pc = getRegU32(ctx, 31);
}

// a0 the Insector, a1 how much to add.
void addLife(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_enabled.load(std::memory_order_relaxed) && static_cast<int32_t>(getRegU32(ctx, 5)) < 0)
    {
        ctx->r[5] = _mm_setzero_si128();
    }
    g_addLife(rdram, ctx, runtime);
}

// a0 the trap.
void trapTick(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t record = getRegU32(ctx, 4) + kTrapRecord;
    uint32_t data = 0u;
    int16_t caught = 0;
    std::memcpy(&data, rdram + (record & 0x1FFFFFFFu), sizeof(data));
    if ((data & 0x1FFFFFFFu) != 0u && (data & 0x1FFFFFFFu) + kRecordCaught + sizeof(caught) < PS2_RAM_SIZE)
    {
        std::memcpy(&caught, rdram + ((data + kRecordCaught) & 0x1FFFFFFFu), sizeof(caught));
        const auto seen = g_trapCaught.find(record);
        if (seen != g_trapCaught.end() && !seen->second && caught > 0 && g_enabled.load(std::memory_order_relaxed))
        {
            rg::battlehints::say("An Insector is in your trap! Collect it from Items.");
        }
        g_trapCaught[record] = caught > 0;
    }
    g_trapTick(rdram, ctx, runtime);
}

void soundPlay(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (getRegU32(ctx, 31) == kRefusedReturn && getRegU32(ctx, 5) == kRefusedSound &&
        g_enabled.load(std::memory_order_relaxed))
    {
        rg::battlehints::say("You can't place the trap here. Try open ground.", true);
    }
    g_soundPlay(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (const char *value = std::getenv("RG_INSECT_CARE"))
    {
        g_enabled.store(*value != '0', std::memory_order_relaxed);
    }
    if (!rg::timing::hookFunction(runtime, kSatietyUnderCap, &satietyUnderCap, g_satietyUnderCap) ||
        !rg::timing::hookFunction(runtime, kAddLife, &addLife, g_addLife) ||
        !rg::timing::hookFunction(runtime, kTrapTick, &trapTick, g_trapTick) ||
        !rg::timing::hookFunction(runtime, kSoundPlay, &soundPlay, g_soundPlay))
    {
        std::fprintf(stderr, "[rg] Insectors are raised the game's way\n");
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::insectcare
