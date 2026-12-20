#include "scene_surfaces.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "game_call.h"
#include "gfx/backends/sdlgpu/sdlgpu_window.h"
#include "ps2_runtime.h"
#include "smooth_move.h"
#include "sun_way_logic.h"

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
std::map<std::pair<int, int>, float> g_kinds; // RG_SURFACE_LOG: level ground by its kind and flags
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
        static const bool tell = std::getenv("RG_SURFACE_LOG") != nullptr;
        float p[3][4];
        if (tell)
        {
            std::memcpy(p, tri, sizeof(p));
            if (std::max({p[0][1], p[1][1], p[2][1]}) - std::min({p[0][1], p[1][1], p[2][1]}) < 2.0f)
                g_kinds[{kind, flags & 0xFFFF}] += 0.5f * std::fabs((p[1][0] - p[0][0]) * (p[2][2] - p[0][2]) - (p[2][0] - p[0][0]) * (p[1][2] - p[0][2]));
        }
        if ((flags & 8) == 0 || kind != 2)
            continue;
        std::memcpy(p, tri, sizeof(p));
        const float low = std::min({p[0][1], p[1][1], p[2][1]}), high = std::max({p[0][1], p[1][1], p[2][1]});
        if (high - low > 2.0f)
            continue; // falling, or the side of a pool
        const float area = 0.5f * std::fabs((p[1][0] - p[0][0]) * (p[2][2] - p[0][2]) - (p[2][0] - p[0][0]) * (p[1][2] - p[0][2]));
        add(g_found, {std::min({p[0][0], p[1][0], p[2][0]}), std::min({p[0][2], p[1][2], p[2][2]}),
                      std::max({p[0][0], p[1][0], p[2][0]}), std::max({p[0][2], p[1][2], p[2][2]}), 0.5f * (low + high), area});
    }
}

// What is straight above a place, by the map's collision: the height of the lowest of it over
// `from`, or 0 for nothing.
float above(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, float x, float y, float z)
{
    const uint32_t at = g_buffer + kMost * kTriBytes;
    const float corners[8] = {x + 5.0f, y + 6000.0f, z + 5.0f, 1.0f, x - 5.0f, y, z - 5.0f, 1.0f};
    std::memcpy(rdram + (at & 0x1FFFFFFFu), corners, sizeof(corners));
    const uint32_t count = callGame(rdram, ctx, runtime, kCollect, {kMap, g_buffer, kMost, at});
    float lowest = 0.0f;
    for (uint32_t i = 0; i < std::min(count, kMost); ++i)
    {
        float p[3][4];
        std::memcpy(p, rdram + ((g_buffer + i * kTriBytes) & 0x1FFFFFFFu), sizeof(p));
        const auto side = [&](int a, int b) { return (p[b][0] - p[a][0]) * (z - p[a][2]) - (p[b][2] - p[a][2]) * (x - p[a][0]); };
        const float s0 = side(0, 1), s1 = side(1, 2), s2 = side(2, 0), all = s0 + s1 + s2;
        if (std::fabs(all) < 1.0e-3f || !((s0 >= 0 && s1 >= 0 && s2 >= 0) || (s0 <= 0 && s1 <= 0 && s2 <= 0)))
            continue;
        const float high = (s1 * p[0][1] + s2 * p[1][1] + s0 * p[2][1]) / all - y;
        if (high > 5.0f && (lowest == 0.0f || high < lowest))
            lowest = high;
    }
    return lowest;
}

// Whether there is a roof over the camera: something less than 32 m above most of nine places
// around it, in the map's collision or among the models drawn (a hall in the city has a ceiling
// in the picture alone). Open places have a lid too, that nobody sees, but further up (34 m and
// more, where the station's ceiling is at 25). Measured in 34 places, 2026-12-19: rooms cover
// all nine, streets and forests up to six. Round a small room the places lie past its walls, with
// nothing above at all: those say nothing while the camera itself is covered. One place is asked a frame, all at once after a cut;
// in between nothing changes, and three rounds must agree, or an arch would blink the shadows.
// A scene looks down on people as often as not, and its room may have no ceiling to be seen: cut to
// a place with nothing above, it has a sun only once open sky shows, by the lid.
// The roof test's last whole round, for the scene recording (SdlGpuSceneView's roof fields); it
// only reports, and nothing reads it back.
struct RoofReport
{
    int covered = -1, any = 0, shaded = 0;
    bool answer = false;
    float high[9] = {}, drawn[9] = {}, at[3] = {};
};
RoofReport g_roofRound, g_roofReport;

bool roofed(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, const float eye[3], bool cut, bool scene)
{
    constexpr int kPlaces = 9, kCovered = 7, kOpen = 2, kRounds = 3, kNothing = 8;
    constexpr float kNear = 640.0f, kAround = 120.0f;
    static const bool tell = std::getenv("RG_ROOF_LOG") != nullptr;
    static int next = 0, covered = 0, any = 0, agree = 0, nothing = 0, shaded = 0;
    static bool roof = false;
    if (cut)
    {
        next = covered = any = agree = shaded = 0;
        for (auto &over : dq8::gfx::g_drawnSunward)
            over.store(0.0f, std::memory_order_relaxed);
        for (auto &over : dq8::gfx::g_drawnOver)
            over.store(0.0f, std::memory_order_relaxed);
    }
    do
    {
        const float angle = 0.785398f * float(next), r = next == 8 ? 0.0f : kAround;
        const float high = above(rdram, ctx, runtime, eye[0] + r * std::cos(angle), eye[1], eye[2] + r * std::sin(angle));
        const float drawn = dq8::gfx::g_drawnOver[next].load(std::memory_order_relaxed);
        g_roofRound.high[next] = high;
        g_roofRound.drawn[next] = drawn;
        const bool here = (high > 0.0f && high < kNear) || (drawn > 0.0f && drawn < kNear);
        covered += here;
        shaded += scene && dq8::gfx::g_drawnSunward[next].load(std::memory_order_relaxed) > 0.0f;
        any += high > 0.0f || drawn > 0.0f;
        if (++next == kPlaces)
        {
            // A scene in no place at all, a void or a vision. Up at the sky one looks for less long.
            nothing = scene && any == 0 ? nothing + 1 : 0;
            // `here` is the last place, straight above.
            // In a scene a third of a roof makes it a hut: its floor has the light painted on.
            // In a scene also what hangs between it and the sun, however far off: the shell of a
            // vision would lay its shadow over all there is.
            const bool under = covered >= (scene ? kOpen + 1 : kCovered) || shaded == kPlaces || (here && covered >= 3 && covered * 5 >= any * 4);
            const bool other = roof ? covered <= kOpen && shaded <= kCovered && (!scene || any >= kCovered) : under;
            agree = other ? agree + 1 : 0;
            if (cut)
                roof = under || (scene && any == 0);
            else if (agree >= kRounds)
                roof = !roof;
            else if (nothing >= kNothing)
                roof = true;
            if (agree >= kRounds)
                agree = 0;
            if (tell)
                std::fprintf(stderr, "[roof] %d covered of %d, %d shaded, %s%s\n", covered, any, shaded, roof ? "a roof" : "open", scene ? ", a scene" : "");
            g_roofRound.covered = covered;
            g_roofRound.any = any;
            g_roofRound.shaded = shaded;
            g_roofRound.answer = roof;
            std::copy_n(eye, 3, g_roofRound.at);
            g_roofReport = g_roofRound;
            next = covered = any = shaded = 0;
            break;
        }
    } while (cut);
    return roof;
}

uint32_t g_frame = 10u, g_sceneAt = 0u;

} // namespace

void sceneStep()
{
    g_sceneAt = g_frame;
}

void describe(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, dq8::gfx::SdlGpuSceneView &view)
{
    static const bool log = std::getenv("RG_SURFACE_LOG") != nullptr;
    if (g_buffer == 0u && (g_buffer = runtime->guestMalloc(kMost * kTriBytes + 64u, 16u)) == 0u)
        return;
    ++g_frame;
    const float *eye = view.eye;
    // A cut to another place: its waters are not these.
    static float last[3] = {1.0e9f, 0.0f, 0.0f};
    const bool cut = std::hypot(eye[0] - last[0], eye[1] - last[1], eye[2] - last[2]) > 1500.0f;
    if (cut)
    {
        g_waters.clear();
        g_asked.clear();
        g_rest = 0;
    }
    std::copy_n(eye, 3, last);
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
                std::string kinds;
                for (const auto &[what, area] : g_kinds)
                    kinds += " " + std::to_string(what.first) + "/" + std::to_string(what.second) + "=" + std::to_string(int(area / 400.0f));
                g_kinds.clear();
                // What the camera stands over: the highest ground below it.
                const uint32_t to = g_buffer + kMost * kTriBytes;
                const float corners[8] = {eye[0] + 5.0f, eye[1], eye[2] + 5.0f, 1.0f, eye[0] - 5.0f, eye[1] - 400.0f, eye[2] - 5.0f, 1.0f};
                std::memcpy(rdram + (to & 0x1FFFFFFFu), corners, sizeof(corners));
                const uint32_t count = callGame(rdram, ctx, runtime, kCollect, {kMap, g_buffer, kMost, to});
                float best = -1.0e9f;
                int16_t here[2] = {-1, -1};
                for (uint32_t t = 0; t < std::min(count, kMost); ++t)
                {
                    const uint8_t *tri = rdram + ((g_buffer + t * kTriBytes) & 0x1FFFFFFFu);
                    float p[3][4];
                    std::memcpy(p, tri, sizeof(p));
                    const float high = std::max({p[0][1], p[1][1], p[2][1]});
                    if (high < eye[1] && high > best && high - std::min({p[0][1], p[1][1], p[2][1]}) < 8.0f)
                    {
                        best = high;
                        std::memcpy(here, tri + 0x44, sizeof(here));
                    }
                }
                std::fprintf(stderr, "[kinds] under %d/%d all%s\n", here[0], here[1], kinds.c_str());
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

    // No sun where the map has no sky over it (the bit MapMgrDrawSky leaves the sky out by):
    // caves, ships and rooms still name a sun, and their roofs put everything in its shadow.
    uint32_t mapFlags = 0u;
    std::memcpy(&mapFlags, rdram + kMap + 0x60u, 4);
    const bool sky = (mapFlags & 2u) == 0u, roof = sky && roofed(rdram, ctx, runtime, eye, cut, g_frame - g_sceneAt <= 2u);
    static int was = -1;
    if (const int now = !sky ? 0 : roof ? 1 : 2; log && now != was)
    {
        std::fprintf(stderr, "[sun] %s\n", now == 0 ? "no sky" : now == 1 ? "a roof" : "shines");
        was = now;
    }
    // Under a roof the sun goes in three quarters of a second, and comes back as slowly.
    static float share = 1.0f;
    share = cut || !sky ? (roof ? 0.0f : 1.0f) : std::clamp(share + (roof ? -1.0f : 1.0f) / 45.0f, 0.0f, 1.0f);
    view.sunShare = share;
    view.roofCovered = g_roofReport.covered;
    view.roofAny = g_roofReport.any;
    view.roofShaded = g_roofReport.shaded;
    view.roofAnswer = g_roofReport.answer;
    std::copy_n(g_roofReport.high, 9, view.roofHigh);
    std::copy_n(g_roofReport.drawn, 9, view.roofDrawn);
    std::copy_n(g_roofReport.at, 3, view.roofAt);
    view.sky = sky;
    view.scene = g_frame - g_sceneAt <= 2u;
    if (!view.scene || !sky)
    {
        dq8::gfx::g_sunwardX.store(0.0f, std::memory_order_relaxed);
        dq8::gfx::g_sunwardZ.store(0.0f, std::memory_order_relaxed);
    }
    if (!sky || (share <= 0.0f && !view.scene))
    {
        static int told = 0;
        if (log && told++ % 60 == 0)
            std::fprintf(stderr, "[surfaces] %s (map flags %x): no sun\n", roof ? "a roof" : "no sky", mapFlags);
        return;
    }
    const uint32_t scene = callGame(rdram, ctx, runtime, kGetScene, {}) & 0x1FFFFFFFu;
    if (scene == 0u)
        return;
    const uint32_t out = g_buffer;
    float sun[4] = {};
    std::memcpy(rdram + (out & 0x1FFFFFFFu), sun, sizeof(sun));
    callGame(rdram, ctx, runtime, kGetSun, {scene, out});
    std::memcpy(sun, rdram + (out & 0x1FFFFFFFu), sizeof(sun));
    // The game's sun stands 5000 from the party's leader (SceneGetSunPos): measured from the
    // leader, its way is the game's own, the same wherever the camera is. Where the leader is not
    // known, or the sun is not that far from them, from the camera as before.
    const uint32_t leader = rg::smoothmove::leader() & 0x1FFFFFFFu;
    float from[3] = {eye[0], eye[1], eye[2]}, lead[3] = {};
    bool led = leader != 0u && leader + 0x7Cu <= PS2_RAM_SIZE;
    if (led)
    {
        float way[3];
        std::memcpy(lead, rdram + leader + 0x70u, sizeof(lead));
        led = logic::sunWayFromLeader(sun, lead, way);
    }
    if (led)
        std::copy_n(lead, 3, from);
    const float d[3] = {sun[0] - from[0], sun[1] - from[1], sun[2] - from[2]};
    const float far = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (far > 2000.0f && far < 12000.0f)
    {
        // Held for the place: the game's sun stands 5000 from the leader, so seen from the camera,
        // a few metres off and turning about him, its way swings by up to about 3 degrees. Moved
        // on at every degree, every shadow jumped and changed its shape as the camera turned
        // (Dah 2026-12-19). Now taken afresh only after a cut to another place, or when it has
        // moved more than 8 degrees (the game moving its sun, not the camera).
        static float held[3] = {};
        const float same = (held[0] * d[0] + held[1] * d[1] + held[2] * d[2]) / far;
        if (cut || same < 0.990f)
            for (int i = 0; i < 3; ++i)
                held[i] = d[i] / far;
        if (led)
            for (int i = 0; i < 3; ++i)
                held[i] = d[i] / far; // the game's own way: nothing to hold against
        if (share > 0.0f)
        {
            std::copy_n(held, 3, view.sun);
            if (led)
            {
                std::copy_n(lead, 3, view.focus);
                view.hasFocus = true;
            }
        }
        if (view.scene && held[1] > 0.1f)
        {
            dq8::gfx::g_sunwardX.store(held[0] / held[1], std::memory_order_relaxed);
            dq8::gfx::g_sunwardZ.store(held[2] / held[1], std::memory_order_relaxed);
        }
    }
    static int frames = 0;
    if (log && frames++ % 60 == 0)
        std::fprintf(stderr, "[surfaces] eye %.0f %.0f %.0f right %.2f %.2f %.2f down %.2f %.2f %.2f ahead %.2f %.2f %.2f sun %.0f %.0f %.0f\n",
                     eye[0], eye[1], eye[2], view.axes[0], view.axes[1], view.axes[2], view.axes[3], view.axes[4], view.axes[5],
                     view.axes[6], view.axes[7], view.axes[8], sun[0], sun[1], sun[2]);
}

} // namespace rg::surfaces
