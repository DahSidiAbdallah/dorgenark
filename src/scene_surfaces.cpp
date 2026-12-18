#include "scene_surfaces.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "game_call.h"
#include "gfx/backends/sdlgpu/sdlgpu_window.h"
#include "ps2_runtime.h"

namespace rg::surfaces
{
namespace
{

// MapSlotsCollectCollTris(map, out, most, box {highest corner, lowest corner}): the collision of
// every part of the map that is loaded, in records of 0x60 bytes: the corners at +0, +0x10 and
// +0x20, and at +0x44 and +0x46 what CollTriIsWater (0x1CE5C0) goes by.
constexpr uint32_t kCollect = 0x001E35B0u, kMap = 0x004B8C70u;
constexpr uint32_t kTriBytes = 0x60u, kMost = 160u;
// SceneGetSunPos(scene, out): 5000 away from the leader, towards it.
constexpr uint32_t kGetScene = 0x001F5BE0u, kGetSun = 0x001C4FC0u;

constexpr float kReach = 6000.0f, kCell = 2000.0f; // 300 m each way, asked for 100 m at a time
constexpr int kAsksPerFrame = 3;

struct Box
{
    float x0, z0, x1, z1;
};

struct Water
{
    float x0, z0, x1, z1, y, area;
};

uint32_t g_buffer = 0u;
std::vector<Box> g_asked;         // still to ask for
std::vector<Water> g_found;       // by the asking under way
std::vector<Water> g_waters;      // by the last one that came to its end
float g_at[2] = {1.0e9f, 1.0e9f}; // where that one is around
int g_rest = 0;

bool onto(const Water &a, const Water &b)
{
    return std::fabs(a.y - b.y) < 2.0f && a.x0 <= b.x1 + 5.0f && b.x0 <= a.x1 + 5.0f && a.z0 <= b.z1 + 5.0f &&
           b.z0 <= a.z1 + 5.0f;
}

// A surface is many triangles: kept as the rectangles they fill, those that meet and fill
// what they make together become one.
void add(std::vector<Water> &all, Water w)
{
    for (bool again = true; again;)
    {
        again = false;
        for (size_t i = 0; i < all.size(); ++i)
        {
            const Water &o = all[i];
            if (!onto(o, w))
                continue;
            const Water both{std::min(o.x0, w.x0), std::min(o.z0, w.z0), std::max(o.x1, w.x1),
                             std::max(o.z1, w.z1), o.area >= w.area ? o.y : w.y, o.area + w.area};
            w = both;
            all.erase(all.begin() + static_cast<std::ptrdiff_t>(i));
            again = true;
            break;
        }
    }
    all.push_back(w);
}

void ask(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, const Box &box)
{
    const uint32_t at = g_buffer + kMost * kTriBytes;
    const float corners[8] = {box.x1, 1.0e6f, box.z1, 1.0f, box.x0, -1.0e6f, box.z0, 1.0f};
    std::memcpy(rdram + (at & 0x1FFFFFFFu), corners, sizeof(corners));
    const uint32_t count = callGame(rdram, ctx, runtime, kCollect, {kMap, g_buffer, kMost, at});
    if (count >= kMost && box.x1 - box.x0 > 60.0f)
    {
        const float x = 0.5f * (box.x0 + box.x1), z = 0.5f * (box.z0 + box.z1);
        g_asked.insert(g_asked.end(), {{box.x0, box.z0, x, z}, {x, box.z0, box.x1, z}, {box.x0, z, x, box.z1}, {x, z, box.x1, box.z1}});
        return;
    }
    for (uint32_t i = 0; i < std::min(count, kMost); ++i)
    {
        const uint8_t *tri = rdram + ((g_buffer + i * kTriBytes) & 0x1FFFFFFFu);
        int16_t kind, flags;
        std::memcpy(&kind, tri + 0x44, 2);
        std::memcpy(&flags, tri + 0x46, 2);
        if ((flags & 8) == 0 || kind != 2)
            continue;
        float p[3][4];
        std::memcpy(p, tri, sizeof(p));
        const float low = std::min({p[0][1], p[1][1], p[2][1]}), high = std::max({p[0][1], p[1][1], p[2][1]});
        if (high - low > 2.0f)
            continue; // falling, or the side of a pool
        const float area = 0.5f * std::fabs((p[1][0] - p[0][0]) * (p[2][2] - p[0][2]) - (p[2][0] - p[0][0]) * (p[1][2] - p[0][2]));
        add(g_found, {std::min({p[0][0], p[1][0], p[2][0]}), std::min({p[0][2], p[1][2], p[2][2]}),
                      std::max({p[0][0], p[1][0], p[2][0]}), std::max({p[0][2], p[1][2], p[2][2]}), 0.5f * (low + high), area});
    }
}

} // namespace

void describe(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, dq8::gfx::SdlGpuSceneView &view)
{
    static const bool log = std::getenv("RG_SURFACE_LOG") != nullptr;
    if (g_buffer == 0u && (g_buffer = runtime->guestMalloc(kMost * kTriBytes + 64u, 16u)) == 0u)
        return;
    const float *eye = view.eye;
    // Asked again after 50 m, and every few seconds: parts of the map come and go.
    if (g_asked.empty() && (--g_rest <= 0 || std::hypot(eye[0] - g_at[0], eye[2] - g_at[1]) > 1000.0f))
    {
        g_rest = 240;
        g_at[0] = eye[0];
        g_at[1] = eye[2];
        g_found.clear();
        for (float x = -kReach; x < kReach; x += kCell)
            for (float z = -kReach; z < kReach; z += kCell)
                g_asked.push_back({eye[0] + x, eye[2] + z, eye[0] + x + kCell, eye[2] + z + kCell});
    }
    for (int i = 0; i < kAsksPerFrame && !g_asked.empty(); ++i)
    {
        const Box box = g_asked.back();
        g_asked.pop_back();
        ask(rdram, ctx, runtime, box);
        if (g_asked.empty())
        {
            if (log)
            {
                std::fprintf(stderr, "[surfaces] %zu waters around %.0f %.0f %.0f\n", g_found.size(), eye[0], eye[1], eye[2]);
                for (const Water &w : g_found)
                    std::fprintf(stderr, "[surfaces]   y %.1f x %.0f..%.0f z %.0f..%.0f, %.0f%% filled\n", w.y, w.x0, w.x1, w.z0,
                                 w.z1, 100.0f * w.area / std::max((w.x1 - w.x0) * (w.z1 - w.z0), 1.0f));
            }
            g_waters = g_found;
        }
    }
    // The nearest ones.
    const auto away = [&](const Water &w) {
        return std::hypot(std::max({w.x0 - eye[0], eye[0] - w.x1, 0.0f}), std::max({w.z0 - eye[2], eye[2] - w.z1, 0.0f}));
    };
    std::sort(g_waters.begin(), g_waters.end(), [&](const Water &a, const Water &b) { return away(a) < away(b); });
    for (const Water &w : g_waters)
        if (view.waterCount < dq8::gfx::SdlGpuSceneView::kMostWaters)
            view.waters[view.waterCount++] = {w.x0, w.z0, w.x1, w.z1, w.y};

    const uint32_t scene = callGame(rdram, ctx, runtime, kGetScene, {}) & 0x1FFFFFFFu;
    if (scene == 0u)
        return;
    const uint32_t out = g_buffer;
    float sun[4] = {};
    std::memcpy(rdram + (out & 0x1FFFFFFFu), sun, sizeof(sun));
    callGame(rdram, ctx, runtime, kGetSun, {scene, out});
    std::memcpy(sun, rdram + (out & 0x1FFFFFFFu), sizeof(sun));
    const float d[3] = {sun[0] - eye[0], sun[1] - eye[1], sun[2] - eye[2]};
    const float far = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (far > 2000.0f && far < 12000.0f)
    {
        // Held until it has moved a degree: it follows the camera's height a little, and the
        // edges of the shadows would crawl with it.
        static float held[3] = {};
        const float same = (held[0] * d[0] + held[1] * d[1] + held[2] * d[2]) / far;
        if (same < 0.99985f)
            for (int i = 0; i < 3; ++i)
                held[i] = d[i] / far;
        std::copy_n(held, 3, view.sun);
    }
    static int frames = 0;
    if (log && frames++ % 60 == 0)
        std::fprintf(stderr, "[surfaces] eye %.0f %.0f %.0f right %.2f %.2f %.2f down %.2f %.2f %.2f ahead %.2f %.2f %.2f sun %.0f %.0f %.0f\n",
                     eye[0], eye[1], eye[2], view.axes[0], view.axes[1], view.axes[2], view.axes[3], view.axes[4], view.axes[5],
                     view.axes[6], view.axes[7], view.axes[8], sun[0], sun[1], sun[2]);
}

} // namespace rg::surfaces
