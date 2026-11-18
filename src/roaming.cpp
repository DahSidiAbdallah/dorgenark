#include "roaming.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <vector>

#include "game_call.h"
#include "ps2_runtime.h"
#include "scene_timing.h"
#include "smooth_move.h"

// Roaming encounters: battles you can see coming and choose, in place of random ones.
//
// Random battles: while exploring, TaskAddEncountDist feeds CharaSysEncounterDistTick
// (0x3A5890: a0 the encounter state, f12 the distance walked) which counts a double at
// +0x20 down and, at zero, queues a battle with CharaSysQueueEncounter(state, -1)
// (0x3A5730). It counts only where battles happen: the character system (0x4837C0) up
// and not held (its +0x20 -> +0x24C bit 0 clear), the state's +4 bits 0 and 2 set, the
// game exploring (mode 6) and the area's encounter record there (PartyGetEncounterRec,
// 0x3CB040, of the system's +0x18). With roaming on the count is held, and the battle is
// queued the same way when the leader touches a roaming presence.
//
// The presences: the game's own orb sprite (the one floating over people with an orb,
// NpcObjDrawIcons), tinted a dark red, a soft halo under a brighter core, pulsing as the
// game's orbs do, low over the ground. They appear 15 to 40 m away\n on ground the leader
// has walked (so never in a wall), drift between such points, and close in when the
// leader comes within 9 m. Drawn once a frame after the status task (TaskDrawStatus,
// 0x2058B0), with the draw calls NpcObjDrawIcons makes: the orb atlas (name at 0x461E00,
// group 0x338), a sprite with alpha blend and the depth test.
namespace rg::roaming
{
namespace
{

using Clock = std::chrono::steady_clock;

constexpr uint32_t kDistTick = 0x003A5890u;
constexpr uint32_t kQueueEncounter = 0x003A5730u;
constexpr uint32_t kCharaSys = 0x004837C0u;
constexpr uint32_t kGetEncounterRec = 0x003CB040u;
constexpr uint32_t kGameMode = 0x004B51A0u;
constexpr uint32_t kModeField = 6u;

constexpr uint32_t kTaskDrawStatus = 0x002058B0u;
constexpr uint32_t kProject = 0x0015D160u;
constexpr uint32_t kGetDrawCtx = 0x0015DE80u;
constexpr uint32_t kGetNameTable = 0x0015DE40u;
constexpr uint32_t kFindByName = 0x00159FB0u;
constexpr uint32_t kAddTexLoad = 0x001418C0u;
constexpr uint32_t kBeginPrim = 0x00141B00u;
constexpr uint32_t kEndPrim = 0x00141A20u;
constexpr uint32_t kSetOriginMode = 0x0013E2F0u;
constexpr uint32_t kSetTextured = 0x0013E400u;
constexpr uint32_t kSetAlphaBlend = 0x0013E500u;
constexpr uint32_t kSetBlendMode = 0x0013E4F0u;
constexpr uint32_t kEnableAlphaTest = 0x0013E4D0u;
constexpr uint32_t kSetGouraud = 0x0013E3B0u;
constexpr uint32_t kSetTexFilter = 0x0013E3D0u;
constexpr uint32_t kSetZWriteMask = 0x0013E430u;
constexpr uint32_t kSetFrameMask = 0x0013E420u;
constexpr uint32_t kEnableZTest = 0x0013E460u;
constexpr uint32_t kSetUseUV = 0x0013E3E0u;
constexpr uint32_t kOpenPrim = 0x0013F730u;
constexpr uint32_t kSetTexture = 0x0013EC00u;
constexpr uint32_t kSetRGBAQ = 0x0013EE40u;
constexpr uint32_t kSetUV = 0x0013ED60u;
constexpr uint32_t kSetXYZ = 0x0013EF10u;
constexpr uint32_t kClose = 0x0013F5B0u;
constexpr uint32_t kOrbAtlasName = 0x00461E00u;
constexpr uint32_t kOrbGroup = 0x338u;
constexpr uint32_t kPrimSprite = 6u;
// The magenta orb's cell on the atlas (NpcObjDrawIcons' flag 0x10).
constexpr int kOrbU = 0xAA;
constexpr int kOrbV = 0x14;

// The leader's position (+0x70).
constexpr uint32_t kPos = 0x70u;

// Distances in the game's units (centimetres).
constexpr float kPathStep = 100.0f;
constexpr size_t kPathMax = 600u;
float kSpawnNear = 1500.0f, kSpawnFar = 4000.0f; // RG_ROAM_NEAR=metres (tests)
constexpr float kApart = 800.0f;
constexpr float kWanderReach = 1200.0f;
constexpr float kWanderSpeed = 110.0f;
constexpr float kNotice = 900.0f;
constexpr float kChaseSpeed = 260.0f;
constexpr float kTouch = 150.0f;
constexpr float kForget = 6000.0f;
constexpr float kHover = 45.0f;
constexpr size_t kMaxPresences = 3u;

struct Point
{
    float x, y, z;
};

struct Presence
{
    Point at;
    Point home;
    Point to;
    float phase;
};

PS2Runtime::RecompiledFunction g_distTick = nullptr;
PS2Runtime::RecompiledFunction g_drawStatus = nullptr;
std::atomic<bool> g_enabled{false};
uint32_t g_state = 0u;
bool g_allowed = false;
Clock::time_point g_allowedAt{};
std::vector<Point> g_path;
std::vector<Presence> g_presences;
Clock::time_point g_nextSpawn{};
Clock::time_point g_last{};
Point g_lastLeader{};
bool g_haveLeader = false;
std::mt19937 g_random{20261118u};

template <typename T>
bool read(const uint8_t *rdram, uint32_t address, T &out)
{
    address &= 0x1FFFFFFFu;
    if (address == 0u || address + sizeof(T) > PS2_RAM_SIZE)
        return false;
    std::memcpy(&out, rdram + address, sizeof(T));
    return true;
}

float flat(const Point &a, const Point &b)
{
    return std::hypot(a.x - b.x, a.z - b.z);
}

bool encountersHere(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t state)
{
    uint32_t sys = 0u, inner = 0u, mode = 0u, record = 0u;
    uint8_t held = 0u, bits = 0u;
    if (!read(rdram, kCharaSys, sys) || sys == 0u || !read(rdram, sys + 0x20u, inner) ||
        !read(rdram, inner + 0x24Cu, held) || (held & 1u) || !read(rdram, state + 4u, bits) || !(bits & 1u) ||
        !(bits & 4u) || !read(rdram, kGameMode, mode) || mode != kModeField || !read(rdram, sys + 0x18u, record))
        return false;
    return callGame(rdram, ctx, runtime, kGetEncounterRec, {record}) != 0u;
}

// Exploring where battles happen: the count held, the place noted.
void distTick(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    static int calls = 0;
    if (calls++ < 3)
        std::fprintf(stderr, "[roam] distance tick %d from %08X\n", calls, getRegU32(ctx, 31));
    if (!g_enabled.load(std::memory_order_relaxed))
    {
        g_allowed = false;
        g_distTick(rdram, ctx, runtime);
        return;
    }
    g_state = getRegU32(ctx, 4);
    g_allowed = encountersHere(rdram, ctx, runtime, g_state);
    g_allowedAt = Clock::now();
    setReturnU32(ctx, 0u);
    ctx->pc = getRegU32(ctx, 31);
}

Point randomPathPoint(const Point &around, float near, float far)
{
    std::vector<size_t> fits;
    for (size_t i = 0; i < g_path.size(); ++i)
    {
        const float d = flat(g_path[i], around);
        if (d >= near && d <= far)
            fits.push_back(i);
    }
    if (fits.empty())
        return around;
    return g_path[fits[std::uniform_int_distribution<size_t>(0, fits.size() - 1)(g_random)]];
}

void reset()
{
    g_path.clear();
    g_presences.clear();
    g_nextSpawn = Clock::now() + std::chrono::seconds(4);
}

// The presences' life for this frame; true when one was touched (a battle queued\n).
void update(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, const Point &leader, float seconds)
{
    if (g_haveLeader && flat(leader, g_lastLeader) > 3000.0f)
        reset(); // another area, or a warp
    g_lastLeader = leader;
    g_haveLeader = true;
    if (g_path.empty() || flat(g_path.back(), leader) >= kPathStep)
    {
        g_path.push_back(leader);
        if (g_path.size() > kPathMax)
            g_path.erase(g_path.begin());
    }
    const Clock::time_point now = Clock::now();
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    if (g_presences.size() < kMaxPresences && now >= g_nextSpawn)
    {
        const Point spot = randomPathPoint(leader, kSpawnNear, kSpawnFar);
        bool clear = flat(spot, leader) >= kSpawnNear;
        for (const Presence &other : g_presences)
            clear = clear && flat(other.at, spot) >= kApart;
        static int tries = 0;
        if (!clear && tries++ < 10)
        {
            float far = 0.0f;
            for (const Point &q : g_path)
                far = std::max(far, flat(q, leader));
            std::fprintf(stderr, "[roam] no spot yet: %zu path points, farthest %.0f m\n", g_path.size(),
                         far / 100.0f);
        }
        if (clear)
        {
            g_presences.push_back({spot, spot, spot, unit(g_random) * 6.283f});
            std::fprintf(stderr, "[roam] a presence at %.0f %.0f %.0f, %.0f m away\n", spot.x, spot.y, spot.z,
                         flat(spot, leader) / 100.0f);
        }
        g_nextSpawn = now + std::chrono::milliseconds(6000 + static_cast<int>(unit(g_random) * 6000.0f));
    }
    for (size_t i = 0; i < g_presences.size();)
    {
        Presence &p = g_presences[i];
        p.phase += seconds * 2.4f;
        const float toLeader = flat(p.at, leader);
        if (toLeader > kForget)
        {
            g_presences.erase(g_presences.begin() + static_cast<long>(i));
            continue;
        }
        if (toLeader <= kTouch && std::fabs(p.at.y - leader.y) < 200.0f)
        {
            g_presences.erase(g_presences.begin() + static_cast<long>(i));
            callGame(rdram, ctx, runtime, kQueueEncounter, {g_state, 0xFFFFFFFFu});
            std::fprintf(stderr, "[roam] touched: battle queued\n");
            g_nextSpawn = now + std::chrono::seconds(10);
            continue;
        }
        Point target = p.to;
        float speed = kWanderSpeed;
        if (toLeader <= kNotice)
        {
            target = leader;
            speed = kChaseSpeed;
        }
        else if (flat(p.at, p.to) < 50.0f)
        {
            p.to = randomPathPoint(p.home, 0.0f, kWanderReach);
            target = p.to;
        }
        const float d = flat(p.at, target);
        if (d > 1.0f)
        {
            const float step = std::min(d, speed * seconds) / d;
            p.at.x += (target.x - p.at.x) * step;
            p.at.z += (target.z - p.at.z) * step;
            p.at.y += (target.y - p.at.y) * std::min(1.0f, seconds * 4.0f);
        }
        ++i;
    }
}

// One glowing sprite of the orb atlas, centred on a projected point.
void sprite(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t drawCtx, uint32_t texture,
            int32_t x, int32_t y, int32_t z, int32_t size, uint32_t r, uint32_t g, uint32_t b, uint32_t a)
{
    const uint32_t pkt = callGame(rdram, ctx, runtime, kBeginPrim, {drawCtx});
    if (pkt == 0u)
        return;
    const auto set = [&](uint32_t fn, uint32_t value) { callGame(rdram, ctx, runtime, fn, {pkt, value}); };
    set(kSetOriginMode, 0u);
    set(kSetTextured, 1u);
    set(kSetAlphaBlend, 1u);
    set(kSetBlendMode, 1u);
    set(kEnableAlphaTest, 1u);
    set(kSetGouraud, 1u);
    set(kSetTexFilter, 1u);
    set(kSetZWriteMask, 0u);
    set(kSetFrameMask, 0xFFFFFFFFu);
    set(kEnableZTest, 1u);
    set(kSetUseUV, 1u);
    set(kOpenPrim, kPrimSprite);
    set(kSetTexture, texture);
    callGame(rdram, ctx, runtime, kSetRGBAQ, {pkt, r, g, b, a});
    const int32_t half = size / 2;
    callGame(rdram, ctx, runtime, kSetUV, {pkt, static_cast<uint32_t>(kOrbU + 1), static_cast<uint32_t>(kOrbV + 1)});
    callGame(rdram, ctx, runtime, kSetXYZ,
             {pkt, static_cast<uint32_t>(x - half), static_cast<uint32_t>(y - half), static_cast<uint32_t>(z)});
    callGame(rdram, ctx, runtime, kSetUV,
             {pkt, static_cast<uint32_t>(kOrbU + 0x11), static_cast<uint32_t>(kOrbV + 0x13)});
    callGame(rdram, ctx, runtime, kSetXYZ,
             {pkt, static_cast<uint32_t>(x + half), static_cast<uint32_t>(y + half), static_cast<uint32_t>(z)});
    callGame(rdram, ctx, runtime, kClose, {pkt});
    callGame(rdram, ctx, runtime, kEndPrim, {drawCtx});
}

void draw(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_presences.empty())
        return;
    const uint32_t drawCtx = callGame(rdram, ctx, runtime, kGetDrawCtx, {});
    const uint32_t names = callGame(rdram, ctx, runtime, kGetNameTable, {});
    if (drawCtx == 0u || names == 0u)
        return;
    // AddTexLoad(ctx, group, f12 1.0): the atlas loaded for this frame's draws.
    R5900Context call = *ctx;
    call.f[12] = 1.0f;
    callGame(rdram, &call, runtime, kAddTexLoad, {drawCtx, kOrbGroup});
    const uint32_t texture = callGame(rdram, ctx, runtime, kFindByName, {names, kOrbAtlasName, kOrbGroup});
    if (texture == 0u)
        return;
    const uint32_t scratch = callScratch(ctx);
    for (const Presence &p : g_presences)
    {
        const float world[4] = {p.at.x, p.at.y + kHover + 8.0f * std::sin(p.phase), p.at.z, 1.0f};
        std::memcpy(rdram + ((scratch + 0x40u) & 0x1FFFFFFFu), world, sizeof(world));
        if (callGame(rdram, ctx, runtime, kProject, {scratch, scratch + 0x40u}) == 0u)
            continue;
        int32_t screen[3] = {};
        std::memcpy(screen, rdram + (scratch & 0x1FFFFFFFu), sizeof(screen));
        const float pulse = 0.5f + 0.5f * std::sin(p.phase * 1.7f);
        // Screen units are sixteenths of a pixel: a 40 px halo, a 22 px core.
        sprite(rdram, ctx, runtime, drawCtx, texture, screen[0], screen[1], screen[2], 40 * 16, 0x70u, 0x18u, 0x20u,
               static_cast<uint32_t>(0x28 + 0x18 * pulse));
        sprite(rdram, ctx, runtime, drawCtx, texture, screen[0], screen[1], screen[2], 22 * 16, 0x98u, 0x30u, 0x30u,
               static_cast<uint32_t>(0x60 + 0x20 * pulse));
    }
}

void roam(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime);

void drawStatus(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    // A staged call of the landing marker's comes back into the task's entry with the
    // entry as its return: only a genuine entry runs this, before the task.
    if (getRegU32(ctx, 31) != kTaskDrawStatus)
        roam(rdram, ctx, runtime);
    g_drawStatus(rdram, ctx, runtime);
}

void roam(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const Clock::time_point now = Clock::now();
    const float seconds = std::clamp(std::chrono::duration<float>(now - g_last).count(), 0.0f, 0.1f);
    g_last = now;
    uint32_t mode = 0u;
    const uint32_t leader = rg::smoothmove::leader();
    Point at{};
    const bool exploring = g_enabled.load(std::memory_order_relaxed) && read(rdram, kGameMode, mode) &&
                           mode == kModeField && leader != 0u && read(rdram, leader + kPos, at) &&
                           g_allowed && now - g_allowedAt < std::chrono::seconds(30);
    static int logged = 0;
    if (logged < 12 && (now - g_allowedAt > std::chrono::seconds(1) || !exploring))
    {
        static Clock::time_point lastLog{};
        if (now - lastLog > std::chrono::seconds(5))
        {
            lastLog = now;
            ++logged;
            std::fprintf(stderr, "[roam] state: mode %u leader %08X allowed %d (%.1f s ago) state %08X\n", mode, leader,
                         g_allowed ? 1 : 0, std::chrono::duration<float>(now - g_allowedAt).count(), g_state);
        }
    }
    if (!exploring)
    {
        if (mode == kModeField && (!g_allowed || !g_enabled.load(std::memory_order_relaxed)))
            g_presences.clear();
        return;
    }
    R5900Context call = *ctx;
    update(rdram, &call, runtime, at, seconds);
    draw(rdram, &call, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (const char *near = std::getenv("RG_ROAM_NEAR"))
        kSpawnNear = std::max(1.0f, static_cast<float>(std::atof(near))) * 100.0f;
    if (!rg::timing::hookFunction(runtime, kDistTick, &distTick, g_distTick) ||
        !rg::timing::hookFunction(runtime, kTaskDrawStatus, &drawStatus, g_drawStatus))
    {
        std::fprintf(stderr, "[rg] roaming encounters: hooks missing\n");
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::roaming
