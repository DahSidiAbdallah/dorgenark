#include "draw_distance.h"

#include <algorithm>
#include <atomic>
#include <limits>
#include <string>
#include <vector>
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

// The people. Their table (0x4E72B0) has 30 places (its +8), handed out each frame by
// NpcObjTableStepMaybe (0x2FAE50) in the map's order, not the nearest first, to those
// within +0x210 (700); a person's model then loads, nearest first, within +0x214 (500).
// Widening +0x210 alone (2026-11-11 to 12-16) let Salgin's far people take all 30: the
// item shop stood empty, no shopkeeper and no Dorban. Now both ranges are scaled, and the
// places go to the nearest: each distance the step measures (VecDistance, 0x13D3D0,
// returning to 0x2FAF4C) is noted, and the next step lets in only those no farther than
// the 29th nearest of them, so the 30 places are never all taken before the list is
// through (Dah 2026-12-18: people seen from afar, not fading in close by).
// TaskStepNpc (0x3127D0) jumps to the step with the table, the one hooked (a jump is not).
constexpr uint32_t kNpcStep = 0x003127D0u, kNpcTable = 0x004E72B0u, kVecDistance = 0x0013D3D0u, kStepDistanceReturn = 0x002FAF4Cu;
constexpr float kGameNpcRange = 700.0f, kGameModelRange = 500.0f;
PS2Runtime::RecompiledFunction g_npcStep = nullptr;
PS2Runtime::RecompiledFunction g_vecDistance = nullptr;
std::vector<float> g_measured;
float g_cut = std::numeric_limits<float>::infinity();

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

void npcStep(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const int percent = g_percent.load(std::memory_order_relaxed);
    if (percent <= 100)
    {
        g_npcStep(rdram, ctx, runtime);
        return;
    }
    const uint32_t table = kNpcTable;
    // Squared: Johannasburg's people stand up to 2200 from the plaza; at 200% they all
    // count (2800, models 2000). The models are still loaded nearest first, a few at a
    // time, into the game's own slots, so memory stays as it was.
    const float share = (float(percent) / 100.0f) * (float(percent) / 100.0f);
    const float range = kGameNpcRange * share, model = kGameModelRange * share;
    std::memcpy(rdram + table + 0x210u, &range, sizeof(range));
    std::memcpy(rdram + table + 0x214u, &model, sizeof(model));
    int16_t places = 0;
    std::memcpy(&places, rdram + table + 8u, sizeof(places));
    // The step can pause in a call and go on later, past this function: the distances
    // noted since the last step are that step's. Its cut: the 29th nearest when the places
    // would run out, else none.
    const size_t measured = g_measured.size();
    if (places > 1 && measured >= static_cast<size_t>(places - 1))
    {
        std::nth_element(g_measured.begin(), g_measured.begin() + (places - 2), g_measured.end());
        g_cut = g_measured[static_cast<size_t>(places - 2)];
    }
    else
        g_cut = std::numeric_limits<float>::infinity();
    // A test aid (RG_NPC_LOG=1): now and then, how many were measured, the cut, the places in use.
    static const bool log = std::getenv("RG_NPC_LOG") != nullptr;
    static int steps = 0;
    if (log && ++steps % 120 == 0)
    {
        int16_t used = 0;
        std::memcpy(&used, rdram + table + 0x20Cu, sizeof(used));
        std::string near;
        std::vector<float> sorted(g_measured.begin(), g_measured.end());
        std::sort(sorted.begin(), sorted.end());
        for (const float d : sorted)
            near += " " + std::to_string(static_cast<int>(d));
        std::fprintf(stderr, "[npc] measured %zu, places %d, in use %d, cut %.0f, range %.0f, models %.0f; distances%s\n", measured,
                     places, used, g_cut, range, model, near.c_str());
    }
    g_measured.clear();
    g_npcStep(rdram, ctx, runtime);
}

void vecDistance(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const bool step = getRegU32(ctx, 31) == kStepDistanceReturn && g_percent.load(std::memory_order_relaxed) > 100;
    g_vecDistance(rdram, ctx, runtime);
    if (!step)
        return;
    const float distance = ctx->f[0];
    if (g_measured.size() < 4096u)
        g_measured.push_back(distance);
    // Past the cut: as if out of range, so it takes no place.
    if (distance > g_cut)
        ctx->f[0] = std::numeric_limits<float>::max();
}

void mapSceneCfgFog(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_mapSceneCfgFog(rdram, ctx, runtime);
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
        rg::timing::hookFunction(runtime, kChestDist, &chestDist, g_chestDist) &&
        rg::timing::hookFunction(runtime, kNpcStep, &npcStep, g_npcStep) &&
        rg::timing::hookFunction(runtime, kVecDistance, &vecDistance, g_vecDistance);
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
