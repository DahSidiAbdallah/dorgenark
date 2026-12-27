#include "scene_fires.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

#include "gfx/backends/sdlgpu/sdlgpu_window.h"
#include "gfx/native/fire_logic.h"
#include "gfx/native/living_logic.h"
#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::fires
{
namespace
{
namespace logic = dq8::gfx::native::logic;

// FuncDataTableDrawFireFlares(world, table, ...): draws the glow of every fire of a part of the
// map, then of each object that carries some. The table at +4 has what the map's FUNC_DATA
// "fire" entries became: two lists, from +8 and +0xC, of links {next, .., .., .., node}. A node
// has whether it burns at +0x48, its scale at +0x18 and its place at +0x24 (NodeGetTranslation
// 0x186650, NodeGetScale 0x186560), in the space of the first argument, a matrix of rows.
constexpr uint32_t kDrawFlares = 0x0018EB30u;
// FuncDataTableDrawFireSwirls(world, table, ...): the turning flames, from the first of those lists
// alone, for nodes with their own flag at +0x74. A camp fire may have these and no glow.
constexpr uint32_t kDrawSwirls = 0x0018E900u, kSwirls = 0x74u;
constexpr uint32_t kListsAt[2] = {0x8u, 0xCu};
// The second list is of the glow about a lamp, coloured (+0x60, 0x80 full).
constexpr uint32_t kColour = 0x60u;
constexpr uint32_t kNode = 0x10u, kBurns = 0x48u, kScale = 0x18u, kPlace = 0x24u;
constexpr int kMostLinks = 256; // more is no list

PS2Runtime::RecompiledFunction g_drawFlares = nullptr, g_drawSwirls = nullptr;
int g_calls = 0, g_links = 0; // for RG_FIRE_LOG
std::vector<logic::Fire> g_seen;  // since the last describe
std::vector<logic::Fire> g_known; // the last ones there were
int g_age = 0;
logic::FireLights g_lights;

template <typename T> bool read(const uint8_t *rdram, uint32_t address, T &out)
{
    address &= 0x1FFFFFFFu;
    if (address < 0x1000u || address + sizeof(T) > PS2_RAM_SIZE)
        return false;
    std::memcpy(&out, rdram + address, sizeof(T));
    return true;
}

// RG_FUNC_DUMP=1: everything the map's FUNC_DATA holds, once for each table.
void dump(const uint8_t *rdram, uint32_t world, uint32_t table)
{
    static std::vector<uint32_t> told;
    float m[16];
    uint32_t lists = 0u, first = 0u;
    if (table == 0u || !read(rdram, world, m) || !read(rdram, table + 4u, lists) || lists == 0u)
        return;
    for (uint32_t type = 1u; type < 13u && first == 0u; ++type)
        read(rdram, lists + type * 4u, first);
    const uint32_t key = first ^ (dq8::gfx::g_placeNow.load(std::memory_order_relaxed) & 0xFFFFu) << 13;
    if (first == 0u || std::find(told.begin(), told.end(), key) != told.end())
        return;
    told.push_back(key);
    for (uint32_t type = 1u; type < 13u; ++type)
    {
        uint32_t link = 0u;
        read(rdram, lists + type * 4u, link);
        for (int i = 0; link != 0u && i < kMostLinks; ++i)
        {
            uint32_t node = 0u, next = 0u, on = 0u;
            float at[3] = {};
            if (!read(rdram, link, next) || !read(rdram, link + kNode, node))
                break;
            read(rdram, node + kBurns, on);
            read(rdram, node + kPlace, at);
            std::fprintf(stderr, "[func] %u %u %.0f %.0f %.0f on%u", dq8::gfx::g_placeNow.load(std::memory_order_relaxed) & 0xFFFFu, type,
                         at[0] * m[0] + at[1] * m[4] + at[2] * m[8] + m[12], at[0] * m[1] + at[1] * m[5] + at[2] * m[9] + m[13],
                         at[0] * m[2] + at[1] * m[6] + at[2] * m[10] + m[14], on);
            for (uint32_t w = 0x50u; type < 11u && w < 0xB0u; w += 4u)
            {
                uint32_t v = 0u;
                float f = 0.0f;
                read(rdram, node + w, v);
                std::memcpy(&f, &v, 4);
                char text[25] = {};
                if (v >= 0x100000u && v < 0x2000000u)
                    for (uint32_t k = 0; k < 24u && rdram[v + k] >= 0x20u && rdram[v + k] < 0x7Fu; ++k)
                        text[k] = char(rdram[v + k]);
                if (std::strlen(text) > 2u)
                    std::fprintf(stderr, " %X='%s'", w, text);
                else if (v != 0u)
                    std::fprintf(stderr, std::fabs(f) > 1.0e-4f && std::fabs(f) < 1.0e6f ? " %X=%.3g" : " %X=#%.0f", w, std::fabs(f) > 1.0e-4f && std::fabs(f) < 1.0e6f ? double(f) : double(v));
            }
            std::fprintf(stderr, "\n");
            link = next;
        }
    }
}

void gather(const uint8_t *rdram, uint32_t world, uint32_t table)
{
    static const bool all = std::getenv("RG_FUNC_DUMP") != nullptr;
    if (all)
        dump(rdram, world, table);
    float m[16];
    uint32_t lists = 0u;
    ++g_calls;
    if (table == 0u || !read(rdram, world, m) || !read(rdram, table + 4u, lists) || lists == 0u)
        return;
    for (const uint32_t list : kListsAt)
    {
        uint32_t link = 0u;
        if (!read(rdram, lists + list, link))
            continue;
        for (int i = 0; link != 0u && i < kMostLinks; ++i)
        {
            uint32_t node = 0u, burns = 0u, swirls = 0u, next = 0u;
            float scale[3], at[3];
            if (!read(rdram, link, next) || !read(rdram, link + kNode, node))
                break;
            ++g_links;
            if (read(rdram, node + kBurns, burns) && read(rdram, node + kSwirls, swirls) && (burns != 0u || swirls != 0u) && read(rdram, node + kScale, scale) && read(rdram, node + kPlace, at) &&
                g_seen.size() < 1024u)
            {
                logic::Fire f{};
                for (int k = 0; k < 3; ++k)
                    f.at[k] = at[0] * m[k] + at[1] * m[4 + k] + at[2] * m[8 + k] + m[12 + k];
                f.size = std::fabs(scale[1]);
                if (float colour[3]; list == kListsAt[1] && read(rdram, node + kColour, colour) && std::isfinite(colour[0] + colour[1] + colour[2]) &&
                                     std::max({colour[0], colour[1], colour[2]}) > 1.0f)
                {
                    f.what = logic::kLightLamp;
                    const float most = std::max({colour[0], colour[1], colour[2]});
                    for (int k = 0; k < 3; ++k)
                        f.colour[k] = std::clamp(colour[k] / most, 0.0f, 1.0f);
                }
                f.at[1] += 6.0f * std::clamp(f.size, 0.6f, 1.8f); // the flame, not the coals
                if (std::isfinite(f.at[0] + f.at[1] + f.at[2] + f.size))
                    g_seen.push_back(f);
            }
            link = next;
        }
    }
}

void drawSwirls(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (dq8::gfx::g_firesWanted.load(std::memory_order_relaxed))
        gather(rdram, getRegU32(ctx, 4), getRegU32(ctx, 5));
    g_drawSwirls(rdram, ctx, runtime);
}

void drawFlares(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (dq8::gfx::g_firesWanted.load(std::memory_order_relaxed))
        gather(rdram, getRegU32(ctx, 4), getRegU32(ctx, 5));
    g_drawFlares(rdram, ctx, runtime);
}
} // namespace

void install(PS2Runtime &runtime)
{
    if (!rg::timing::hookFunction(runtime, kDrawFlares, &drawFlares, g_drawFlares) ||
        !rg::timing::hookFunction(runtime, kDrawSwirls, &drawSwirls, g_drawSwirls))
        std::fprintf(stderr, "[rg] fires light no one\n");
}

void describe(dq8::gfx::SdlGpuSceneView &view)
{
    if (!dq8::gfx::g_firesWanted.load(std::memory_order_relaxed))
    {
        view.fireCount = 0;
        g_seen.clear();
        g_known.clear();
        g_lights.clear();
        return;
    }
    // A frame drawn without them (a picture between two of the game's) is not a fire gone out.
    if (!g_seen.empty())
    {
        g_known.swap(g_seen);
        g_age = 0;
    }
    else if (++g_age > 8)
        g_known.clear();
    g_seen.clear();
    // Another place: all at once, behind its black picture.
    static float was[3] = {};
    const float *about = view.hasFocus ? view.focus : view.eye;
    const bool cut = std::hypot(view.eye[0] - was[0], view.eye[1] - was[1], view.eye[2] - was[2]) > 1500.0f;
    std::copy_n(view.eye, 3, was);
    if (cut)
        g_lights.clear();
    // And the lamps the renderer knows by their pictures.
    static std::vector<logic::Fire> all;
    all = g_known;
    {
        const std::lock_guard<std::mutex> hold(dq8::gfx::g_lampsLock);
        for (const dq8::gfx::LampSeen &l : dq8::gfx::g_lampsSeen)
        {
            logic::Fire f{{l.at[0], l.at[1], l.at[2]}, std::clamp(std::sqrt(l.size) / 26.0f, 0.55f, 1.3f), logic::kLightLamp};
            logic::lampColour(l.colour, f.colour);
            all.push_back(f);
        }
    }
    g_lights.step(all, about, cut ? 2.0f : 1.0f / 30.0f);
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    view.fireCount = 0;
    for (int i = 0; i < logic::kMostFires; ++i)
    {
        const logic::FireLights::Lit &l = g_lights.lights()[i];
        if (l.share <= 0.0f)
            continue;
        dq8::gfx::SdlGpuSceneView::Fire &f = view.fires[view.fireCount++];
        std::copy_n(l.fire.at, 3, f.at);
        f.radius = logic::fireRadius(l.fire.size);
        f.bright = l.share * (l.fire.what == logic::kLightFire ? logic::fireFlicker(now, l.number) : dq8::gfx::lookTune(dq8::gfx::LookTune::Lamp));
        std::copy_n(l.fire.colour, 3, f.colour);
        f.what = l.fire.what;
    }
    // The labyrinth's wisps, where a place is left for them.
    const int living = dq8::gfx::g_livingWorld.load(std::memory_order_relaxed);
    if (living >= 3 && (logic::moodOf(dq8::gfx::g_blockNow.load(std::memory_order_relaxed)).touches & logic::kWisps) != 0u &&
        dq8::gfx::g_roofKnown.load(std::memory_order_relaxed))
    {
        static float height = 0.0f;
        float feet[3];
        for (int i = 0; i < 3; ++i)
            feet[i] = dq8::gfx::g_roofAt[i].load(std::memory_order_relaxed);
        feet[1] -= 40.0f;
        height = cut || std::fabs(feet[1] - height) > 80.0f ? feet[1] : height + (feet[1] - height) * 0.04f; // not up and down with a jump
        feet[1] = height;
        static std::vector<logic::Wisp> wisps;
        wisps.clear();
        logic::wisps(feet, now, wisps);
        for (size_t i = 0; i < wisps.size() && view.fireCount < dq8::gfx::SdlGpuSceneView::kMostFires; ++i)
        {
            dq8::gfx::SdlGpuSceneView::Fire &f = view.fires[view.fireCount++];
            std::copy_n(wisps[i].at, 3, f.at);
            f.radius = 190.0f;
            f.bright = 0.85f * wisps[i].bright;
            std::copy_n(logic::kWispColour, 3, f.colour);
            f.what = logic::kLightWisp;
        }
    }
    static const bool log = std::getenv("RG_FIRE_LOG") != nullptr;
    if (static int told = 0; log && told++ % 120 == 0)
    {
        std::fprintf(stderr, "[fires] %d calls, %d in the lists, %zu burn, %d give light:", g_calls, g_links, g_known.size(), view.fireCount);
        g_calls = g_links = 0;
        for (int i = 0; i < view.fireCount; ++i)
            std::fprintf(stderr, " (%.0f %.0f %.0f, %.0f far, %.2f)", view.fires[i].at[0], view.fires[i].at[1], view.fires[i].at[2],
                         view.fires[i].radius, view.fires[i].bright);
        std::fprintf(stderr, "\n");
    }
}

} // namespace rg::fires
