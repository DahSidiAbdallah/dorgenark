#include "draw_distance.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::drawdistance
{
namespace
{

constexpr uint32_t kFarClipRecParseArgs = 0x0018C850u;
constexpr uint32_t kMapModelCfgFarClip = 0x00195DC0u;
constexpr uint32_t kMapSceneCfgFog = 0x00192BB0u;
constexpr uint32_t kModelConfig = 0x00481328u;
constexpr uint32_t kSceneConfig = 0x00481304u;

PS2Runtime::RecompiledFunction g_farClipRecParseArgs = nullptr;
PS2Runtime::RecompiledFunction g_mapModelCfgFarClip = nullptr;
PS2Runtime::RecompiledFunction g_mapSceneCfgFog = nullptr;
PS2Runtime::RecompiledFunction g_chestDist = nullptr;

// The people: the NPC table (0x4E72B0) loads those within its range (+0x210, 700 set
// by NpcObjTableInit), 30 at most; scaled with the rest, from the next map's load.
constexpr uint32_t kNpcRange = 0x004E74C0u;
constexpr float kGameNpcRange = 700.0f;

// The chests: TreasureBoxUpdateDist (0x33AE40, a0 the chest, a1 the point it measures
// to) shows a chest within 1000 of it, a number in its code. Past the interaction
// distances (200 and in, left as they are), the point is moved toward the chest by the
// percentage, so a chest shows that much farther.
constexpr uint32_t kChestDist = 0x0033AE40u;
constexpr uint32_t kChestPos = 0x0u; // VecDistance(chest, a1) at 0x33AE60
constexpr float kChestKeep = 200.0f;
std::atomic<int> g_percent{100};

// The `count` distances at `address`, those above 0 (0 or -1 is none)
// scaled.
void scale(uint8_t *rdram, uint32_t address, size_t count)
{
    address &= 0x1FFFFFFFu;
    const int percent = g_percent.load(std::memory_order_relaxed);
    if (percent == 100 || address == 0u || address + count * sizeof(float) > PS2_RAM_SIZE)
    {
        return;
    }
    for (size_t index = 0u; index < count; ++index)
    {
        float distance = 0.0f;
        std::memcpy(&distance, rdram + address + index * sizeof(float), sizeof(distance));
        if (distance > 0.0f)
        {
            distance *= static_cast<float>(percent) / 100.0f;
            std::memcpy(rdram + address + index * sizeof(float), &distance, sizeof(distance));
        }
    }
}

uint32_t pointerAt(const uint8_t *rdram, uint32_t address)
{
    uint32_t value = 0u;
    std::memcpy(&value, rdram + address, sizeof(value));
    return value;
}

void farClipRecParseArgs(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t record = getRegU32(ctx, 4);
    g_farClipRecParseArgs(rdram, ctx, runtime);
    scale(rdram, record + 0xCu, 1u);
}

void mapModelCfgFarClip(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_mapModelCfgFarClip(rdram, ctx, runtime);
    if (const uint32_t config = pointerAt(rdram, kModelConfig))
    {
        scale(rdram, config + 0x14u, 1u);
    }
}

void chestDist(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const int percent = g_percent.load(std::memory_order_relaxed);
    const uint32_t chest = getRegU32(ctx, 4) & 0x1FFFFFFFu, at = getRegU32(ctx, 5) & 0x1FFFFFFFu;
    if (percent <= 100 || chest == 0u || at == 0u || chest + kChestPos + 12u > PS2_RAM_SIZE || at + 16u > PS2_RAM_SIZE)
    {
        g_chestDist(rdram, ctx, runtime);
        return;
    }
    float pos[3], target[4];
    std::memcpy(pos, rdram + chest + kChestPos, sizeof(pos));
    std::memcpy(target, rdram + at, sizeof(target));
    const float d = std::sqrt((target[0] - pos[0]) * (target[0] - pos[0]) + (target[1] - pos[1]) * (target[1] - pos[1]) +
                              (target[2] - pos[2]) * (target[2] - pos[2]));
    if (!(d > kChestKeep * float(percent) / 100.0f))
    {
        g_chestDist(rdram, ctx, runtime);
        return;
    }
    // The measured point brought nearer for this call alone.
    const float k = 100.0f / float(percent);
    float moved[4] = {pos[0] + (target[0] - pos[0]) * k, pos[1] + (target[1] - pos[1]) * k,
                      pos[2] + (target[2] - pos[2]) * k, target[3]};
    std::memcpy(rdram + at, moved, sizeof(moved));
    g_chestDist(rdram, ctx, runtime);
    std::memcpy(rdram + at, target, sizeof(target));
}

void mapSceneCfgFog(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_mapSceneCfgFog(rdram, ctx, runtime);
    {
        const float range = kGameNpcRange * float(std::max(g_percent.load(std::memory_order_relaxed), 100)) / 100.0f;
        std::memcpy(rdram + kNpcRange, &range, sizeof(range));
    }
    if (const uint32_t config = pointerAt(rdram, kSceneConfig))
    {
        scale(rdram, config + 0x1A4u, 2u);
    }
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (const char *value = std::getenv("RG_DRAW_DISTANCE"))
    {
        setPercent(std::atoi(value));
    }
    const bool complete =
        rg::timing::hookFunction(runtime, kFarClipRecParseArgs, &farClipRecParseArgs, g_farClipRecParseArgs) &&
        rg::timing::hookFunction(runtime, kMapModelCfgFarClip, &mapModelCfgFarClip, g_mapModelCfgFarClip) &&
        rg::timing::hookFunction(runtime, kMapSceneCfgFog, &mapSceneCfgFog, g_mapSceneCfgFog) &&
        rg::timing::hookFunction(runtime, kChestDist, &chestDist, g_chestDist);
    if (!complete)
    {
        std::fprintf(stderr, "[rg] draw distance: some hooks are missing, see above\n");
    }
}

void setPercent(int percent)
{
    if (percent > 0)
    {
        g_percent.store(percent, std::memory_order_relaxed);
    }
}

} // namespace rg::drawdistance
