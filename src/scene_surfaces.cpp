#include "scene_surfaces.h"
#include "quick_scenes.h"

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
#include "gfx/native/place_logic.h"
#include "place_scan_logic.h"
#include "ps2_runtime.h"
#include "scene_timing.h"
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
// What it does itself: the scene's sky object (ObjRecGetLiveObject by the number at +0x434C),
// and TimeOfDaySunDir(sky, out), the way to the sun by the hour alone.
constexpr uint32_t kGetSky = 0x001C5250u, kSkyNumber = 0x434Cu, kSunDirection = 0x0018D2D0u;
constexpr uint32_t kGameData = 0x004B8B30u, kGameDataParty = 0x18u;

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

constexpr uint32_t kFindBlockId = 0x001E39D0u; // MapFindBlockIdAtPos(map, place)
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

// `known`: the ceilings remembered of the place are asked, around the leader (g_roofOver), and
// `eye` is that place; not in a story scene, which keeps the rules below. Those are solid and
// seen, so however high they hang they are a roof (the temple's hall on Burkaqua): in the five
// recordings of 2026-12-20 indoors has 7 to 9 of them, outdoors none or one.
bool roofed(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, const float eye[3], bool cut, bool scene, bool known, bool settle)
{
    constexpr int kPlaces = 9, kCovered = 7, kOpen = 2, kRounds = 3, kNothing = 8;
    constexpr float kNear = 640.0f, kAround = 120.0f;
    static const bool tell = std::getenv("RG_ROOF_LOG") != nullptr;
    static int next = 0, covered = 0, any = 0, agree = 0, nothing = 0, shaded = 0, walled = 0;
    static bool roof = false;
    if (cut)
    {
        next = covered = any = agree = shaded = walled = 0;
        for (auto &over : dq8::gfx::g_drawnSunward)
            over.store(0.0f, std::memory_order_relaxed);
        for (auto &over : dq8::gfx::g_drawnOver)
            over.store(0.0f, std::memory_order_relaxed);
        for (auto &over : dq8::gfx::g_roofOver)
            over.store(0.0f, std::memory_order_relaxed);
    }
    // The place is known now: answered at once, by what is known.
    if (settle)
        next = covered = any = agree = shaded = walled = 0;
    do
    {
        const float angle = 0.785398f * float(next), r = next == 8 ? 0.0f : kAround;
        const float high = above(rdram, ctx, runtime, eye[0] + r * std::cos(angle), eye[1], eye[2] + r * std::sin(angle));
        const float drawn = (known ? dq8::gfx::g_roofOver : dq8::gfx::g_drawnOver)[next].load(std::memory_order_relaxed);
        g_roofRound.high[next] = high;
        g_roofRound.drawn[next] = drawn;
        const bool here = (high > 0.0f && high < kNear) || (drawn > 0.0f && (known || drawn < kNear));
        covered += here;
        walled += known && !here && drawn < 0.0f;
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
            const bool changes = known ? dq8::gfx::native::logic::underRoof(covered, walled, here, roof) != roof : other;
            agree = changes ? agree + 1 : 0;
            if ((cut || settle) && known)
                roof = dq8::gfx::native::logic::underRoof(covered, walled, here, false);
            else if (cut)
                roof = under || (scene && any == 0);
            else if (agree >= kRounds)
                roof = !roof;
            else if (nothing >= kNothing)
                roof = true;
            if (agree >= kRounds)
                agree = 0;
            if (tell)
                std::fprintf(stderr, "[roof] %d covered of %d, %d shaded, %d walled, %s%s\n", covered, any, shaded, walled, roof ? "a roof" : "open", scene ? ", a scene" : "");
            g_roofRound.covered = covered;
            g_roofRound.any = any;
            g_roofRound.shaded = shaded;
            g_roofRound.answer = roof;
            std::copy_n(eye, 3, g_roofRound.at);
            g_roofReport = g_roofRound;
            next = covered = any = shaded = walled = 0;
            break;
        }
    } while (cut || settle);
    return roof;
}

uint32_t g_frame = 10u, g_sceneAt = 0u;

// The game's look whether an object of the map is in the camera's view, with and without what
// hides it.
constexpr uint32_t kInViewUnhidden = 0x00194100u, kInView = 0x00194200u, kWorldSphere = 0x001943A0u;
PS2Runtime::RecompiledFunction g_inViewUnhidden = nullptr, g_inView = nullptr;
placescan::logic::Scan g_scan;
placescan::logic::Arrival g_arrival;
bool g_scanning = false;

bool g_pieceWanted = false;

// Told yes only for what lies outside the picture: what the game hides inside it (behind its
// hiding planes, or put away before the camera) must stay hidden, though it was never seen.
void looked(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, bool unhidden)
{
    const auto original = unhidden ? g_inViewUnhidden : g_inView;
    const uint32_t object = getRegU32(ctx, 4), back = getRegU32(ctx, 31);
    static bool asking = false;
    if (g_scanning && !asking)
        g_pieceWanted = g_pieceWanted || g_scan.wants(object);
    if (g_scanning && !asking && g_scan.shows(object))
    {
        asking = true;
        const ClockStands stands(runtime);
        const bool outside = callGame(rdram, ctx, runtime, kInView, {object}) == 0u;
        asking = false;
        if (outside)
        {
            ctx->r[2] = _mm_set_epi64x(0, 1);
            ctx->pc = back;
            return;
        }
    }
    original(rdram, ctx, runtime);
    if (g_scanning && !asking && ctx->pc == back && getRegU32(ctx, 2) == 0u)
        g_scan.passed(object);
}
// Each part of a model is looked at once more on its own, by its box against the picture's four
// sides and then its near and far (0x14FED0: how far its middle is from them, its reach towards
// them), and left out one by one: Salgin's cloths over the plaza are parts of the plaza.
constexpr uint32_t kModelParts = 0x0014F760u, kPartSides = 0x0014FED0u;
constexpr uint32_t kSidesAt = 0x3D0u, kNearFarAt = 0x410u, kViewCamera = 0xF20u;
PS2Runtime::RecompiledFunction g_modelParts = nullptr, g_partSides = nullptr;
uint32_t g_openCamera = 0u;                // the camera whose picture leaves no part out now

// The object's own draw, and the two the map draws it lit by (each a jump into 0x1947F0, which
// a hook there does not see).
constexpr uint32_t kObjectDraw = 0x00194700u, kObjectDrawLit = 0x00187F50u, kObjectDrawLit2 = 0x00188580u;
PS2Runtime::RecompiledFunction g_objectDraw = nullptr, g_objectDrawLit = nullptr, g_objectDrawLit2 = nullptr;
bool g_openObject = false; // the object of the map drawn now is drawn with all its parts

// One model may stand in many places: the object that holds it is what is known, not the model.
void objectDraw(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, PS2Runtime::RecompiledFunction original)
{
    struct Open
    {
        explicit Open(bool on) { g_openObject = on; }
        ~Open() { g_openObject = false; }
    } open(g_scanning && g_scan.opensParts(getRegU32(ctx, 4)));
    original(rdram, ctx, runtime);
}
void drawObject(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) { objectDraw(rdram, ctx, runtime, g_objectDraw); }
void drawObjectLit(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) { objectDraw(rdram, ctx, runtime, g_objectDrawLit); }
void drawObjectLit2(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) { objectDraw(rdram, ctx, runtime, g_objectDrawLit2); }

void modelParts(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t view = getRegU32(ctx, 5);
    if (!g_openObject || view == 0u)
        return g_modelParts(rdram, ctx, runtime);
    struct Open
    {
        explicit Open(uint32_t camera) { g_openCamera = camera; }
        ~Open() { g_openCamera = 0u; }
    } open(*reinterpret_cast<const uint32_t *>(rdram + ((view + kViewCamera) & 0x1FFFFFFFu)));
    g_modelParts(rdram, ctx, runtime);
}
void partSides(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t off = getRegU32(ctx, 4), reach = getRegU32(ctx, 5), sides = getRegU32(ctx, 6);
    g_partSides(rdram, ctx, runtime);
    if (g_openCamera == 0u || (sides != g_openCamera + kSidesAt && sides != g_openCamera + kNearFarAt))
        return;
    // Left out where reach <= -off: `off` made just enough; `reach` is used again.
    float a[4], b[4];
    std::memcpy(a, rdram + (off & 0x1FFFFFFFu), sizeof(a));
    std::memcpy(b, rdram + (reach & 0x1FFFFFFFu), sizeof(b));
    for (int i = 0; i < 4; ++i)
        if (b[i] <= -a[i])
            a[i] = 1.0f + std::fabs(b[i]) * 1.001f;
    std::memcpy(rdram + (off & 0x1FFFFFFFu), a, sizeof(a));
}

// The game's look at one piece of the map. With +0x554 set it is left out whole by its box, before
// anything in it is asked about.
constexpr uint32_t kPieceSeen = 0x001886B0u, kPieceHasBox = 0x554u;
PS2Runtime::RecompiledFunction g_pieceSeen = nullptr;
void pieceSeen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t piece = getRegU32(ctx, 4);
    uint32_t &hasBox = *reinterpret_cast<uint32_t *>(rdram + ((piece + kPieceHasBox) & 0x1FFFFFFFu));
    if (!g_scanning || hasBox == 0u || !g_scan.opens(piece))
        return g_pieceSeen(rdram, ctx, runtime);
    struct Opened
    {
        uint32_t &at, was;
        explicit Opened(uint32_t &a) : at(a), was(a) { at = 0u; }
        ~Opened() { at = was; }
    } opened(hasBox);
    g_pieceWanted = false;
    g_pieceSeen(rdram, ctx, runtime);
    g_scan.looked(piece, g_pieceWanted);
}
void inViewUnhidden(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) { looked(rdram, ctx, runtime, true); }
void inView(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime) { looked(rdram, ctx, runtime, false); }

// Once a frame: what the scan shows next, and whether the sun still waits. True on the frame the
// place has become known.
bool scanStep(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, const float leader[3], bool followed, bool scene, bool cut)
{
    const bool wanted = g_inView != nullptr && dq8::gfx::g_placeScan.load(std::memory_order_relaxed) &&
                        dq8::gfx::g_roofSticks.load(std::memory_order_relaxed) && dq8::gfx::g_placeMemory.load(std::memory_order_relaxed);
    static uint32_t forgotten = 0u;
    const uint32_t now = dq8::gfx::g_placeForgotten.load(std::memory_order_relaxed);
    static placescan::logic::Ground ground;
    if (cut || now != forgotten || !wanted)
    {
        ground.reset();
        dq8::gfx::g_floorKnown.store(false, std::memory_order_relaxed);
        g_scan.reset();
        g_arrival = {};
        if (wanted && !scene)
            g_arrival.begin();
    }
    forgotten = now;
    if (scene)
        g_arrival = {};
    g_scanning = wanted && followed;
    g_scan.hurry(g_arrival.waits());
    if (g_scanning)
    {
        const ClockStands stands(runtime);
        const uint32_t out = g_buffer;
        g_scan.plan(leader, [&](uint32_t object, float ball[4]) {
            if (callGame(rdram, ctx, runtime, kWorldSphere, {object, out}) == 0u)
                return false;
            std::memcpy(ball, rdram + (out & 0x1FFFFFFFu), 16);
            return std::isfinite(ball[0] + ball[1] + ball[2] + ball[3]);
        });
    }
    return g_arrival.step(g_scanning && g_scan.aroundKnown(),
                          ground.step(g_scan.begun(), dq8::gfx::g_floorKnown.load(std::memory_order_relaxed)));
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (!rg::timing::hookFunction(runtime, kInViewUnhidden, &inViewUnhidden, g_inViewUnhidden) ||
        !rg::timing::hookFunction(runtime, kInView, &inView, g_inView) ||
        !rg::timing::hookFunction(runtime, kPieceSeen, &pieceSeen, g_pieceSeen) ||
        !rg::timing::hookFunction(runtime, kPartSides, &partSides, g_partSides) ||
        !rg::timing::hookFunction(runtime, kModelParts, &modelParts, g_modelParts) ||
        !rg::timing::hookFunction(runtime, kObjectDraw, &drawObject, g_objectDraw) ||
        !rg::timing::hookFunction(runtime, kObjectDrawLit, &drawObjectLit, g_objectDrawLit) ||
        !rg::timing::hookFunction(runtime, kObjectDrawLit2, &drawObjectLit2, g_objectDrawLit2))
        std::fprintf(stderr, "[rg] a place's ceilings are known only once seen\n");
}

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
    // A transporter's own scene is no story scene: the leader stands there, and the place is looked
    // at behind its black picture (Dah 2026-12-24: arriving, no shadows for a second and a half).
    // The whole trip, the black loading between its two scenes too.
    static placescan::logic::Trip trip;
    const bool played = g_frame - g_sceneAt <= 2u;
    trip.step(rg::quickscenes::transporterPlays(rdram), rg::quickscenes::otherScriptPlays(rdram), played);
    const bool sky = (mapFlags & 2u) == 0u, scenePlays = played && !trip.on;
    // The party's leader, for the roof over them and the shadow maps about them.
    const uint32_t leader = rg::smoothmove::leader() & 0x1FFFFFFFu;
    float lead[3] = {};
    const bool there = leader != 0u && leader + 0x7Cu <= PS2_RAM_SIZE;
    if (there)
        std::memcpy(lead, rdram + leader + 0x70u, sizeof(lead));
    // Near enough to the camera to be who it follows: not one left behind in the place before.
    const bool followed = there && std::isfinite(lead[0] + lead[1] + lead[2]) && !scenePlays &&
                          std::hypot(lead[0] - eye[0], lead[1] - eye[1], lead[2] - eye[2]) < 1000.0f;
    const bool memory = dq8::gfx::g_placeMemory.load(std::memory_order_relaxed);
    const bool sticks = followed && dq8::gfx::g_roofSticks.load(std::memory_order_relaxed);
    const float overHead[3] = {lead[0], lead[1] + 40.0f, lead[2]}; // 2 m up
    if (sticks)
        for (int i = 0; i < 3; ++i)
            dq8::gfx::g_roofAt[i].store(overHead[i], std::memory_order_relaxed);
    dq8::gfx::g_roofKnown.store(sticks, std::memory_order_relaxed);
    {
        uint32_t party = 0u;
        int16_t where[2] = {};
        std::memcpy(&party, rdram + kGameData + kGameDataParty, 4);
        party &= 0x1FFFFFFFu;
        if (party != 0u && party + 8u <= PS2_RAM_SIZE)
            std::memcpy(where, rdram + party + 4u, sizeof(where));
        dq8::gfx::g_placeNow.store(uint32_t(uint16_t(where[0])) << 16 | uint16_t(where[1]), std::memory_order_relaxed);
    }
    // And the block of the map, for what each region has of its own (living_logic.h): asked now and then.
    // In a scene it goes by the camera: the leader may be left standing anywhere.
    if (static int asked = 0; cut || ++asked >= 20)
    {
        asked = 0;
        const uint32_t to = g_buffer + kMost * kTriBytes;
        const bool led = there && !scenePlays;
        const float at[4] = {led ? lead[0] : eye[0], led ? lead[1] + 10.0f : eye[1], led ? lead[2] : eye[2], 1.0f};
        std::memcpy(rdram + (to & 0x1FFFFFFFu), at, sizeof(at));
        if (const int32_t block = int32_t(callGame(rdram, ctx, runtime, kFindBlockId, {kMap, to})); block >= 0)
            dq8::gfx::g_blockNow.store(block, std::memory_order_relaxed);
    }
    // A transporter: the leader is elsewhere at once, and the camera glides after them over many
    // frames behind the black picture, so a near one was never a cut.
    static float stood[3] = {};
    const bool jumped = there && std::hypot(lead[0] - stood[0], lead[1] - stood[1], lead[2] - stood[2]) > 400.0f;
    // And what was kept of the place left is let go.
    static uint32_t who = 0u;
    if (there && dq8::gfx::native::logic::leaderTrip(leader == who, std::hypot(lead[0] - stood[0], lead[1] - stood[1], lead[2] - stood[2])))
    {
        dq8::gfx::g_placeTrips.fetch_add(1u, std::memory_order_relaxed);
        if (log)
            std::fprintf(stderr, "[place] a trip to %.0f %.0f %.0f\n", lead[0], lead[1], lead[2]);
    }
    who = there ? leader : who;
    if (there)
        std::copy_n(lead, 3, stood);
    const bool settled = scanStep(rdram, ctx, runtime, lead, followed, scenePlays, cut || jumped), waits = g_arrival.waits();
    const bool roof = sky && roofed(rdram, ctx, runtime, sticks ? overHead : eye, cut, scenePlays, sticks, settled && sticks);
    // Out from under a roof: what was not seen meanwhile casts too.
    static bool under = false;
    if (under && !roof)
        g_scan.reset();
    under = roof;
    static int was = -1;
    if (const int now = !sky ? 0 : roof ? 1 : 2; log && now != was)
    {
        std::fprintf(stderr, "[sun] %s\n", now == 0 ? "no sky" : now == 1 ? "a roof" : "shines");
        was = now;
    }
    // Under a roof the sun goes in three quarters of a second, and comes back as slowly.
    // On arriving it is there at once, behind the black picture (Dah 2026-12-24: none at first).
    static float share = 1.0f;
    share = waits ? 0.0f : cut || settled || !sky ? (roof ? 0.0f : 1.0f) : std::clamp(share + (roof ? -1.0f : 1.0f) / 45.0f, 0.0f, 1.0f);
    view.sunShare = share;
    // Under a roof with the outdoors in sight: the sun stays there, spot by spot (place_logic.h
    // RoofMap), and only what is under the roof loses it (Dah 2026-12-24: from a doorway the garden
    // had no shadows, and coming out of the castle the temple's came in only then).
    static float skyShare = 0.0f;
    static bool outdoors = false;
    const int spots = dq8::gfx::g_openSpots.load(std::memory_order_relaxed);
    outdoors = sticks && sky && !waits && spots >= (outdoors ? dq8::gfx::native::logic::RoofMap::kEnough / 2 : dq8::gfx::native::logic::RoofMap::kEnough);
    skyShare = outdoors ? (cut || settled || share >= 1.0f ? 1.0f : std::min(skyShare + 1.0f / 45.0f, 1.0f)) : 0.0f;
    view.skyShare = skyShare;
    dq8::gfx::g_roofMapped.store(sticks && sky && (roof || g_roofReport.covered > 0), std::memory_order_relaxed);
    if (waits && sky) // the shadows are drawn, so their casters are kept, but not to be seen
        view.sunShare = share = 0.002f;
    static const bool sunFrames = std::getenv("RG_SUN_FRAMES") != nullptr;
    if (sunFrames)
    {
        uint32_t mode = 0u;
        std::memcpy(&mode, rdram + 0x004B51A0u, 4);
        std::fprintf(stderr, "[step] %u mode %u played %d trip %d followed %d jumped %d cut %d waits %d (begun %d ground %d around %d) settled %d roof %d share %.2f leader %.0f %.0f eye %.0f %.0f\n",
                     g_frame, mode, int(played), int(trip.on), int(followed), int(jumped), int(cut), int(waits), int(g_scan.begun()),
                     int(dq8::gfx::g_floorKnown.load(std::memory_order_relaxed)), int(g_scan.aroundKnown()), int(settled), int(roof), share,
                     lead[0], lead[2], eye[0], eye[2]);
    }
    view.roofCovered = g_roofReport.covered;
    view.roofAny = g_roofReport.any;
    view.roofShaded = g_roofReport.shaded;
    view.roofAnswer = g_roofReport.answer;
    std::copy_n(g_roofReport.high, 9, view.roofHigh);
    std::copy_n(g_roofReport.drawn, 9, view.roofDrawn);
    std::copy_n(g_roofReport.at, 3, view.roofAt);
    view.sky = sky;
    view.scene = scenePlays;
    if (!view.scene || !sky)
    {
        dq8::gfx::g_sunwardX.store(0.0f, std::memory_order_relaxed);
        dq8::gfx::g_sunwardZ.store(0.0f, std::memory_order_relaxed);
    }
    if (!sky || (share <= 0.0f && skyShare <= 0.0f && !view.scene))
    {
        static int told = 0;
        if (log && told++ % 60 == 0)
            std::fprintf(stderr, "[surfaces] %s (map flags %x): no sun\n", roof ? "a roof" : "no sky", mapFlags);
        static const bool sunLog = std::getenv("RG_SUN_LOG") != nullptr;
        static uint32_t inside = 0u;
        if (sunLog && ++inside % 60u == 0u)
            std::fprintf(stderr, "[sunlog] place %x no sun: %s, roof %d/%d by %s; a frame: ceilings %u us\n",
                         dq8::gfx::g_placeNow.load(std::memory_order_relaxed), sky ? "a roof" : "no sky", view.roofCovered,
                         view.roofAny, sticks ? "memory" : "sight", dq8::gfx::g_ceilingMicros.exchange(0u) / 60u);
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
    // That was a wrong guess (2026-12-23: it stands 5000 from something nearer the camera, and
    // its height is its own): with effects_place_memory the way is asked of the game's clock.
    float from[3] = {eye[0], eye[1], eye[2]};
    float clock[4] = {};
    bool exact = false;
    if (memory)
    {
        uint32_t number = 0u;
        std::memcpy(&number, rdram + ((scene + kSkyNumber) & 0x1FFFFFFFu), 4);
        const uint32_t skyObject = callGame(rdram, ctx, runtime, kGetSky, {scene, number});
        if (skyObject != 0u)
        {
            std::memcpy(rdram + (out & 0x1FFFFFFFu), clock, sizeof(clock));
            callGame(rdram, ctx, runtime, kSunDirection, {skyObject, out});
            std::memcpy(clock, rdram + (out & 0x1FFFFFFFu), sizeof(clock));
            float way[3];
            exact = logic::sunWayFromClock(clock, way);
            if (exact)
                std::copy_n(way, 3, clock);
        }
    }
    if (exact) // as far off as the game's, from here: the rest goes on as it did
        for (int i = 0; i < 3; ++i)
            sun[i] = eye[i] + 5000.0f * clock[i];
    bool led = !exact && there;
    if (led)
    {
        float way[3];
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
        if (led || exact)
            for (int i = 0; i < 3; ++i)
                held[i] = d[i] / far; // the game's own way: nothing to hold against
        if (share > 0.0f || skyShare > 0.0f)
        {
            std::copy_n(held, 3, view.sun);
            if (led || (exact && followed))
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
    // RG_SUN_LOG=1: what the sun's shadows go by, twice a second and at every change of it.
    static const bool sunLog = std::getenv("RG_SUN_LOG") != nullptr;
    if (sunLog)
    {
        static int beat = 0;
        static uint32_t before = ~0u, since = 0u;
        ++since;
        const uint32_t state = uint32_t(view.hasFocus) | uint32_t(roof) << 1 | uint32_t(exact) << 2 | uint32_t(view.scene) << 3 |
                               uint32_t(cut) << 4 | uint32_t(sticks) << 5;
        if (state != before || ++beat % 30 == 0)
        {
            std::fprintf(stderr,
                         "[sunlog] place %x eye %.0f %.0f %.0f leader %.0f %.0f %.0f %s way %.3f %.3f %.3f %s share %.2f roof %s %d/%d by %s%s%s "
                         "casters drawn %u kept %u needed %u let go %u; a frame: ceilings %u us, casters %u us, mirror %u us (%u drawn, %u kept)\n",
                         dq8::gfx::g_placeNow.load(std::memory_order_relaxed), eye[0], eye[1], eye[2], lead[0], lead[1], lead[2],
                         view.hasFocus ? "followed" : "not used", view.sun[0], view.sun[1], view.sun[2], exact ? "clock" : led ? "leader" : "camera",
                         share, roof ? "yes" : "no", view.roofCovered, view.roofAny, sticks ? "memory" : "sight", view.scene ? " scene" : "",
                         cut ? " cut" : "", dq8::gfx::g_castersDrawn.load(std::memory_order_relaxed),
                         dq8::gfx::g_castersKept.load(std::memory_order_relaxed), dq8::gfx::g_castersNeeded.load(std::memory_order_relaxed),
                         dq8::gfx::g_castersLetGo.load(std::memory_order_relaxed), dq8::gfx::g_ceilingMicros.exchange(0u) / since,
                         dq8::gfx::g_keepMicros.exchange(0u) / since, dq8::gfx::g_mirrorMicros.exchange(0u) / since,
                         dq8::gfx::g_mirrorDrawn.exchange(0u), dq8::gfx::g_mirrorKept.exchange(0u));
            since = 0u;
        }
        before = state;
    }
    static int frames = 0;
    if (log && frames++ % 60 == 0)
        std::fprintf(stderr, "[surfaces] eye %.0f %.0f %.0f right %.2f %.2f %.2f down %.2f %.2f %.2f ahead %.2f %.2f %.2f sun %.0f %.0f %.0f\n",
                     eye[0], eye[1], eye[2], view.axes[0], view.axes[1], view.axes[2], view.axes[3], view.axes[4], view.axes[5],
                     view.axes[6], view.axes[7], view.axes[8], sun[0], sun[1], sun[2]);
}

} // namespace rg::surfaces
