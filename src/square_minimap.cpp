#include "square_minimap.h"

#include "companion_talk.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>
#include <unordered_set>
#include <unordered_map>
#include <mutex>
#include <filesystem>
#include <string>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>

#include "full_map.h"
#include "field_pace.h"
#include "game_call.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "loading_screen.h"
#include "save_marks_logic.h"
#include "scene_timing.h"
#include "square_minimap_logic.h"
#include "transporter_reward.h"
#include "watchdog.h"
#include "widescreen.h"

namespace rg::squareminimap
{
// The stairs found in the collision, drawn in the chest pass (defined below).
void stairsInPass(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime);

namespace
{

constexpr uint32_t kDrawEntry = 0x00325720u;
constexpr uint32_t kSetRGBAQ = 0x0013EE40u;
// The composite's texture filter (GsPktSetTexFilter from 0x327D28, nearest): zoomed out,
// nearest drops the corridors' thin edges into steps; filtered, they stay smooth.
constexpr uint32_t kSetTexFilter = 0x0013E3D0u;
constexpr uint32_t kCompositeFilterReturn = 0x00327D30u;
// The people's pass: IterNext from 0x327078 hands it each person's record (+0x08 its
// kind, 2 or 4 for the pointer above the head; +0x48 its flags, 1 shown, 2/4/8/0x10 the
// orb above the head, NpcObjDrawIcons; +0x56 bit 0 shown), its dot's colour set from
// 0x32703C. A person with an orb but no pointer is let through, its dot in the orb's
// colour; the record's kind is put back with the next person.
constexpr uint32_t kIterNext = 0x00370040u;
constexpr uint32_t kPeopleNextReturn = 0x00327080u;
constexpr uint32_t kPeopleColourReturn = 0x00327044u;
constexpr uint32_t kPersonKind = 0x08u;
constexpr uint32_t kPersonFlags = 0x48u;
// +0x56 bit 0: the people's pass also wants it (Silma still had no dot with the others lent).
constexpr uint32_t kPersonShown = 0x56u;
// The corner map's window, 160 by 144 (MinimapSetNormalView): square here.
constexpr uint32_t kSetWinSize = 0x00324C50u;
constexpr int32_t kNormalWidth = 0xA0, kNormalHeight = 0x90, kSquare = 0x90;
constexpr int32_t kFullWidth = 0x1E0, kFullHeight = 0x180;
// Zoomed out: the game is given a window larger than the square, which it fills and clips
// its icons to (a zoom of the picture alone showed past the window, where nothing is filled
// and the icons are cut), and the composite is brought down to the square on the frame.
constexpr int32_t kWindow = 230;
constexpr int32_t kSourceX = 512 - kWindow - 24, kSourceY = 448 - kWindow - 34;
// What the square shows now: kWindow, or more for a larger place (logic::mapWindow), and how
// far from the leader its middle is, in the world (holdStill).
float g_window = float(kWindow);
float g_shift[2] = {0.0f, 0.0f};
float shrink()
{
    return float(kSquare) / g_window;
}
// Its place (MinimapSetScreenAnchorPos, -1 for the game's: the frame's width less 0xD2):
// nearer the right edge, as far in from it as the button guide.
constexpr uint32_t kSetAnchor = 0x00324CA0u;
constexpr int32_t kFrameWidth = 512, kRightMargin = 24;
// The window's corner and size in the minimap (MinimapSetScreenAnchorPos, MinimapSetWinSize).
constexpr uint32_t kSetXYZf = 0x0013F060u;
// MinimapEmitQuadTris(-, packet, corners x4, t2 x, t3 y, ...): an icon, about (x, y). After
// the composite they go straight onto the frame (the leader's arrow, the markers), and move
// with the narrowed window.
constexpr uint32_t kEmitQuadTris = 0x00324E20u;
// MinimapEmitSprite(-, packet, a2 corner, a3 corner, x, y, t2 u, t3 v, ...): an icon as a
// sprite, its two corners about (x, y). The chests' (u 0x34, v 0, 8 texels) and the people's
// (0, 0x32, 14) are drawn larger: they are the smallest and the ones looked for.
constexpr uint32_t kEmitSprite = 0x00324D30u;
constexpr float kChestGrow = 2.1f, kPersonGrow = 1.45f;
// All of them a little larger on the corner map, whose picture is brought down.
constexpr float kCornerGrow = 1.15f;
constexpr uint32_t kOrbPersonU = 0x10u;
// A quarry's circle: its "?" (prompt_regions.cpp), its red.
constexpr uint32_t kBountyU = 0x20u;
constexpr uint32_t kBountyRed[3] = {0xFFu, 0x30u, 0x28u};
// The insect cages (0x20, 0x12) a little larger too, and the objective's star larger still,
// its size steady. The star is drawn from 0x32799C
// (returning to kStarReturn), at v 0x12 on the objective's floor (yellow), 0x22 off it (blue).
constexpr float kStarGrow = 1.4f, kCageGrow = 1.25f, kDoorGrow = 1.1f;
constexpr uint32_t kStarReturn = 0x003279A4u;
constexpr uint32_t kStarHereV = 0x12u, kStarElsewhereV = 0x22u;
// MinimapIsCellExplored(map, cell, who, quadrant): whether a cell of the map has been walked.
// "Reveal Maps": every cell answers yes, so a map shows whole from the first step in it.
constexpr uint32_t kIsCellExplored = 0x00325550u;
// The clear of the map's own picture, and the composite to the screen.
constexpr uint32_t kClearColourReturn = 0x003259A4u;
constexpr uint32_t kCompositeFirst = 0x00327FD4u;
constexpr uint32_t kCompositeLast = 0x003285ECu;
// The minimap: its view (+0x11C: 0 the corner map, 2 the full map).
constexpr uint32_t kView = 0x11Cu;
constexpr uint32_t kGameMode = 0x004B51A0u;
constexpr uint32_t kModeField = 6u;
constexpr uint32_t kModeMenu = 17u;
constexpr uint32_t kModeBattle = 7u;
// The panel: Rogue Galaxy's menu navy, and its border.
constexpr uint32_t kPanelR = 0x14u, kPanelG = 0x1Cu, kPanelB = 0x34u;
// The panel's outer rim, a shade darker (0x38 was heavy on the parchment and showed
// the composite's triangles as streaks at the corners).
constexpr uint32_t kBorderShade = 0x6Cu;

PS2Runtime::RecompiledFunction g_drawEntry = nullptr;
PS2Runtime::RecompiledFunction g_setRGBAQ = nullptr;
PS2Runtime::RecompiledFunction g_setTexFilter = nullptr;
PS2Runtime::RecompiledFunction g_iterNext = nullptr;
PS2Runtime::RecompiledFunction g_setWinSize = nullptr;
PS2Runtime::RecompiledFunction g_slotUpdate = nullptr;
PS2Runtime::RecompiledFunction g_setColor = nullptr;
PS2Runtime::RecompiledFunction g_mesWinBg = nullptr;
PS2Runtime::RecompiledFunction g_mesWinCalcPos = nullptr;
// The corner map's top-left on screen, as its composite was last placed (setXYZf),
// for the message window's band below (mesWinBg).
float g_mapLeft = 1.0e9f, g_mapTop = 1.0e9f;
std::chrono::steady_clock::time_point g_mapPlaced{};
PS2Runtime::RecompiledFunction g_setAnchor = nullptr;
PS2Runtime::RecompiledFunction g_setXYZf = nullptr;
PS2Runtime::RecompiledFunction g_emitQuadTris = nullptr;
PS2Runtime::RecompiledFunction g_emitSprite = nullptr;
PS2Runtime::RecompiledFunction g_isCellExplored = nullptr;
// The objective, from the minimap's star: 0 on this floor, 1 above, -1 below; and when seen.
std::atomic<int> g_objectiveFloor{0};
std::atomic<double> g_objectiveSeen{-1.0};
// The current floor's height range (below, above), seen on every pass of the corner map, so an
// objective too far for the map to draw its star still gets its floor (the readout's arrow).
std::atomic<float> g_floorLow{0.0f}, g_floorHigh{0.0f};
std::atomic<double> g_floorSeen{-1.0};
std::atomic<bool> g_reveal{true};
// The record whose kind was lent the pointer's bit, and the next dot's colour.
uint32_t g_lent = 0u;
int16_t g_lentKind = 0;
int32_t g_lentFlags = 0;
uint8_t g_lentShown = 0;
uint32_t g_dot[3] = {0x80u, 0x80u, 0x80u};
std::atomic<bool> g_enabled{true};
// The maps drawn in relief (raised rooms): setRelief.
std::atomic<bool> g_relief{true};
// The map entry being drawn, told by its place and size (each floor of each area its own).
uint64_t g_entryKey = 0u;
// Armed by each MinimapDrawEntry, drawn at its chest pass's first IterNext (stairsInPass).
bool g_stairsPending = false;
constexpr uint32_t kChestIterReturn = 0x00326B88u;

// The game thread's: the corner map is being drawn now, and the window's alpha.
bool g_active = false;
// The game's own corner map is being drawn ("New Maps" off): only its shape is kept, on a
// frame shown wider than 4:3.
bool g_plain = false;
// The people's part (orb people and their dots): the corner map and the full-screen one.
bool g_people = false;
// Exploring now: only then do the orb people seen go stale (in a menu the world, and
// so its orb icons, is not drawn).
bool g_inField = true;
void watchFieldFlags(const uint8_t *rdram, uint32_t mode);
// The people pass is on a remembered copy (nextMark).
bool g_passCopyShown = false;
uint32_t g_revealPerson = 0u;       // the record the reward reveals that the pass is on
bool g_passReveal = false;
bool g_passBounty = false;          // the pass is on a quarry's circle
int32_t g_bountyBlock = -1;         // its block
bool g_bountyOtherFloor = false;    // on the floor the picker has turned to
// Where the map is turned to (the minimap's +0x10): the leader, the picked transporter,
// or the Teleport page's choice.
float g_pageCentre[3] = {};         // the people pass is on a record the reward reveals
bool g_chestCopy = false;          // the chest pass is on a copy
// For the watchdog (watchdog.h): the corner map's pass is being watched, and the person's
// record the people pass is on (0 outside it, and on a quarry's circle).
bool g_watchPass = false;
uint32_t g_watchRecord = 0u;
void takeMarks(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime);
void startMapLive();
constexpr uint32_t kChestBlockCheckReturn = 0x003269CCu, kPeopleBlockCheckReturn = 0x00326EF4u, kPeopleExploredReturn = 0x00327024u;
// The frame is shown wider than 4:3 by this much: the window narrows by it to stay square
// on screen.
float g_widen = 1.0f;
uint32_t g_innerAlpha = 0x40u;

bool inComposite(uint32_t ra)
{
    return ra > kCompositeFirst && ra <= kCompositeLast + 8u;
}

// The corner map's middle (a2, the place MinimapDrawEntry draws about) and its window, so
// that the map stands still and the arrow moves (logic::mapMiddle). The game has both ready
// for its full map's scrolling: the arrow goes as far from the middle as the scroll says
// (MinimapGetScaledXZ, answered by getScaledXZ below).
constexpr uint32_t kDrawEntriesFirst = 0x00329460u, kDrawEntriesLast = 0x003295A0u;
constexpr uint32_t kGetScaledXZ = 0x003242B0u, kScaledReturn = 0x00325CDCu;
constexpr uint32_t kWinWidth = 0x112u;
PS2Runtime::RecompiledFunction g_getScaledXZ = nullptr;

// The leader's part of the map as last held, and where it lies in the world.
logic::Place g_placeArt;
float g_placeFrom[2] = {0.0f, 0.0f}, g_placeScale = 0.0f;

// Whether the map has ground drawn at (or a few pixels from) a place in the world: the
// ground below and around a building has slopes of its own that no map shows.
bool onTheMap(float x, float z)
{
    if (!g_placeArt.filled || !(g_placeScale > 0.0f))
        return false;
    for (int i = 0; i < 9; ++i)
    {
        const float px = (x - g_placeFrom[0]) / g_placeScale + float(i % 3 - 1) * 6.0f;
        const float py = (z - g_placeFrom[1]) / g_placeScale + float(i / 3 - 1) * 6.0f;
        const int cx = static_cast<int>(std::floor(px / float(g_placeArt.tile)));
        const int cy = static_cast<int>(std::floor(py / float(g_placeArt.tile)));
        if (cx >= 0 && cy >= 0 && cx < g_placeArt.wide && cy < g_placeArt.high &&
            g_placeArt.art[static_cast<size_t>(cy * g_placeArt.wide + cx)] != 0u)
            return true;
    }
    return false;
}

void holdStill(uint8_t *rdram, const R5900Context *ctx, uint32_t minimap)
{
    g_shift[0] = g_shift[1] = 0.0f;
    g_window = float(kWindow);
    const uint32_t ra = getRegU32(ctx, 31), entry = getRegU32(ctx, 5) & 0x1FFFFFFFu;
    const uint32_t about = getRegU32(ctx, 6) & 0x1FFFFFFFu;
    // The leader's place: the caller's own argument, kept in s0.
    const uint32_t who = getRegU32(ctx, 16) & 0x1FFFFFFFu;
    const bool known = ra > kDrawEntriesFirst && ra < kDrawEntriesLast && entry != 0u && about != 0u && who != 0u &&
                       entry + 0x2Cu <= PS2_RAM_SIZE && about + 12u <= PS2_RAM_SIZE && who + 12u <= PS2_RAM_SIZE &&
                       minimap + 0x180u <= PS2_RAM_SIZE;
    if (known)
    {
        uint32_t cells = 0u;
        int32_t grid[2] = {0, 0}, tile = 0;
        float scale = 0.0f, origin[2], offset[2], leader[3], turn = 0.0f;
        std::memcpy(&cells, rdram + entry, sizeof(cells));
        cells &= 0x1FFFFFFFu;
        std::memcpy(&scale, rdram + entry + 4u, sizeof(scale));
        std::memcpy(origin, rdram + entry + 8u, sizeof(origin));
        std::memcpy(grid, rdram + entry + 0x18u, sizeof(grid));
        std::memcpy(&tile, rdram + entry + 0x28u, sizeof(tile));
        std::memcpy(&offset[0], rdram + minimap + 0x20u, sizeof(float));
        std::memcpy(&offset[1], rdram + minimap + 0x28u, sizeof(float));
        std::memcpy(&turn, rdram + minimap + 0xCCu, sizeof(turn));
        std::memcpy(leader, rdram + who, sizeof(leader));
        if (scale > 0.0f && tile > 0 && tile <= 256 && grid[0] > 0 && grid[1] > 0 && grid[0] <= 512 && grid[1] <= 512 &&
            cells != 0u && cells + static_cast<uint32_t>(grid[0] * grid[1]) * 3u <= PS2_RAM_SIZE && std::isfinite(turn))
        {
            const int turns = static_cast<int>(std::lround(turn / 90.0f)) & 3;
            // The turned grid's corner, as MinimapGetEntryGridOrigin (0x323E40) has it.
            const float wide = float(grid[0] * tile) * scale, high = float(grid[1] * tile) * scale;
            const float corner[2] = {turns == 0   ? origin[0]
                                     : turns == 1 ? origin[1]
                                     : turns == 2 ? -(wide + origin[0])
                                                  : -(high + origin[1]),
                                     turns == 0   ? origin[1]
                                     : turns == 1 ? -(wide + origin[0])
                                     : turns == 2 ? -(high + origin[1])
                                                  : origin[0]};
            float place[2] = {leader[0], leader[2]};
            for (int i = 0; i < 2; ++i)
                g_placeFrom[i] = corner[i] + offset[i];
            g_placeScale = scale;
            const float at[2] = {(place[0] - corner[0] - offset[0]) / scale, (place[1] - corner[1] - offset[1]) / scale};
            // Found again only as the leader steps into another cell, or on another map.
            static std::array<int64_t, 5> s_for{};
            logic::Place &s_place = g_placeArt;
            static float s_stands[2] = {0.0f, 0.0f}, s_middle[2] = {0.0f, 0.0f}, s_window = 0.0f;
            const std::array<int64_t, 5> now = {entry, cells, turns, std::lround(at[0] / float(tile)), std::lround(at[1] / float(tile))};
            const bool sameMap = now[0] == s_for[0] && now[1] == s_for[1] && now[2] == s_for[2] && s_place.filled;
            if (now != s_for)
            {
                s_for = now;
                s_place = logic::mapPlace(rdram + cells, grid[0], grid[1], tile, turns, at[0], at[1]);
            }
            if (s_place.filled)
            {
                // On the same map the square glides to its next place.
                const auto towards = [&](float &value, float target) {
                    value = !sameMap || std::fabs(target - value) < 1.5f ? target : value + (target - value) * 0.1f;
                };
                towards(s_window, std::floor(logic::mapWindow(s_place)));
                g_window = std::floor(s_window);
                logic::mapMiddle(s_place, at, g_window, sameMap, s_stands);
                for (int i = 0; i < 2; ++i)
                {
                    towards(s_middle[i], s_stands[i]);
                    g_shift[i] = (s_middle[i] - at[i]) * scale;
                    place[i] += g_shift[i];
                }
                std::memcpy(rdram + about, &place[0], sizeof(float));
                std::memcpy(rdram + about + 8u, &place[1], sizeof(float));
            }
        }
    }
    const int16_t window = static_cast<int16_t>(g_window);
    const int16_t size[2] = {window, window};
    if (minimap + kWinWidth + 4u <= PS2_RAM_SIZE)
        std::memcpy(rdram + minimap + kWinWidth, size, sizeof(size));
}

// a1 and a2 where the scroll goes, in the picture's pixels.
void getScaledXZ(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31), x = getRegU32(ctx, 5) & 0x1FFFFFFFu, z = getRegU32(ctx, 6) & 0x1FFFFFFFu;
    const uint32_t entry = getRegU32(ctx, 18) & 0x1FFFFFFFu;
    g_getScaledXZ(rdram, ctx, runtime);
    float scale = 0.0f;
    if (!g_active || ra != kScaledReturn || x == 0u || z == 0u || x + 4u > PS2_RAM_SIZE || z + 4u > PS2_RAM_SIZE ||
        entry == 0u || entry + 8u > PS2_RAM_SIZE)
        return;
    std::memcpy(&scale, rdram + entry + 4u, sizeof(scale));
    if (!(scale > 0.0f))
        return;
    const float across = g_shift[0] / scale, down = g_shift[1] / scale;
    std::memcpy(rdram + x, &across, sizeof(across));
    std::memcpy(rdram + z, &down, sizeof(down));
}

// The game sets the corner map's window and place as an area loads (MinimapSetNormalView). With
// "New Maps" changed since, they are set again: the original map kept the new one's larger
// window, and hung off the frame's edge (Dah, 2026-12-17).
void followSwitch(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t minimap)
{
    if (minimap == 0u || minimap + kWinWidth + 4u > PS2_RAM_SIZE)
        return;
    int16_t size[2] = {0, 0};
    std::memcpy(size, rdram + minimap + kWinWidth, sizeof(size));
    const bool games = size[0] == kNormalWidth && size[1] == kNormalHeight;
    const bool ours = size[0] == size[1] && size[0] >= kWindow;
    if (!(g_enabled.load(std::memory_order_relaxed) ? games : ours))
        return;
    // Through setWinSize and setAnchor below, which put ours in their place when on.
    rg::callGame(rdram, ctx, runtime, kSetAnchor, {minimap, 0xFFFFFFFFu, 0xFFFFFFFFu});
    rg::callGame(rdram, ctx, runtime, kSetWinSize, {minimap, uint32_t(kNormalWidth), uint32_t(kNormalHeight)});
}

void drawEntry(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    uint8_t view = 0xFFu;
    uint32_t mode = 0u;
    if (rg::companiontalk::talking())
    {
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    const uint32_t minimap = getRegU32(ctx, 4) & 0x1FFFFFFFu;
    if (minimap != 0u && minimap + kView < PS2_RAM_SIZE)
    {
        view = rdram[minimap + kView];
    }
    std::memcpy(&mode, rdram + kGameMode, sizeof(mode));
    // The corner map's pass before this one is done: the watchdog checks its people.
    if (g_watchPass)
        rg::watchdog::endMapPass();
    // The field's corner map, and the same map while the in-game menu (mode 17) opens
    // and closes over it: left as the game draws it there, it flashed at its own
    // place, centre right, as the menu closed.
    g_active = g_enabled.load(std::memory_order_relaxed) && view == 0u &&
               (mode == kModeField || mode == kModeMenu);
    g_plain = !g_enabled.load(std::memory_order_relaxed) && view == 0u && (mode == kModeField || mode == kModeMenu);
    if (view == 0u)
        followSwitch(rdram, ctx, runtime, minimap);
    // The people and orbs on every map but the battle's: the corner's, the whole map's
    // and the transporter's (its menu runs in another game mode).
    g_people = g_enabled.load(std::memory_order_relaxed) && mode != kModeBattle;
    g_inField = mode == kModeField;
    watchFieldFlags(rdram, mode);
    if (g_active || g_plain)
    {
        // Square on screen: on a frame shown wider than 4:3 a frame pixel is wider than
        // tall, so the composite narrows by as much toward its right edge (setXYZf), its
        // margin from the frame's edge as wide on screen as at 4:3.
        g_widen = std::clamp(rg::widescreen::shownAspect() / (4.0f / 3.0f), 1.0f, 2.67f);
    }
    if (g_active)
        holdStill(rdram, ctx, minimap);
    g_watchPass = g_active;
    g_watchRecord = 0u;
    startMapLive();
    if (g_people)
        takeMarks(rdram, ctx, runtime);
    g_stairsPending = true;
    g_entryKey = 14695981039346656037ull;
    if (const uint32_t entry = getRegU32(ctx, 5) & 0x1FFFFFFFu; entry != 0u && entry + 0x20u <= PS2_RAM_SIZE)
    {
        // Its scale, origin, heights and grid: all but the cells' address.
        for (uint32_t i = 4u; i < 0x20u; ++i)
            g_entryKey = (g_entryKey ^ rdram[entry + i]) * 1099511628211ull;
    }
    if (minimap != 0u && minimap + 0x1Cu < PS2_RAM_SIZE)
        std::memcpy(g_pageCentre, rdram + minimap + 0x10u, sizeof(g_pageCentre));
    // Left set: the drawing can pause and resume past this call, and the packet hooks
    // act only on this function's own calls.
    g_drawEntry(rdram, ctx, runtime);
}

void isCellExplored(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    // The reward's people and the quarries show in places not explored too (the people
    // pass's call returns to 0x327024).
    if (getRegU32(ctx, 31) == kPeopleExploredReturn && (g_passReveal || g_passBounty))
    {
        g_isCellExplored(rdram, ctx, runtime);
        setReturnS32(ctx, 1);
        return;
    }
    g_isCellExplored(rdram, ctx, runtime);

    if (g_reveal.load(std::memory_order_relaxed))
    {
        setReturnS32(ctx, 1);
    }
}

// From the game's large window to the square on the frame, its right and bottom edges kept.
float narrowed(float x)
{
    const float right = float(kSourceX) + g_window;
    return float(kFrameWidth) - float(kRightMargin) / g_widen - (right - x) * shrink() / g_widen;
}
// The original map on a wider frame: as wide for its height as at 4:3, against the right edge.
float unstretched(float x)
{
    return float(kFrameWidth) - (float(kFrameWidth) - x) / g_widen;
}
float lowered(float y)
{
    const float bottom = float(kSourceY) + g_window;
    return float(kSourceY + kWindow) - (bottom - y) * shrink();
}

// How much wider than tall the frame's pixels are shown: an icon as many pixels wide as
// high came out stretched by as much (an oval S, a flat arrow). What is drawn into the
// map's picture on the corner map is narrowed with it already.
float stretched(bool inCornerPicture)
{
    const float shown = rg::widescreen::shownAspect() * 448.0f / 512.0f;
    return inCornerPicture ? shown / g_widen : shown;
}

// On the corner map, to the place the narrowed window puts it.
constexpr uint32_t kArrowReturn = 0x00328BD8u;
void placeQuad(const uint8_t *rdram, R5900Context *ctx, float (&rest)[2])
{
    if (g_active && getRegU32(ctx, 31) > kCompositeLast + 8u && getRegU32(ctx, 31) < kDrawEntry + 0x4000u)
    {
        float x = float(int32_t(getRegU32(ctx, 10))), y = float(int32_t(getRegU32(ctx, 11)));
        // The leader's arrow from its place before the game cut it to whole pixels, and the
        // rest of a pixel given back (its corners carry it): over a still map it stepped.
        const uint32_t sp = getRegU32(ctx, 29) & 0x1FFFFFFFu;
        const bool arrow = getRegU32(ctx, 31) == kArrowReturn && sp + 0x110u <= PS2_RAM_SIZE;
        if (arrow)
        {
            std::memcpy(&x, rdram + sp + 0x10Cu, sizeof(x));
            std::memcpy(&y, rdram + sp + 0x108u, sizeof(y));
        }
        x = narrowed(x);
        y = lowered(y);
        const float wholeX = std::round(x), wholeY = std::round(y);
        ctx->r[10] = _mm_set_epi64x(0, int64_t(int32_t(wholeX)));
        ctx->r[11] = _mm_set_epi64x(0, int64_t(int32_t(wholeY)));
        if (arrow)
        {
            rest[0] = x - wholeX;
            rest[1] = y - wholeY;
        }
    }
}

// The leader's arrow, on the frame, 10 of the GS's pixels wide as the game's
// own is (the port's picture of it is 12.5; Dah, 2026-12-17); and what is turned in the map's picture (transporters).
constexpr float kArrowGrow = 0.8f, kTurnedGrow = 1.35f;
// A transporter's ring comes turned and then flattened by the game, 448 to 640.
constexpr uint32_t kTransporterRing = 0x003263C0u;
constexpr float kFlattened = 448.0f / 640.0f;

void emitQuadTris(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_enabled.load(std::memory_order_relaxed) && getRegU32(ctx, 31) > kDrawEntry &&
        getRegU32(ctx, 31) < kDrawEntry + 0x4000u)
    {
        // Its four corners (a2, a3, t0, t1) about its place, already turned.
        uint32_t at[4];
        float kept[4][2];
        bool readable = true;
        for (int i = 0; i < 4; ++i)
        {
            at[i] = getRegU32(ctx, 6 + i) & 0x1FFFFFFFu;
            readable = readable && at[i] != 0u && at[i] + 8u <= PS2_RAM_SIZE;
        }
        if (readable)
        {
            const bool into = getRegU32(ctx, 31) < kCompositeLast;
            const float tall = into ? kTurnedGrow * (g_active ? g_window / float(kWindow) : 1.0f) : kArrowGrow, wide = tall * (getRegU32(ctx, 31) == kTransporterRing ? kFlattened : 1.0f) /
                                                                        stretched(g_active && into);
            for (int i = 0; i < 4; ++i)
                std::memcpy(kept[i], rdram + at[i], sizeof(kept[i]));
            float rest[2] = {0.0f, 0.0f};
            placeQuad(rdram, ctx, rest);
            for (int i = 0; i < 4; ++i)
            {
                const float corner[2] = {kept[i][0] * wide + rest[0], kept[i][1] * tall + rest[1]};
                std::memcpy(rdram + at[i], corner, sizeof(corner));
            }
            g_emitQuadTris(rdram, ctx, runtime);
            for (int i = 0; i < 4; ++i)
                std::memcpy(rdram + at[i], kept[i], sizeof(kept[i]));
            return;
        }
    }
    if (g_plain && getRegU32(ctx, 31) > kCompositeLast + 8u && getRegU32(ctx, 31) < kDrawEntry + 0x4000u)
    {
        // The original's arrow, straight on the frame: moved and narrowed with the map.
        const float x = unstretched(float(int32_t(getRegU32(ctx, 10)))), whole = std::round(x);
        uint32_t at[4];
        float kept[4];
        bool readable = true;
        for (int i = 0; i < 4; ++i)
        {
            at[i] = getRegU32(ctx, 6 + i) & 0x1FFFFFFFu;
            readable = readable && at[i] != 0u && at[i] + 8u <= PS2_RAM_SIZE;
        }
        if (readable)
        {
            for (int i = 0; i < 4; ++i)
                std::memcpy(&kept[i], rdram + at[i], sizeof(float));
            for (int i = 0; i < 4; ++i)
            {
                const float corner = kept[i] / g_widen + (x - whole);
                std::memcpy(rdram + at[i], &corner, sizeof(corner));
            }
            ctx->r[10] = _mm_set_epi64x(0, int64_t(int32_t(whole)));
            g_emitQuadTris(rdram, ctx, runtime);
            for (int i = 0; i < 4; ++i)
                std::memcpy(rdram + at[i], &kept[i], sizeof(float));
            return;
        }
    }
    float rest[2] = {0.0f, 0.0f};
    placeQuad(rdram, ctx, rest);
    g_emitQuadTris(rdram, ctx, runtime);
}

double secondsNow()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The objective's star pass (MinimapDrawEntry, the sprite returning to 0x3279A4): the game
// draws the star at v 0x12 (yellow) when the objective is on this floor, at v 0x22 (blue)
// when not, by its height against the floor's range on the stack (sp+0x7C0 below, sp+0x7BC
// above; the objective's place through sp+0x140, its height at +4, up positive). Kept for
// the distance readout's arrow, with when it was seen: no star for a while, no objective.
void noteObjective(const uint8_t *rdram, R5900Context *ctx, uint32_t v)
{
    const uint32_t sp = getRegU32(ctx, 29) & 0x1FFFFFFFu;
    if (sp + 0x7C4u > PS2_RAM_SIZE)
    {
        return;
    }
    int floor = 0;
    if (v != kStarHereV)
    {
        uint32_t place = 0u;
        float low = 0.0f, high = 0.0f, height = 0.0f;
        std::memcpy(&place, rdram + sp + 0x140u, sizeof(place));
        std::memcpy(&high, rdram + sp + 0x7BCu, sizeof(high));
        std::memcpy(&low, rdram + sp + 0x7C0u, sizeof(low));
        place &= 0x1FFFFFFFu;
        if (place == 0u || place + 8u > PS2_RAM_SIZE)
        {
            return;
        }
        std::memcpy(&height, rdram + place + 4u, sizeof(height));
        floor = height > 0.5f * (low + high) ? 1 : -1;
    }
    g_objectiveFloor.store(floor, std::memory_order_relaxed);
    g_objectiveSeen.store(secondsNow(), std::memory_order_relaxed);
}


// The game's own here-or-elsewhere for the objective, on every pass of a map, near or far:
// MinimapDrawEntry asks MinimapCheckBlockNameMaybe (0x325030, returning to 0x3277C4) whether
// the objective's block is the one the map shows, before it looks whether the star fits on the
// map; the star is "here" (yellow) when it is and its height (the place at sp+0x140, +4) lies in
// the floor's range (sp+0x7C0 below, sp+0x7BC above). The same answer, without the star.
constexpr uint32_t kBlockCheck = 0x00325030u, kBlockCheckStarReturn = 0x003277C4u;
PS2Runtime::RecompiledFunction g_blockCheck = nullptr;

void afterBlockCheck(uint8_t *rdram, R5900Context *ctx, PS2Runtime *, uint32_t sp)
{
    sp &= 0x1FFFFFFFu;
    if (sp + 0x7C4u > PS2_RAM_SIZE)
        return;
    const bool sameBlock = getRegU32(ctx, 2) != 0u;
    uint32_t place = 0u;
    float low = 0.0f, high = 0.0f, height = 0.0f;
    std::memcpy(&place, rdram + sp + 0x140u, sizeof(place));
    std::memcpy(&high, rdram + sp + 0x7BCu, sizeof(high));
    std::memcpy(&low, rdram + sp + 0x7C0u, sizeof(low));
    place &= 0x1FFFFFFFu;
    if (place == 0u || place + 8u > PS2_RAM_SIZE)
        return;
    std::memcpy(&height, rdram + place + 4u, sizeof(height));
    const bool here = sameBlock && low < height && height <= high;
    g_objectiveFloor.store(here ? 0 : height > 0.5f * (low + high) ? 1 : -1, std::memory_order_relaxed);
    g_objectiveSeen.store(secondsNow(), std::memory_order_relaxed);
}

// A person the reward reveals shows on the page of the transporter they stand nearest;
// the page's is the one nearest where the map is turned to. Another place's rooms are
// not drawn on a page, so its people would float beside the map (Dah, 2026-12-11).
bool revealedOnThisPage(uint8_t *rdram, const R5900Context *ctx)
{
    float pos[3];
    std::memcpy(pos, rdram + (g_revealPerson & 0x1FFFFFFFu) + 0x38u, sizeof(pos));
    bool known = false;
    const int person = rg::fullmap::nearestTransporterBlock(rdram, ctx, pos[0], pos[1], pos[2], known);
    const int page = rg::fullmap::nearestTransporterBlock(rdram, ctx, g_pageCentre[0], g_pageCentre[1],
                                                             g_pageCentre[2], known);
    return !known || person == page;
}

void blockCheck(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    // A remembered copy is of the map being drawn (nextMark), though the page is named
    // after the party's own block.
    if (getRegU32(ctx, 31) == kChestBlockCheckReturn && g_chestCopy)
    {
        g_blockCheck(rdram, ctx, runtime);
        setReturnS32(ctx, 1);
        return;
    }
    if (getRegU32(ctx, 31) == kPeopleBlockCheckReturn && (g_passCopyShown || g_passReveal || (g_passBounty && g_bountyOtherFloor)))
    {
        g_blockCheck(rdram, ctx, runtime);
        if (g_passReveal && !revealedOnThisPage(rdram, ctx))
        {
            g_passReveal = false;
            setReturnS32(ctx, 0);
            return;
        }
        setReturnS32(ctx, 1);
        return;
    }
    if (getRegU32(ctx, 31) == kBlockCheckStarReturn)
    {
        rg::hooks::callThen(g_blockCheck, rdram, ctx, runtime, &afterBlockCheck, getRegU32(ctx, 29));
        return;
    }
    g_blockCheck(rdram, ctx, runtime);
}

void emitSprite(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    {
        const uint32_t ra = getRegU32(ctx, 31), sp = getRegU32(ctx, 29) & 0x1FFFFFFFu;
        if (g_active && ra > kDrawEntry && ra <= kCompositeLast && sp + 0x7C4u <= PS2_RAM_SIZE)
        {
            float low = 0.0f, high = 0.0f;
            std::memcpy(&high, rdram + sp + 0x7BCu, sizeof(high));
            std::memcpy(&low, rdram + sp + 0x7C0u, sizeof(low));
            if (std::isfinite(low) && std::isfinite(high) && low < high)
            {
                g_floorLow.store(low, std::memory_order_relaxed);
                g_floorHigh.store(high, std::memory_order_relaxed);
                g_floorSeen.store(secondsNow(), std::memory_order_relaxed);
            }
        }
    }
    uint32_t u = getRegU32(ctx, 10);
    const uint32_t v = getRegU32(ctx, 11);
    // A person's mark (shop letter, pointer, orb) on the corner map, for the watchdog.
    if (g_watchPass && g_watchRecord != 0u && v == 0x32u && !g_passBounty)
        rg::watchdog::noteMapPerson(rdram, g_watchRecord, g_passCopyShown);
    // The game's people marker is its shop letter, for the shopkeepers (kind 2|4); the
    // people with an orb, let through with a lent kind, take the region beside it, which
    // prompt_regions.cpp draws as a person (in the orb's colour), the shop's as a shop.
    if (u == 0u && v == 0x32u && g_passBounty)
    {
        u = kBountyU;
        ctx->r[10] = _mm_set_epi64x(0, u);
    }
    else if (u == 0u && v == 0x32u && g_lent != 0u)
    {
        u = kOrbPersonU;
        ctx->r[10] = _mm_set_epi64x(0, u);
    }
    const bool star = getRegU32(ctx, 31) == kStarReturn && u == 0u && (v == kStarHereV || v == kStarElsewhereV);
    if (star)
    {
        noteObjective(rdram, ctx, v);
    }
    // The objective's star: larger, and steady (Dah: no pulsing icons).
    const float grow = (u == 0x34u && v == 0u)                              ? kChestGrow
                       : (v == 0x32u && (u == 0u || u == kOrbPersonU || u == kBountyU)) ? kPersonGrow
                       : star                                            ? kStarGrow
                       : (u == 0x20u && v == 0x12u)                      ? kCageGrow
                       : (u == 0x24u && v == 0u)                         ? kDoorGrow
                                                                         : 1.0f;
    const uint32_t p = getRegU32(ctx, 6) & 0x1FFFFFFFu, q = getRegU32(ctx, 7) & 0x1FFFFFFFu;
    if (!g_enabled.load(std::memory_order_relaxed) || getRegU32(ctx, 31) <= kDrawEntry ||
        getRegU32(ctx, 31) >= kDrawEntry + 0x4000u || p == 0u || q == 0u ||
        p + 8u > PS2_RAM_SIZE || q + 8u > PS2_RAM_SIZE)
    {
        g_emitSprite(rdram, ctx, runtime);
        return;
    }
    // The corners grown about their middle for this one sprite, then as they were:
    // the pass uses them for every icon.
    // As large on screen whatever the square shows.
    const float corner = g_active ? kCornerGrow * g_window / float(kWindow) : 1.0f;
    const float size[2] = {grow * corner / stretched(g_active), grow * corner};
    float a[2], b[2], grownA[2], grownB[2];
    std::memcpy(a, rdram + p, sizeof(a));
    std::memcpy(b, rdram + q, sizeof(b));
    for (int i = 0; i < 2; ++i)
    {
        const float middle = 0.5f * (a[i] + b[i]);
        grownA[i] = middle + (a[i] - middle) * size[i];
        grownB[i] = middle + (b[i] - middle) * size[i];
    }
    std::memcpy(rdram + p, grownA, sizeof(grownA));
    std::memcpy(rdram + q, grownB, sizeof(grownB));
    g_emitSprite(rdram, ctx, runtime);
    std::memcpy(rdram + p, a, sizeof(a));
    std::memcpy(rdram + q, b, sizeof(b));
}

// f12 and f13 the composite's corner on the frame, in pixels.
void setXYZf(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_active && inComposite(getRegU32(ctx, 31)))
    {
        ctx->f[12] = narrowed(ctx->f[12]);
        ctx->f[13] = lowered(ctx->f[13]);
        // A new frame's composite (a pause of more than a few ms) starts afresh.
        const auto now = std::chrono::steady_clock::now();
        if (now - g_mapPlaced > std::chrono::milliseconds(5))
        {
            g_mapLeft = ctx->f[12];
            g_mapTop = ctx->f[13];
        }
        g_mapLeft = std::min(g_mapLeft, ctx->f[12]);
        g_mapTop = std::min(g_mapTop, ctx->f[13]);
        g_mapPlaced = now;
    }
    else if (g_plain && inComposite(getRegU32(ctx, 31)))
        ctx->f[12] = unstretched(ctx->f[12]);
    g_setXYZf(rdram, ctx, runtime);
}

// a1..a3 the colour, t0 the alpha.
void setRGBAQ(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_people && !g_active && getRegU32(ctx, 31) == kPeopleColourReturn && (g_lent != 0u || g_passBounty))
    {
        ctx->r[5] = _mm_set_epi64x(0, g_dot[0]);
        ctx->r[6] = _mm_set_epi64x(0, g_dot[1]);
        ctx->r[7] = _mm_set_epi64x(0, g_dot[2]);
    }
    if (g_active)
    {
        const uint32_t ra = getRegU32(ctx, 31);
        // The orb's colour for those with one, a quarry's "?" its own; a shopkeeper keeps the game's own.
        if (ra == kPeopleColourReturn && (g_lent != 0u || g_passBounty))
        {
            ctx->r[5] = _mm_set_epi64x(0, g_dot[0]);
            ctx->r[6] = _mm_set_epi64x(0, g_dot[1]);
            ctx->r[7] = _mm_set_epi64x(0, g_dot[2]);
        }
        else if (ra == kClearColourReturn)
        {
            ctx->r[5] = _mm_set_epi64x(0, kPanelR);
            ctx->r[6] = _mm_set_epi64x(0, kPanelG);
            ctx->r[7] = _mm_set_epi64x(0, kPanelB);
            ctx->r[8] = _mm_set_epi64x(0, 0x80);
        }
        else if (inComposite(ra))
        {
            // The inset edge at the window's alpha (0x40 shown in full, less while it
            // fades), the outer one at 0: shown solid, the outer edge dark.
            const uint32_t alpha = getRegU32(ctx, 8) & 0xFFu;
            if (alpha != 0u)
            {
                g_innerAlpha = alpha;
            }
            const uint32_t solid = std::min<uint32_t>(0x80u, g_innerAlpha * 2u);
            const uint32_t shade = alpha != 0u ? 0x80u : kBorderShade;
            ctx->r[5] = _mm_set_epi64x(0, shade);
            ctx->r[6] = _mm_set_epi64x(0, shade);
            ctx->r[7] = _mm_set_epi64x(0, shade);
            ctx->r[8] = _mm_set_epi64x(0, solid);
        }
    }
    // Every map's picture to the screen (the corner's, the full one's, the transporter's):
    // green one step below red and blue three (four for the corner map, on its own solid
    // panel), which the renderer reads as "draw this map in relief" (kFragFlagMapRelief).
    // Steps of a few 128ths are not seen. Blue alone one below was the game's own grey
    // (128, 128, 127) in a full-screen overlay too, drawn as a map at 30 times a pixel's
    // cost, 6 ms of every frame at 5x (RenderDoc, 2026-11-20).
    if (g_relief.load(std::memory_order_relaxed) && inComposite(getRegU32(ctx, 31)))
    {
        // The full map's and the transporter's picture solid as the corner's: drawn at
        // the game's 0x40 the rooms showed the people behind them (Dah, 2026-12-11).
        // Twice the alpha, so its fade in and out is kept; the clear stays clear (the
        // shader gives it no alpha).
        if (!g_active)
        {
            const uint32_t alpha = getRegU32(ctx, 8) & 0xFFu;
            ctx->r[8] = _mm_set_epi64x(0, std::min<uint32_t>(0x80u, alpha * 2u));
        }
        const uint32_t r = getRegU32(ctx, 5) & 0xFFu, g = getRegU32(ctx, 6) & 0xFFu, b = getRegU32(ctx, 7) & 0xFFu;
        if (r == g && g == b && r >= 0x21u)
        {
            ctx->r[6] = _mm_set_epi64x(0, r - 1u);
            ctx->r[7] = _mm_set_epi64x(0, r - (g_active ? 4u : 3u));
        }
    }
    g_setRGBAQ(rdram, ctx, runtime);
}

void giveBack(uint8_t *rdram)
{
    if (g_lent != 0u)
    {
        std::memcpy(rdram + g_lent + kPersonKind, &g_lentKind, sizeof(g_lentKind));
        std::memcpy(rdram + g_lent + kPersonFlags, &g_lentFlags, sizeof(g_lentFlags));
        rdram[g_lent + kPersonShown] = g_lentShown;
        g_lent = 0u;
    }
}

// The orbs: which a person can give now (the game's own orb bits), in which colour, in
// square_minimap_logic.h, where tests/ runs them. The "[orb]" log line gives each person's
// four orb flags.
static_assert(logic::kRamSize == PS2_RAM_SIZE, "square_minimap_logic.h's memory size is the framework's");
static_assert(logic::kPersonFlags == kPersonFlags, "the person's orb bits");
using logic::orbColour;


// The orbs Dah has taken (logic::TakenOrb: learned when a save flag turns on beside an orb
// person, kept in orbs-taken.txt beside the memory card). The game thread's.
std::vector<logic::TakenOrb> g_taken;
bool g_takenLoaded = false;
std::filesystem::path takenFile()
{
    return PS2Runtime::getIoPaths().mcRoot / "orbs-taken.txt";
}
void loadTaken()
{
    if (g_takenLoaded)
        return;
    g_takenLoaded = true;
    std::ifstream in(takenFile());
    logic::readTaken(in, g_taken);
}
// A person's flags for our maps (every map's orbs go by this): the orbs the game offers now,
// less the ones whose reward Dah owns (logic::OrbReward) or has taken.
int32_t mapOrbs(const uint8_t *rdram, const uint8_t *person)
{
    loadTaken();
    return logic::orbsOnMaps(rdram, person, g_taken);
}

// The people with an orb left the world draws (NpcObjDrawIcons looks each one's record up
// with NpcInfoGet, 0x41C2A0, returning to 0x2FBB8C, orb or not), kept a few seconds after the last
// sighting: many are not in the minimap's own list of people (Silma, a blue orb in the
// Gladius Towers, was not), so the people's pass is handed them after its list, and
// draws them as it draws its own, in the orb's colour, always, like a shop or a chest.
constexpr uint32_t kNpcInfoGet = 0x0041C2A0u;
constexpr uint32_t kOrbIconsLookupReturn = 0x002FBB8Cu;
constexpr auto kOrbKeep = std::chrono::seconds(3);
PS2Runtime::RecompiledFunction g_npcInfoGet = nullptr;
struct OrbPerson
{
    uint32_t record;
    int16_t id;                        // whose record it was: another district's may take its place
    std::chrono::steady_clock::time_point seen;
};
std::vector<OrbPerson> g_orbPeople;    // the game thread's
std::vector<uint32_t> g_passPeople;    // who this pass has drawn

int16_t personId(const uint8_t *rdram, uint32_t record)
{
    int16_t id = -1;
    std::memcpy(&id, rdram + record, sizeof(id));
    return id;
}

// Whether the world has drawn this person (g_orbPeople).
bool drawnInWorld(const uint8_t *rdram, uint32_t record)
{
    return std::any_of(g_orbPeople.begin(), g_orbPeople.end(), [&](const OrbPerson &orb) {
        return orb.record == record && orb.id == personId(rdram, record);
    });
}

void npcInfoGet(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    g_npcInfoGet(rdram, ctx, runtime);
    const uint32_t record = getRegU32(ctx, 2) & 0x1FFFFFFFu;
    if (ra != kOrbIconsLookupReturn || record == 0u || record + 0x58u > PS2_RAM_SIZE)
    {
        return;
    }
    if ((mapOrbs(rdram, rdram + record) & 0x1E) == 0)
    {
        return;
    }
    const int16_t id = personId(rdram, record);
    const auto now = std::chrono::steady_clock::now();
    for (OrbPerson &known : g_orbPeople)
    {
        if (known.record == record)
        {
            known.id = id;
            known.seen = now;
            return;
        }
    }
    if (g_orbPeople.size() < 64u)
    {
        g_orbPeople.push_back({record, id, now});
        return;
    }
    // Full: the one not seen for longest goes.
    *std::min_element(g_orbPeople.begin(), g_orbPeople.end(),
                      [](const OrbPerson &a, const OrbPerson &b) { return a.seen < b.seen; }) = {record, id, now};
}

// The next orb person this pass has not drawn, or 0 (and the pass's list is cleared).
uint32_t nextOrbPerson(const uint8_t *rdram)
{
    const auto now = std::chrono::steady_clock::now();
    for (const OrbPerson &orb : g_orbPeople)
    {
        const int32_t flags = mapOrbs(rdram, rdram + orb.record);
        if ((g_inField && now - orb.seen > kOrbKeep) || (flags & 0x1E) == 0 || orb.id != personId(rdram, orb.record) ||
            std::find(g_passPeople.begin(), g_passPeople.end(), orb.record) != g_passPeople.end())
        {
            continue;
        }
        g_passPeople.push_back(orb.record);
        return orb.record;
    }
    g_passPeople.clear();
    return 0u;
}

// The people, orbs and chests of every district visited, remembered (Dah, 2026-12-12): one
// map covers several districts (Zerard's: Main Street 410, the Starship Factory 450), but the
// game loads the people and chests of the party's own only, so the rest of the map had none.
// The district's whole lists are copied while the party is in it, each with the name of the
// map its block is drawn on, and kept beside the memory card, a file for each save
// (map-marks-NN.txt, NN the save's folder; map-marks.txt was every save's, until 2026-12-16). A map's passes
// are handed the copies of the same name after their own lists; whether the cell is
// explored, the floor's heights and whether a chest is opened stay the game's own tests.
constexpr uint32_t kPersonBytes = 0x58u, kSnapStride = 0x60u;
constexpr uint32_t kMarkChestBytes = 0x48u;
constexpr uint32_t kMapNameBytes = 0x22u;     // of a minimap entry's name, at its +0x54
constexpr uint32_t kGameDataAt = 0x004B8B30u, kMapMgrAt = 0x004B8C70u;
constexpr uint32_t kChestView = 0x00426D70u;  // TreasureBoxViewCtor(view, game data, -1: every one)
constexpr size_t kMarksMax = 4096u, kMarkPool = 256u;
// A kept mark and its line in map-marks.txt: square_minimap_logic.h.
using logic::Mark;
static_assert(logic::kMarkBytes == kPersonBytes && logic::kMapNameBytes == kMapNameBytes, "a mark's sizes");
static_assert(logic::kPersonKindAt == kPersonKind, "a person's kind");
std::vector<Mark> g_marks;                    // the game thread's
rg::savemarks::logic::SessionWatch g_sessionWatch;
std::chrono::steady_clock::time_point g_marksTaken{};
uint32_t g_markPool = 0u;                     // kMarkPool records, then a scratch one: guest memory
size_t g_markNext[2] = {}, g_markSlot[2] = {}; // of the people's pass and the chests'
int32_t g_passMarkBlock = -1;                 // the block of the copy the people's pass is on
bool g_revealDone = false;                    // this pass has had the reward's people
std::vector<uint32_t> g_passLive;             // the orb people this pass drew from the game's records

uint32_t guestWord(const uint8_t *rdram, uint32_t address)
{
    address &= 0x1FFFFFFFu;
    uint32_t value = 0u;
    if (address != 0u && address + 4u <= PS2_RAM_SIZE)
        std::memcpy(&value, rdram + address, sizeof(value));
    return value;
}

std::filesystem::path marksFile(int folder)
{
    return PS2Runtime::getIoPaths().mcRoot / rg::savemarks::logic::marksName(folder);
}
// Every save's, from before each had its own: read for a save that has none yet.
std::filesystem::path oldMarksFile()
{
    return PS2Runtime::getIoPaths().mcRoot / "map-marks.txt";
}

// orb-status.txt beside the memory card (logic::orbStatusLine): the orb people of the
// districts visited, rewritten when a line changes. The game thread's.
std::vector<logic::OrbStatus> g_orbStatus;
bool g_orbStatusLoaded = false, g_orbStatusDirty = false;
std::filesystem::path orbStatusFile()
{
    return PS2Runtime::getIoPaths().mcRoot / "orb-status.txt";
}
void noteOrbStatus(const uint8_t *rdram, uint32_t record, int32_t area, bool drawnNear, const std::string &mapSpot,
                   int32_t block)
{
    if (!g_orbStatusLoaded)
    {
        g_orbStatusLoaded = true;
        std::ifstream in(orbStatusFile());
        logic::readOrbStatus(in, g_orbStatus);
    }
    logic::OrbStatus status;
    status.person = personId(rdram, record);
    status.area = area;
    status.text = logic::orbStatusLine(rdram, rdram + record, area, drawnNear, mapSpot, block, g_taken);
    if (status.person > 0 && !status.text.empty() && g_orbStatus.size() < 512u && logic::putOrbStatus(g_orbStatus, status))
        g_orbStatusDirty = true;
}
void saveOrbStatus()
{
    if (!g_orbStatusDirty)
        return;
    g_orbStatusDirty = false;
    std::ofstream out(orbStatusFile(), std::ios::trunc);
    logic::writeOrbStatus(out, g_orbStatus);
    if (!out)
        std::fprintf(stderr, "[orbs] could not write %s\n", orbStatusFile().string().c_str());
}

void loadMarks(int folder)
{
    g_marks.clear();
    std::ifstream in(marksFile(folder));
    const bool own = in.is_open();
    if (!own)
        in.open(oldMarksFile());
    logic::readMarks(in, g_marks, kMarksMax);
    std::fprintf(stderr, "[minimap] save %02d loaded: %zu marks, %s\n", folder, g_marks.size(),
                 own ? "its own" : "from before saves had their own");
}

// Marks are the save's from its loading on; a new game has none.
void marksForSession()
{
    if (!g_sessionWatch.newGame(rg::loading::sessions()))
        return;
    std::fprintf(stderr, "[minimap] a new game: no marks yet\n");
    g_marks.clear();
}

void saveMarks(int folder)
{
    std::ofstream out(marksFile(folder), std::ios::trunc);
    logic::writeMarks(out, g_marks);
    out.flush();
    if (!out)
        std::fprintf(stderr, "[minimap] could not write %s\n", marksFile(folder).string().c_str());
    else
        std::fprintf(stderr, "[minimap] save %02d written: %zu marks with it\n", folder, g_marks.size());
}

// The party's area, the game's coarse location id (the Factory 450): the party's
// location row (game data +0x18, its +0x24) holds it at +0.
int32_t partyArea(const uint8_t *rdram)
{
    const uint32_t location = guestWord(rdram, guestWord(rdram, guestWord(rdram, kGameDataAt + 0x18u) + 0x24u));
    return guestWord(rdram, guestWord(rdram, kGameDataAt + 0x18u) + 0x24u) != 0u ? static_cast<int16_t>(location & 0xFFFFu) : -1;
}

// The name of the map a loaded block is drawn on, as the game's own check has it
// (MinimapCheckBlockNameMaybe), or none.
std::string mapOfBlock(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, int32_t id)
{
    if (id < 0)
        return {};
    const uint32_t block = callGame(rdram, ctx, runtime, 0x001E49B0u, {kMapMgrAt, static_cast<uint32_t>(id), 0u});
    if ((block & 0x1FFFFFFFu) == 0u)
        return {};
    const uint32_t step = static_cast<uint32_t>(static_cast<int16_t>(guestWord(rdram, guestWord(rdram, kGameDataAt + 0x18u) + 0x30u)));
    const uint32_t name = callGame(rdram, ctx, runtime, 0x001DFF20u, {block, step}) & 0x1FFFFFFFu;
    if (name == 0u || name + kMapNameBytes > PS2_RAM_SIZE)
        return {};
    const char *text = reinterpret_cast<const char *>(rdram + name);
    return std::string(text, strnlen(text, kMapNameBytes - 1u));
}

// Each orb person of the people table, logged once and again when their orbs change (Dah,
// 2026-12-13: which orb people can be done now). Read only. The table
// holds the planet's districts, not only the party's; "offered now" is surest for the
// district the party stands in, where the game has just refreshed it.
std::unordered_map<int32_t, std::string> g_orbsTold;
size_t g_orbsLines = 0u;

void tellOrbs(const uint8_t *rdram, int32_t area, int32_t group, uint32_t record)
{
    if (g_orbsLines >= 600u)
        return;
    std::string report = logic::orbReport(rdram, rdram + record);
    if (report.empty())
        return;
    const int32_t id = personId(rdram, record);
    loadTaken();
    report += "; " + logic::rewardReport(rdram, rdram + record);
    const std::string learned = logic::rewardCheckReport(rdram, static_cast<int16_t>(id), g_taken);
    if (!learned.empty())
        report += "; " + learned;
    std::string &told = g_orbsTold[id];
    if (told == report)
        return;
    told = report;
    ++g_orbsLines;
    std::fprintf(stderr, "[orbs] person %d (group %d, party in area %d): %s\n", id, group, area, report.c_str());
}

// Which save flag means an orb taken, learned as Dah plays (logic::TakenOrb): a save flag
// turned on while the leader stands beside an orb person is that person's, and their orb is
// off our maps from then on. Two ways see a flag turned on: the scripts' "set a flag"
// (EvCmdStateFlagSet), and the flags compared across a pause in the field (a talk or a
// scene: the field's map not drawn, or the game in another mode), which sees a flag set by
// any means. Every step is logged ("[orbs] ...", at most 200 lines) so a talk that teaches
// nothing shows why (Dah, 2026-12-13: Ulbor and Nommid gave their memo and blueprint and
// stayed on the maps, with no line at all). Read only, but for orbs-taken.txt.
constexpr uint32_t kEvFlagSet = 0x0026A370u; // EvCmdStateFlagSet, the scripts' "set a flag"
constexpr uint32_t kFlagBytes = 0x800u / 8u;
PS2Runtime::RecompiledFunction g_evFlagSet = nullptr;
std::array<uint8_t, kFlagBytes> g_flagsBefore{};
size_t g_learnLines = 0u;
uint32_t saveFlagsAt(const uint8_t *rdram)
{
    const uint32_t save = guestWord(rdram, kGameDataAt + 0x10u) & 0x1FFFFFFFu;
    return save != 0u && save + 0x28u + kFlagBytes <= PS2_RAM_SIZE ? save + 0x28u : 0u;
}
// Whether one more learning line may be logged (at most 200).
bool mayTell()
{
    if (g_learnLines >= 200u)
        return false;
    ++g_learnLines;
    return true;
}
// The people table's records (the planet's districts), each with the orbs our maps show for
// them and where their record puts them. A record lent the pointer's kind has its own bits.
void collectPeople(const uint8_t *rdram, std::vector<logic::Nearby> &people, std::vector<uint32_t> &records)
{
    loadTaken();
    const uint32_t data = guestWord(rdram, kGameDataAt + 8u);
    const uint32_t groups = guestWord(rdram, guestWord(rdram, data + 0x6Cu) + 0xCu) & 0x1FFFFFFFu;
    const int32_t count = static_cast<int32_t>(guestWord(rdram, 0x004644A8u));
    for (int32_t g = 0; groups != 0u && g < count && g < 64; ++g)
    {
        const uint32_t group = groups + static_cast<uint32_t>(g) * 0x98u;
        const uint32_t list = guestWord(rdram, group + 0x8Cu) & 0x1FFFFFFFu;
        const int32_t many = static_cast<int16_t>(guestWord(rdram, group + 0x7Cu) & 0xFFFFu);
        for (int32_t i = 0; list != 0u && i < many; ++i)
        {
            const uint32_t record = list + static_cast<uint32_t>(i) * kPersonBytes;
            if (record + kPersonBytes > PS2_RAM_SIZE)
                break;
            logic::Nearby one{personId(rdram, record), mapOrbs(rdram, rdram + record), {}};
            if (record == g_lent)
                one.orbs = g_lentFlags & ~logic::doneOrbs(rdram, rdram + record, g_taken);
            std::memcpy(one.place, rdram + record + 0x38u, sizeof(one.place));
            people.push_back(one);
            records.push_back(record);
        }
    }
}
// The record as the game has it (a lent record's own bits), for learning from.
void personRecord(const uint8_t *rdram, uint32_t at, uint8_t (&record)[kPersonBytes])
{
    std::memcpy(record, rdram + at, sizeof(record));
    if (at == g_lent)
        std::memcpy(record + kPersonFlags, &g_lentFlags, sizeof(g_lentFlags));
}
void learnFrom(const uint8_t *rdram, const std::vector<int16_t> &turnedOn, const char *how)
{
    if (turnedOn.empty())
        return;
    const unsigned first = static_cast<unsigned>(turnedOn[0]);
    uint32_t mode = 0u;
    std::memcpy(&mode, rdram + kGameMode, sizeof(mode));
    if (mode == kModeBattle)
    {
        if (mayTell())
            std::fprintf(stderr, "[orbs] flag %X turned on (%s) in a battle: not learned\n", first, how);
        return;
    }
    const uint32_t leader = rg::fieldpace::leader() & 0x1FFFFFFFu;
    if (leader == 0u || leader + 0x7Cu > PS2_RAM_SIZE)
    {
        if (mayTell())
            std::fprintf(stderr, "[orbs] flag %X turned on (%s, mode %u): no party leader to measure from\n", first, how, mode);
        return;
    }
    float at[3] = {};
    std::memcpy(at, rdram + leader + 0x70u, sizeof(at));
    const double you[3] = {at[0], at[1], at[2]};
    std::vector<logic::Nearby> people;
    std::vector<uint32_t> records;
    collectPeople(rdram, people, records);
    float apart = 0.0f;
    const int nearest = logic::nearestOrb(people, at, apart);
    if (nearest < 0)
    {
        if (mayTell())
            std::fprintf(stderr, "[orbs] flag %X turned on (%s, mode %u): no orb person on your floor (%zu people; you at %.0f %.0f %.0f)\n",
                         first, how, mode, people.size(), you[0], you[1], you[2]);
        return;
    }
    const logic::Nearby &who = people[static_cast<size_t>(nearest)];
    const double them[3] = {who.place[0], who.place[1], who.place[2]};
    if (apart > logic::kTalkReach)
    {
        if (mayTell())
            std::fprintf(stderr,
                         "[orbs] flag %X turned on (%s, mode %u): nearest orb person %d is %.0f away, too far (reach %.0f; you at "
                         "%.0f %.0f %.0f, them at %.0f %.0f %.0f)\n",
                         first, how, mode, who.person, static_cast<double>(apart), static_cast<double>(logic::kTalkReach), you[0],
                         you[1], you[2], them[0], them[1], them[2]);
        return;
    }
    uint8_t record[kPersonBytes];
    personRecord(rdram, records[static_cast<size_t>(nearest)], record);
    if (logic::rewardsKnown(record))
        return; // the save's reward flags tell it (logic::kOrbRewards): nothing to learn
    bool learned = false;
    for (const int16_t flag : turnedOn)
    {
        const bool now = logic::learnTaken(g_taken, record, flag);
        learned = learned || now;
        if (mayTell())
            std::fprintf(stderr, "[orbs] person %d: flag %X turned on (%s, mode %u) %.0f away: %s\n", who.person,
                         static_cast<unsigned>(flag), how, mode, static_cast<double>(apart),
                         now ? "learned, their orb is off our maps" : "not learned (known already, or their own orb flag)");
    }
    if (learned)
    {
        std::ofstream out(takenFile(), std::ios::trunc);
        logic::writeTaken(out, g_taken);
        if (!out && mayTell())
            std::fprintf(stderr, "[orbs] could not write %s\n", takenFile().string().c_str());
    }
}
void flagSetDone(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t at)
{
    if (at == 0u || at != saveFlagsAt(rdram))
        return;
    learnFrom(rdram, logic::flagsTurnedOn(g_flagsBefore.data(), rdram + at, kFlagBytes), "a script");
}
void evFlagSet(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t at = saveFlagsAt(rdram);
    if (at != 0u)
        std::memcpy(g_flagsBefore.data(), rdram + at, kFlagBytes);
    rg::hooks::callThen(g_evFlagSet, rdram, ctx, runtime, &flagSetDone, at);
}

// The reward already had (Dah, 2026-12-13: Ulbor and Nommid, whose memo and blueprint he had
// before the learning above came in, stayed on every map; talked to again, they gave
// nothing). Their talk shows it: while the party talks to someone (game mode 12,
// CharaInteract) the save flags the game checks (StateFlagTest, a0 the save, a1 the flag)
// are kept, with whether each was on. A talk with an orb person that turns no flag on took
// the game's "already had" way, and the one flag it found on that is not an orb flag nor one
// the field checks all the time anyway is their reward check (logic::rewardCheckFromTalk):
// learned as the flags turned on are, into orbs-taken.txt, so they are off our maps in every
// save that has it on. Each such talk is logged with every flag checked ("[orbs] talk with
// person ..."). Read only, but for orbs-taken.txt; the game's answers are left as they are.
constexpr uint32_t kStateFlagTest = 0x003CCD70u;
constexpr uint32_t kModeTalk = 12u;
// A flag the field has been checking for half a second or more, up to the talk, is the
// field's own (the people's refresh and the like), not the talk's; one first checked in the
// last half second before the talk (as the talk button was pressed) is the talk's.
constexpr uint32_t kFieldOwnMs = 500u, kFieldLiveMs = 5000u, kFieldStreakGapMs = 1000u;
constexpr size_t kTalkReadsMost = 64u;
constexpr float kTalkTellReach = logic::kTalkReach * 3.0f; // a talk this near an orb person is logged
PS2Runtime::RecompiledFunction g_stateFlagTest = nullptr;
// When the field last checked each flag, and since when without a second's gap (ms, 0 never).
std::array<uint32_t, 0x800> g_fieldRead{}, g_fieldSince{};
uint32_t msNow()
{
    static const auto start = std::chrono::steady_clock::now();
    return static_cast<uint32_t>(
               std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count()) +
           1u;
}
struct Talk
{
    bool open = false;
    bool someone = false; // an orb person within reach
    int16_t person = 0;
    float apart = 0.0f;
    uint8_t record[kPersonBytes] = {};
    std::vector<logic::FlagRead> reads;
    std::vector<int16_t> notIt;  // any orb flag, and the flags the field checks anyway
    std::vector<int16_t> field;  // of those, the field's own
    size_t more = 0u;            // checks past kTalkReadsMost
};
Talk g_talk;
void openTalk(const uint8_t *rdram)
{
    if (g_talk.open)
        return;
    g_talk = Talk{};
    g_talk.open = true;
    const uint32_t now = msNow();
    for (uint32_t id = 1u; id < g_fieldRead.size(); ++id)
    {
        if (g_fieldRead[id] == 0u || now - g_fieldRead[id] > kFieldLiveMs)
            continue;
        if (now - g_fieldSince[id] >= kFieldOwnMs)
        {
            g_talk.notIt.push_back(static_cast<int16_t>(id));
            g_talk.field.push_back(static_cast<int16_t>(id));
        }
        else if (g_talk.reads.size() < kTalkReadsMost)
            g_talk.reads.push_back({static_cast<int16_t>(id), logic::saveFlag(rdram, static_cast<int32_t>(id))});
    }
    const uint32_t leader = rg::fieldpace::leader() & 0x1FFFFFFFu;
    if (leader == 0u || leader + 0x7Cu > PS2_RAM_SIZE)
        return;
    float at[3] = {};
    std::memcpy(at, rdram + leader + 0x70u, sizeof(at));
    std::vector<logic::Nearby> people;
    std::vector<uint32_t> records;
    collectPeople(rdram, people, records);
    for (const uint32_t record : records)
        for (int orb = 0; orb < 4; ++orb)
            if (const int16_t flag = logic::orbFlag(rdram + record, orb); flag > 0)
                g_talk.notIt.push_back(flag);
    float apart = 0.0f;
    const int nearest = logic::nearestOrb(people, at, apart);
    if (nearest < 0 || apart > kTalkTellReach)
        return;
    g_talk.person = people[static_cast<size_t>(nearest)].person;
    g_talk.apart = apart;
    g_talk.someone = apart <= logic::kTalkReach;
    personRecord(rdram, records[static_cast<size_t>(nearest)], g_talk.record);
}
void stateFlagTest(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const int32_t id = static_cast<int32_t>(getRegU32(ctx, 5));
    const uint32_t save = guestWord(rdram, kGameDataAt + 0x10u) & 0x1FFFFFFFu;
    if (id > 0 && id < static_cast<int32_t>(g_fieldRead.size()) && save != 0u && (getRegU32(ctx, 4) & 0x1FFFFFFFu) == save)
    {
        uint32_t mode = 0u;
        std::memcpy(&mode, rdram + kGameMode, sizeof(mode));
        if (mode == kModeField)
        {
            const uint32_t now = msNow();
            const size_t at = static_cast<size_t>(id);
            if (g_fieldRead[at] == 0u || now - g_fieldRead[at] > kFieldStreakGapMs)
                g_fieldSince[at] = now;
            g_fieldRead[at] = now;
        }
        else if (mode == kModeTalk)
        {
            openTalk(rdram);
            const int16_t flag = static_cast<int16_t>(id);
            const bool known = std::any_of(g_talk.reads.begin(), g_talk.reads.end(),
                                           [flag](const logic::FlagRead &read) { return read.flag == flag; });
            if (!known && g_talk.reads.size() < kTalkReadsMost)
                g_talk.reads.push_back({flag, logic::saveFlag(rdram, id)});
            else if (!known)
                ++g_talk.more;
        }
    }
    g_stateFlagTest(rdram, ctx, runtime);
}
// The talk over, the field drawn again: what it checked and turned on, and whether that tells
// the person's reward check. `spoiled` when the flags before and after cannot be compared (a
// battle, another save, or many flags at once: a save loaded).
void endTalk(const std::vector<int16_t> &turnedOn, const char *spoiled)
{
    if (!g_talk.open)
        return;
    const Talk talk = std::move(g_talk);
    g_talk = Talk{};
    if (talk.person <= 0 || logic::rewardsKnown(talk.record))
        return; // their reward's flag is known (logic::kOrbRewards): no guessing, no line
    std::string checked;
    for (const logic::FlagRead &read : talk.reads)
    {
        char one[24];
        const bool field = std::find(talk.field.begin(), talk.field.end(), read.flag) != talk.field.end();
        std::snprintf(one, sizeof(one), "%s%X %s%s", checked.empty() ? "" : ", ", static_cast<unsigned>(read.flag),
                      read.on ? "on" : "off", field ? " (field too)" : "");
        checked += one;
    }
    if (talk.more != 0u)
        checked += ", and " + std::to_string(talk.more) + " more";
    if (checked.empty())
        checked = "none";
    std::string set;
    for (const int16_t flag : turnedOn)
    {
        char one[12];
        std::snprintf(one, sizeof(one), "%s%X", set.empty() ? "" : " ", static_cast<unsigned>(flag));
        set += one;
    }
    if (set.empty())
        set = "nothing";
    if (!mayTell())
        return;
    const double apart = static_cast<double>(talk.apart);
    if (!talk.someone)
    {
        std::fprintf(stderr, "[orbs] a talk with orb person %d %.0f away, too far to be theirs (reach %.0f); flags checked: %s\n",
                     talk.person, apart, static_cast<double>(logic::kTalkReach), checked.c_str());
        return;
    }
    if (spoiled != nullptr)
    {
        std::fprintf(stderr, "[orbs] talk with person %d (%.0f away): flags checked: %s; not learned (%s)\n", talk.person,
                     apart, checked.c_str(), spoiled);
        return;
    }
    const std::vector<int16_t> could = logic::rewardCheckCandidates(talk.record, talk.reads, turnedOn, talk.notIt);
    std::string verdict;
    if (!turnedOn.empty())
        verdict = "a reward given now: learned from the flags turned on (lines above)";
    else if (could.empty())
        verdict = "no flag checked could be their reward check, not learned";
    else if (could.size() > 1u)
    {
        verdict = "more than one flag could be their reward check, not learned:";
        for (const int16_t flag : could)
        {
            char one[8];
            std::snprintf(one, sizeof(one), " %X", static_cast<unsigned>(flag));
            verdict += one;
        }
    }
    else
    {
        loadTaken();
        const bool learned = logic::learnTaken(g_taken, talk.record, could[0]);
        char one[96];
        std::snprintf(one, sizeof(one), "flag %X is their reward check, on: had, %s", static_cast<unsigned>(could[0]),
                      learned ? "learned, off our maps" : "known already");
        verdict = one;
        if (learned)
        {
            std::ofstream out(takenFile(), std::ios::trunc);
            logic::writeTaken(out, g_taken);
            if (!out)
                verdict += " (could not write " + takenFile().string() + ")";
        }
    }
    std::fprintf(stderr, "[orbs] talk with person %d (%.0f away): flags checked: %s; turned on: %s; %s\n", talk.person, apart,
                 checked.c_str(), set.c_str(), verdict.c_str());
}

// The flags as they were on the field's last drawn frame, compared once the field is drawn
// again after a pause (more than a quarter second, or another mode drawn between): what a
// talk turned on, by whatever means. A battle in the pause, or another save, teaches nothing.
std::array<uint8_t, kFlagBytes> g_fieldFlags{};
uint32_t g_fieldFlagsAt = 0u;
bool g_pauseSeen = false, g_battleInPause = false;
std::chrono::steady_clock::time_point g_fieldDrawn{};
void watchFieldFlags(const uint8_t *rdram, uint32_t mode)
{
    const auto now = std::chrono::steady_clock::now();
    const uint32_t at = saveFlagsAt(rdram);
    if (mode == kModeBattle)
        g_battleInPause = true;
    if (mode == kModeTalk)
        openTalk(rdram);
    if (mode != kModeField)
    {
        g_pauseSeen = true;
        return;
    }
    const bool paused = g_pauseSeen || now - g_fieldDrawn > std::chrono::milliseconds(250);
    if (paused && at != 0u && at == g_fieldFlagsAt && !g_battleInPause)
    {
        const std::vector<int16_t> turnedOn = logic::flagsTurnedOn(g_fieldFlags.data(), rdram + at, kFlagBytes);
        learnFrom(rdram, turnedOn, "after a pause");
        size_t changed = 0u;
        for (size_t i = 0; i < kFlagBytes; ++i)
            for (unsigned bits = static_cast<unsigned>(rdram[at + i] & ~g_fieldFlags[i]) & 0xFFu; bits != 0u; bits &= bits - 1u)
                ++changed;
        endTalk(turnedOn, changed > logic::kTurnedOnMost ? "many flags at once: a save loaded" : nullptr);
    }
    else if (paused)
        endTalk({}, g_battleInPause ? "a battle in between" : "another save, or none");
    g_pauseSeen = false;
    g_battleInPause = false;
    g_fieldDrawn = now;
    g_fieldFlagsAt = at;
    if (at != 0u)
        std::memcpy(g_fieldFlags.data(), rdram + at, kFlagBytes);
}

// The party's district copied afresh: what was kept of it goes, so an orb taken or a
// person gone is forgotten.
void takeMarks(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    const auto now = std::chrono::steady_clock::now();
    marksForSession();
    const int32_t area = partyArea(rdram);
    if (!g_inField || runtime == nullptr || area < 0 || now - g_marksTaken < std::chrono::seconds(3))
        return;
    g_marksTaken = now;
    if (g_markPool == 0u)
        g_markPool = runtime->guestMalloc(static_cast<uint32_t>((kMarkPool * 2u + 1u) * kSnapStride), 16u) & 0x1FFFFFFFu;
    if (g_markPool == 0u)
        return;
    const uint32_t scratch = g_markPool + static_cast<uint32_t>(kMarkPool * 2u) * kSnapStride;
    std::vector<Mark> taken;
    // The map a kept mark is drawn on (empty when none was found) and the block found for it.
    struct Spot
    {
        std::string map;
        int32_t block = -1;
    };
    const auto keep = [&](bool chest, uint32_t record, uint32_t placeAt) -> Spot {
        Mark mark;
        mark.chest = chest;
        mark.area = area;
        mark.source = record;
        std::memcpy(mark.bytes, rdram + record, chest ? kMarkChestBytes : kPersonBytes);
        std::memcpy(rdram + scratch, rdram + record + placeAt, 12u);
        mark.blockId = static_cast<int32_t>(callGame(rdram, ctx, runtime, 0x001E39D0u, {kMapMgrAt, scratch}));
        mark.map = mapOfBlock(rdram, ctx, runtime, mark.blockId);
        if (!mark.map.empty() && taken.size() < 512u)
            taken.push_back(mark);
        return {mark.map, mark.blockId};
    };
    const uint32_t data = guestWord(rdram, kGameDataAt + 8u);
    const uint32_t groups = guestWord(rdram, guestWord(rdram, data + 0x6Cu) + 0xCu) & 0x1FFFFFFFu;
    const int32_t count = static_cast<int32_t>(guestWord(rdram, 0x004644A8u));
    for (int32_t g = 0; groups != 0u && g < count && g < 64; ++g)
    {
        const uint32_t group = groups + static_cast<uint32_t>(g) * 0x98u;
        const uint32_t records = guestWord(rdram, group + 0x8Cu) & 0x1FFFFFFFu;
        const int32_t people = static_cast<int16_t>(guestWord(rdram, group + 0x7Cu) & 0xFFFFu);
        for (int32_t i = 0; records != 0u && i < people; ++i)
        {
            const uint32_t record = records + static_cast<uint32_t>(i) * kPersonBytes;
            if (record + kPersonBytes > PS2_RAM_SIZE)
                break;
            // As it is without the bits a pass may have lent it.
            const bool lent = record == g_lent;
            if (!lent)
                tellOrbs(rdram, area, g, record);
            const int32_t flags = lent ? g_lentFlags & ~logic::doneOrbs(rdram, rdram + record, g_taken)
                                       : mapOrbs(rdram, rdram + record);
            const int32_t kind = lent ? g_lentKind : static_cast<int16_t>(guestWord(rdram, record + kPersonKind) & 0xFFFFu);
            const bool seen = drawnInWorld(rdram, record);
            const bool here = ((lent ? g_lentShown : rdram[record + kPersonShown]) & 1u) != 0u;
            // An orb they can give now is kept whether or not they stand in the world, as the
            // party's own map shows it (iterNext lends them the shown bit): Dah, 2026-12-12,
            // every icon on every map while it is there to be had.
            Spot spot;
            if (!lent && logic::keptForOtherMaps(flags, kind, here, seen))
                spot = keep(false, record, 0x38u);
            if (!lent)
                noteOrbStatus(rdram, record, area, seen, spot.map, spot.block);
        }
    }
    saveOrbStatus();
    callGame(rdram, ctx, runtime, kChestView, {scratch + 0x20u, kGameDataAt, 0xFFFFFFFFu});
    const uint32_t table = guestWord(rdram, scratch + 0x20u);
    const int32_t chests = guestWord(rdram, scratch + 0x24u) != 0u
                               ? static_cast<int16_t>(callGame(rdram, ctx, runtime, guestWord(rdram, table + 8u), {scratch + 0x20u}))
                               : 0;
    for (int32_t i = 0; i < chests && i < 256; ++i)
    {
        const uint32_t chest =
            callGame(rdram, ctx, runtime, guestWord(rdram, table + 0xCu), {scratch + 0x20u, static_cast<uint32_t>(i)}) & 0x1FFFFFFFu;
        if (chest == 0u || chest + kMarkChestBytes > PS2_RAM_SIZE)
            continue;
        const uint32_t conditions = guestWord(rdram, chest + 0x3Cu) & 0x1FFFFFFFu;
        if (conditions != 0u && conditions + 0xBu <= PS2_RAM_SIZE && (rdram[conditions + 0xAu] & 1u) == 0u &&
            (guestWord(rdram, chest + 0x40u) & 2u) != 0u)
            keep(true, chest, 0x14u);
    }
    // Nothing at all: the district is still loading. But not when the quarry list is this
    // district's: a district with no people, orbs or chests left (a looted dungeon) still has
    // its "?" circles to keep, and its beaten quarries' circles to drop.
    if (taken.empty() && rg::fullmap::bountyArea() != area)
        return;
    std::vector<Mark> before;
    for (auto it = g_marks.begin(); it != g_marks.end();)
    {
        if (it->area != area)
        {
            ++it;
            continue;
        }
        before.push_back(std::move(*it));
        it = g_marks.erase(it);
    }
    // The same people kept under the area next door, on blocks loaded now: the live list
    // shows them, so that older copy is not drawn behind them (one shopkeeper, two "$").
    {
        std::vector<std::pair<int32_t, bool>> known;
        const size_t twice = logic::dropKeptTwice(g_marks, taken, area, [&](int32_t block) {
            for (const auto &seen : known)
                if (seen.first == block)
                    return seen.second;
            const bool loaded = !mapOfBlock(rdram, ctx, runtime, block).empty();
            known.emplace_back(block, loaded);
            return loaded;
        });
        if (twice != 0u)
        {
            std::fprintf(stderr, "[minimap] area %d: %zu doubled people kept under another area dropped\n", area, twice);
        }
    }
    // The district's quarries (nextBounty), for the other maps: those found here, or, while
    // the ones found are still another area's, those kept before. A circle off every floor
    // (block -1) is not kept: its map is not known.
    if (rg::fullmap::bountyArea() == area)
    {
        // A circle kept while the party stood in another part of a map loaded now is the
        // live list's to tell: dropped, or a beaten quarry's "?" stayed there for good (Dah,
        // 2026-12-12: two stayed after their beasts were beaten, walked away from).
        const size_t dropped = logic::dropLoadedQuarries(
            g_marks, [&](int32_t block) { return !mapOfBlock(rdram, ctx, runtime, block).empty(); });
        if (dropped != 0u)
        {
            std::fprintf(stderr, "[minimap] area %d: %zu kept \"?\" circles of the maps here dropped\n", area, dropped);
        }
        for (const rg::bountyplaces::Spot &spot : rg::fullmap::bountySpots())
        {
            Mark mark;
            mark.quarry = true;
            mark.area = area;
            mark.blockId = spot.block;
            mark.map = mapOfBlock(rdram, ctx, runtime, spot.block);
            std::memcpy(mark.bytes + 0x38u, spot.place.data(), 12u);
            if (!mark.map.empty() && taken.size() < 576u)
                taken.push_back(mark);
        }
    }
    else
        std::copy_if(before.begin(), before.end(), std::back_inserter(taken), [](const Mark &mark) { return mark.quarry; });
    const bool same = before.size() == taken.size() &&
                      std::equal(before.begin(), before.end(), taken.begin(), [](const Mark &a, const Mark &b) {
                          return a.chest == b.chest && a.quarry == b.quarry && a.blockId == b.blockId && a.map == b.map &&
                                 std::memcmp(a.bytes, b.bytes, sizeof(a.bytes)) == 0;
                      });
    if (!same)
    {
        if (before.size() != taken.size())
            std::fprintf(stderr, "[minimap] area %d: %zu people and chests remembered\n", area, taken.size());
    }
    logic::addMarks(g_marks, taken, kMarksMax);
}

// MapFindBlockIdAtPos (a0 the map, a1 the place; the people pass's call returns to
// 0x326EE0) knows only the blocks loaded: a copy is answered the block it was seen in.
constexpr uint32_t kFindBlockId = 0x001E39D0u, kPeopleBlockReturn = 0x00326EE0u;
PS2Runtime::RecompiledFunction g_findBlockId = nullptr;

void findBlockId(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const bool people = getRegU32(ctx, 31) == kPeopleBlockReturn;
    g_findBlockId(rdram, ctx, runtime);
    if (people && g_passBounty)
        ctx->r[2] = _mm_set_epi64x(0, static_cast<int64_t>(g_bountyBlock));
    else if (people && g_passCopyShown)
        ctx->r[2] = _mm_set_epi64x(0, static_cast<int64_t>(g_passMarkBlock));
}

// Who the game's own lists drew on the maps (logic::copyOfLive): this map's passes so far
// and the whole of the one before (drawEntry starts a map).
std::vector<logic::Who> g_mapLive, g_lastMapLive;

void startMapLive()
{
    g_lastMapLive.swap(g_mapLive);
    g_mapLive.clear();
}

void noteLive(const uint8_t *rdram, uint32_t record)
{
    if (record != 0u && record + kPersonBytes <= PS2_RAM_SIZE && g_mapLive.size() < 1024u)
        g_mapLive.push_back(logic::whoOf(rdram + record));
}

// A copy of someone the game's own lists drew (logic::copyOfLive): not drawn, as that
// would be the same person twice on the map. Logged once each (at most 16).
bool copyOfLive(const Mark &mark, int32_t area)
{
    std::vector<logic::Who> live = g_mapLive;
    live.insert(live.end(), g_lastMapLive.begin(), g_lastMapLive.end());
    if (!logic::copyOfLive(mark.bytes, live))
        return false;
    static std::vector<std::pair<int16_t, int32_t>> told;
    const logic::Who who = logic::whoOf(mark.bytes);
    if (told.size() < 16u && std::find(told.begin(), told.end(), std::make_pair(who.id, mark.area)) == told.end())
    {
        told.emplace_back(who.id, mark.area);
        std::fprintf(stderr, "[minimap] doubled person id %d kind %d not drawn: copy of %08X kept under area %d, party in area %d\n",
                     who.id, who.kind, mark.source, mark.area, area);
    }
    return true;
}

// The next copy of the map being drawn (its entry in s2), written into a guest record, or
// 0 (and the pass is done with them).
uint32_t nextMark(uint8_t *rdram, const R5900Context *ctx, bool chest)
{
    size_t &next = g_markNext[chest], &slot = g_markSlot[chest];
    const uint32_t entry = getRegU32(ctx, 18) & 0x1FFFFFFFu;
    if (g_markPool != 0u && entry != 0u && entry + 0x78u <= PS2_RAM_SIZE)
    {
        const char *text = reinterpret_cast<const char *>(rdram + entry + 0x54u);
        const size_t length = strnlen(text, kMapNameBytes - 1u);
        const int32_t area = partyArea(rdram);
        while (next < g_marks.size() && slot < kMarkPool)
        {
            const Mark &mark = g_marks[next++];
            // The chests of the party's district are all in the game's own list.
            if (mark.quarry || mark.chest != chest || mark.map.size() != length || std::memcmp(mark.map.data(), text, length) != 0 ||
                (mark.area == area && (chest || std::find(g_passLive.begin(), g_passLive.end(), mark.source) != g_passLive.end())))
                continue;
            const int32_t flags = chest ? 0 : mapOrbs(rdram, mark.bytes);
            int16_t kind = 0;
            std::memcpy(&kind, mark.bytes + kPersonKind, sizeof(kind));
            if (!chest && (flags & 0x1E) == 0 && !((kind & 6) && (flags & 1)))
                continue;
            if (!chest && copyOfLive(mark, area))
                continue;
            const uint32_t record = g_markPool + static_cast<uint32_t>((chest ? kMarkPool : 0u) + slot++) * kSnapStride;
            std::memset(rdram + record, 0, kSnapStride);
            std::memcpy(rdram + record, mark.bytes, chest ? kMarkChestBytes : kPersonBytes);
            if (chest)
            {
                // Its conditions, met when it was copied: 16 bytes of zeros after it.
                const uint32_t conditions = record + kMarkChestBytes;
                const int16_t block = static_cast<int16_t>(mark.blockId);
                std::memcpy(rdram + record + 0x3Cu, &conditions, sizeof(conditions));
                std::memcpy(rdram + record + 0x26u, &block, sizeof(block));
            }
            else
                g_passMarkBlock = mark.blockId;
            return record;
        }
    }
    next = slot = 0u;
    if (!chest)
    {
        g_passLive.clear();
        g_revealDone = false;
    }
    return 0u;
}

// The reward for every transporter of a planet found (transporter_reward.h): the picker's
// pages show every person and orb person of the area, seen or not. The game keeps them all
// in its people table (game data +8, its +0x6C; groups of 0x98 bytes from its +0xC, as many
// as the count at 0x4644A8; each group's records, 0x58 bytes each, from +0x8C, +0x7C of
// them), places not visited included, with their places. The pass is handed each one it
// would show (a person on the map, +0x48 bit 0, or one with an orb) after its own list;
// the two checks that keep to the party's own block are answered yes for them.
size_t g_revealNext = 0u;           // the next record of the table for this pass

uint32_t nextRevealed(uint8_t *rdram)
{
    auto word = [&](uint32_t address) -> uint32_t
    {
        address &= 0x1FFFFFFFu;
        uint32_t value = 0u;
        if (address != 0u && address + 4u <= PS2_RAM_SIZE)
            std::memcpy(&value, rdram + address, 4);
        return value & 0x1FFFFFFFu;
    };
    const uint32_t table = word(word(0x004B8B30u + 8u) + 0x6Cu);
    const uint32_t groups = table ? word(table + 0xCu) : 0u;
    int32_t count = 0;
    std::memcpy(&count, rdram + 0x004644A8u, 4);
    size_t index = 0u;
    for (int32_t g = 0; groups != 0u && g < count && g < 64; ++g)
    {
        const uint32_t group = groups + uint32_t(g) * 0x98u;
        int16_t people = 0;
        std::memcpy(&people, rdram + group + 0x7Cu, 2);
        const uint32_t records = word(group + 0x8Cu);
        for (int i = 0; records != 0u && i < people; ++i, ++index)
        {
            if (index < g_revealNext)
                continue;
            const uint32_t record = records + uint32_t(i) * kPersonBytes;
            if (record + kPersonBytes > PS2_RAM_SIZE)
                continue;
            g_revealNext = index + 1u;
            int16_t kind = 0;
            const int32_t flags = mapOrbs(rdram, rdram + record);
            std::memcpy(&kind, rdram + record + kPersonKind, 2);
            const bool onMap = (kind & 6) && (flags & 1);
            if (!onMap && (flags & 0x1E) == 0)
                continue;
            if (std::find(g_passLive.begin(), g_passLive.end(), record) != g_passLive.end())
                continue;
            g_passLive.push_back(record);
            noteLive(rdram, record);
            return record;
        }
    }
    g_revealNext = 0u;
    return 0u;
}

// The quarries' circles (bounty_places.h), a red "?" on each on the corner map and the full
// one: handed to the people's pass last, as records of ours it would show (+0x38 the
// place). On the party's own floor the game checks the circle is of the map shown; the
// floor the picker has turned to shows those nearest its transporter.
uint32_t g_bountyPool = 0u;
constexpr size_t kBountyMax = 64u;
size_t g_bountyNext = 0u;   // the area's own first, then the kept ones of the others (g_marks)
size_t g_bountySlot = 0u;   // the pool's records this pass has written

// A block's floors are the minimap's entries of one name, each with its range of heights
// (MinimapDrawEntry: s4 the minimap, s2 the entry; the list at +0x12C: entries at +8, 0x78
// bytes each, +0x18 how many; an entry's range at +0x10 and +0x14, its name at +0x54). A
// place is on the floor whose range holds it, or comes nearest to: a room's box can end
// just under its floor's range. The factory's ship deck is one floor and the hall under it
// another, of one block. 0 on the floor drawn, 1 above it, -1 below.
int floorFromDrawn(const uint8_t *rdram, const R5900Context *ctx, float height)
{
    const uint32_t minimap = getRegU32(ctx, 20) & 0x1FFFFFFFu, drawn = getRegU32(ctx, 18) & 0x1FFFFFFFu;
    if (minimap == 0u || minimap + 0x148u > PS2_RAM_SIZE || drawn == 0u || drawn + 0x78u > PS2_RAM_SIZE)
        return 0;
    const auto range = [&](uint32_t entry, float &low, float &high) {
        std::memcpy(&low, rdram + entry + 0x10u, sizeof(low));
        std::memcpy(&high, rdram + entry + 0x14u, sizeof(high));
        return height <= low ? low - height : height > high ? height - high : 0.0f;
    };
    float low = 0.0f, high = 0.0f, otherLow = 0.0f, otherHigh = 0.0f;
    const float distance = range(drawn, low, high);
    uint32_t entries = 0u;
    int16_t count = 0;
    std::memcpy(&entries, rdram + minimap + 0x12Cu + 8u, sizeof(entries));
    std::memcpy(&count, rdram + minimap + 0x12Cu + 0x18u, sizeof(count));
    entries &= 0x1FFFFFFFu;
    for (int32_t i = 0; entries != 0u && distance > 0.0f && i < count; ++i)
    {
        const uint32_t entry = entries + static_cast<uint32_t>(i) * 0x78u;
        if (entry + 0x78u > PS2_RAM_SIZE)
            break;
        if (entry != drawn && std::memcmp(rdram + entry + 0x54u, rdram + drawn + 0x54u, 0x22u) == 0 &&
            range(entry, otherLow, otherHigh) < distance)
            return height > high ? 1 : -1;
    }
    // Far from every floor there is: another block's.
    constexpr float kFar = 1500.0f;
    return distance <= kFar ? 0 : height > high ? 1 : -1;
}

// The line under the full map: every quarry of the area whose sheet the party holds, and
// where its sheet says it is, on whichever floor the map is turned to. Once the party is
// near one, whether it is well above or below: the factory's is up on the ship in its hall.
void tellBounties(const uint8_t *rdram, const std::vector<rg::bountyplaces::Spot> &spots)
{
    constexpr uint32_t kPlace = 0x70u;                // of a character
    constexpr float kNear = 3000.0f, kApart = 300.0f; // about 15 m up or down
    const uint32_t leader = rg::fieldpace::leader() & 0x1FFFFFFFu;
    float at[3] = {};
    const bool known = leader != 0u && leader + kPlace + sizeof(at) <= PS2_RAM_SIZE;
    if (known)
        std::memcpy(at, rdram + leader + kPlace, sizeof(at));
    std::vector<rg::bountyplaces::Bounty> shown;
    for (const rg::bountyplaces::Spot &spot : spots)
    {
        std::vector<rg::bountyplaces::Bounty> bounties = spot.bounties;
        const float up = spot.place[1] - at[1];
        if (known && std::hypot(spot.place[0] - at[0], spot.place[2] - at[2]) < kNear && std::abs(up) > kApart)
            for (rg::bountyplaces::Bounty &bounty : bounties)
                bounty.where = up > 0.0f ? 1 : -1;
        rg::bountyplaces::merge(shown, bounties);
    }
    rg::fullmap::setBountyLine(shown);
}

// A quarry's record of ours, its place on the floor drawn (the only heights the pass draws).
uint32_t bountyRecord(uint8_t *rdram, const R5900Context *ctx, const float (&at)[3])
{
    const uint32_t record = g_bountyPool + static_cast<uint32_t>(g_bountySlot++) * kSnapStride;
    std::memset(rdram + record, 0, kPersonBytes);
    const int16_t kind = 2;
    const int32_t flags = 1;
    std::memcpy(rdram + record + kPersonKind, &kind, sizeof(kind));
    std::memcpy(rdram + record + kPersonFlags, &flags, sizeof(flags));
    rdram[record + kPersonShown] = 1u;
    float low = 0.0f, high = 0.0f;
    std::memcpy(&low, rdram + (getRegU32(ctx, 18) & 0x1FFFFFFFu) + 0x10u, sizeof(low));
    std::memcpy(&high, rdram + (getRegU32(ctx, 18) & 0x1FFFFFFFu) + 0x14u, sizeof(high));
    const float place[3] = {at[0], 0.5f * (low + high), at[2]};
    std::memcpy(rdram + record + 0x38u, place, sizeof(place));
    return record;
}

uint32_t nextBounty(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    const std::vector<rg::bountyplaces::Spot> &spots = rg::fullmap::bountySpots();
    if (g_bountyPool == 0u && runtime != nullptr)
        g_bountyPool = runtime->guestMalloc(static_cast<uint32_t>(kBountyMax * kSnapStride), 16u) & 0x1FFFFFFFu;
    // The party's area's own, found live, only in the field: outside it (the transporter
    // menu's Teleport page, the main menu) they are among the kept ones.
    const size_t own = g_inField ? std::min(spots.size(), kBountyMax) : 0u;
    while (g_bountyPool != 0u && g_bountyNext < own && g_bountySlot < kBountyMax)
    {
        const size_t index = g_bountyNext++;
        const rg::bountyplaces::Spot &spot = spots[index];
        if (floorFromDrawn(rdram, ctx, spot.place[1]) != 0)
            continue;
        const float at[3] = {spot.place[0], spot.place[1], spot.place[2]};
        const uint32_t record = bountyRecord(rdram, ctx, at);
        g_bountyBlock = spot.block;
        g_bountyOtherFloor = spot.block < 0;
        return record;
    }
    // The other areas' quarries kept by takeMarks, on the map of their own name (Dah,
    // 2026-12-12: on every map, from any area), while their circle was there when last seen.
    const uint32_t entry = getRegU32(ctx, 18) & 0x1FFFFFFFu;
    const int32_t area = partyArea(rdram);
    while (g_bountyPool != 0u && entry != 0u && entry + 0x78u <= PS2_RAM_SIZE && g_bountyNext >= own &&
           g_bountyNext - own < g_marks.size() && g_bountySlot < kBountyMax)
    {
        const Mark &mark = g_marks[g_bountyNext++ - own];
        const char *text = reinterpret_cast<const char *>(rdram + entry + 0x54u);
        const size_t length = strnlen(text, kMapNameBytes - 1u);
        // The party's own area's are the live ones above while those are of this area.
        if (!mark.quarry || (g_inField && mark.area == area && rg::fullmap::bountyArea() == area) ||
            mark.map.size() != length || std::memcmp(mark.map.data(), text, length) != 0)
            continue;
        float at[3];
        std::memcpy(at, mark.bytes + 0x38u, sizeof(at));
        if (floorFromDrawn(rdram, ctx, at[1]) != 0)
            continue;
        const uint32_t record = bountyRecord(rdram, ctx, at);
        g_bountyBlock = mark.blockId;
        g_bountyOtherFloor = true;
        return record;
    }
    g_bountyNext = 0u;
    g_bountySlot = 0u;
    // The pass is made once for each loaded map (s3 of s0).
    if (g_inField && !g_active && getRegU32(ctx, 19) + 1u >= getRegU32(ctx, 16))
        tellBounties(rdram, spots);
    return 0u;
}

void iterNext(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    if (ra == kChestIterReturn && g_stairsPending)
    {
        g_stairsPending = false;
        stairsInPass(rdram, ctx, runtime);
    }
    g_iterNext(rdram, ctx, runtime);
    if (ra == kChestIterReturn)
    {
        g_chestCopy = false;
        if (g_people && getRegU32(ctx, 2) == 0u)
        {
            if (const uint32_t chest = nextMark(rdram, ctx, true))
            {
                ctx->r[2] = _mm_set_epi64x(0, static_cast<int64_t>(chest));
                g_chestCopy = true;
            }
        }
        return;
    }
    if (!g_people || ra != kPeopleNextReturn)
    {
        return;
    }
    giveBack(rdram);
    g_passCopyShown = false;
    g_passReveal = false;
    g_passBounty = false;
    g_watchRecord = 0u;
    {
        const uint32_t own = getRegU32(ctx, 2) & 0x1FFFFFFFu;
        // Other places' pages: the maps outside the field (the transporter menu's Teleport page, Dah 2026-12-11, and the main menu's).
        const bool picker = !g_active && !g_inField;
        if (own != 0u)
        {
            g_passPeople.push_back(own);
            // Drawn from the game's own list: its remembered copy (nextMark) is not drawn too.
            g_passLive.push_back(own);
            noteLive(rdram, own);
        }
        else if (const uint32_t orb = g_revealDone || g_markNext[0] != 0u || g_revealNext != 0u || g_bountyNext != 0u ? 0u : nextOrbPerson(rdram))
        {
            ctx->r[2] = _mm_set_epi64x(0, static_cast<int64_t>(orb));
            g_passLive.push_back(orb);
            noteLive(rdram, orb);
        }
        else
        {
            if (picker && !g_revealDone && g_bountyNext == 0u && rg::transporterreward::planetComplete(rdram))
            {
                if (const uint32_t person = nextRevealed(rdram))
                {
                    ctx->r[2] = _mm_set_epi64x(0, static_cast<int64_t>(person));
                    g_passReveal = true;
                    g_revealPerson = person;
                }
                else
                    g_revealDone = true;
            }
            if (!g_passReveal && g_bountyNext == 0u)
            {
                if (const uint32_t copy = nextMark(rdram, ctx, false))
                {
                    ctx->r[2] = _mm_set_epi64x(0, static_cast<int64_t>(copy));
                    g_passCopyShown = true;
                }
            }
        }
    }
    if (getRegU32(ctx, 2) == 0u)
    {
        if (const uint32_t room = nextBounty(rdram, ctx, runtime))
        {
            ctx->r[2] = _mm_set_epi64x(0, static_cast<int64_t>(room));
            g_passBounty = true;
            std::copy(std::begin(kBountyRed), std::end(kBountyRed), g_dot);
            return;
        }
    }
    g_dot[0] = g_dot[1] = g_dot[2] = 0x80u;
    const uint32_t person = getRegU32(ctx, 2) & 0x1FFFFFFFu;
    if (person == 0u || person + 0x58u > PS2_RAM_SIZE)
    {
        return;
    }
    g_watchRecord = person;
    int16_t kind = 0;
    int32_t flags = 0;
    std::memcpy(&kind, rdram + person + kPersonKind, sizeof(kind));
    std::memcpy(&flags, rdram + person + kPersonFlags, sizeof(flags));
    // An orb is drawn without the map's bit (+0x48 bit 0; NpcObjDrawIcons reads only
    // +0x48 & 0x3E): Silma, a blue orb in the Gladius tower, had none and no dot. The
    // bit is lent with the pointer's kind and given back with the next person.
    const uint8_t shown = rdram[person + kPersonShown];
    // Each person with an orb left the pass meets, logged once (at most 32): who it lets
    // through and what their record says ("[orb] ...", for Silma's case).
    const int32_t left = mapOrbs(rdram, rdram + person);
    if (left & 0x1E)
    {
        static uint32_t seen[32] = {};
        static int count = 0;
        bool known = false;
        for (int i = 0; i < count; ++i)
            known = known || seen[i] == person;
        if (!known && count < 32)
        {
            seen[count++] = person;
            int16_t ids[4] = {};
            std::memcpy(ids, rdram + person + 0x1Cu, sizeof(ids));
            std::fprintf(stderr, "[orb] person %08X id %d kind %d flags %X left %X shown %u ids %X %X %X %X\n", person,
                         personId(rdram, person), kind, flags, left & 0x1E, shown, ids[0] & 0xFFFF, ids[1] & 0xFFFF,
                         ids[2] & 0xFFFF, ids[3] & 0xFFFF);
        }
    }
    if (orbColour(left, g_dot) && (!(kind & 6) || !(flags & 1) || !(shown & 1)))
    {
        g_lent = person;
        g_lentKind = kind;
        g_lentFlags = flags;
        g_lentShown = shown;
        rdram[person + kPersonShown] = static_cast<uint8_t>(shown | 1u);
        const int16_t lent = static_cast<int16_t>(kind | 2);
        std::memcpy(rdram + person + kPersonKind, &lent, sizeof(lent));
        const int32_t lentFlags = flags | 1;
        std::memcpy(rdram + person + kPersonFlags, &lentFlags, sizeof(lentFlags));
    }
}

// The map's icons held steady (Dah, 2026-12-10: no pulsing, nothing fading out and
// back). MinimapUpdate (a0 the slot) steps two waves each frame: +0x164, (1 + cos)/2
// over the first half of its cycle and 1 after, the alpha the rings and markers are
// drawn at (0x80 times it: they faded to nothing and back); +0x16C, a timer whose
// ease (MinimapEaseFactor 0x323DD0, 1 once past the float at 0x482B98) sizes them.
// Both are put at rest after it.
constexpr uint32_t kSlotUpdate = 0x003295A0u;
constexpr uint32_t kSlotPulse = 0x164u;
constexpr uint32_t kSlotEaseTime = 0x16Cu;
constexpr uint32_t kEaseRestTime = 0x00482B98u;

void slotUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t slot = getRegU32(ctx, 4) & 0x1FFFFFFFu;
    g_slotUpdate(rdram, ctx, runtime);
    if (slot != 0u && slot + kSlotEaseTime + 4u <= PS2_RAM_SIZE)
    {
        const float rest = 1.0f;
        std::memcpy(rdram + slot + kSlotPulse, &rest, sizeof(rest));
        std::memcpy(rdram + slot + kSlotEaseTime, rdram + kEaseRestTime, sizeof(float));
    }
}

// The full map's colour (MinimapSetFullView gives black at 0x40, half seen through):
// with the maps redrawn, more solid, so the rooms read over a busy scene.
// MinimapSetColor(minimap, r, g, b, t0 alpha).
constexpr uint32_t kSetColor = 0x00324990u;
constexpr uint32_t kFullViewColorReturn = 0x001D9CDCu;
constexpr uint32_t kFullViewAlpha = 0x40u, kFullViewAlphaRedrawn = 0x5Cu;

void setColor(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_relief.load(std::memory_order_relaxed) && getRegU32(ctx, 31) == kFullViewColorReturn &&
        getRegU32(ctx, 8) == kFullViewAlpha)
    {
        ctx->r[8] = _mm_set_epi64x(0, kFullViewAlphaRedrawn);
    }
    g_setColor(rdram, ctx, runtime);
}

// A message window's background (MesWinDrawFrameBg: a0 the packet, a1 its rect, x, y,
// w, h in pixels; the field's "Use transporter" prompt is one): a dark band whose
// right end fades out over 0x30 pixels past its width, and ran on under the corner map's lower third,
// darkening the parchment. Ended a little before the map instead.
constexpr uint32_t kMesWinBg = 0x00277720u;
constexpr int kMesWinFade = 0x30;
constexpr int kMesWinMapGap = 6;

// And the window itself moved left as far as its text needs to end clear of the map
// (the field prompt's "Use transporter" touched it): MesWinCalcPos (a0 the window,
// called only from MesWinDraw, before the band is drawn) leaves the window's x at
// +0x40; the shift each window needs is learnt from its band below, measured from where
// it would be unshifted, so it holds steady. The text ends about 0x4B short of the
// band's full width (measured: 0x10 short of the rect at a full-width band was an
// overestimate by about 0x3B).
constexpr uint32_t kMesWinCalcPos = 0x002710B0u;
constexpr uint32_t kMesWinX = 0x40u;
constexpr uint32_t kMesWinWidth = 0x54u;
constexpr uint32_t kMesWinMargin = 0x0045F200u;
constexpr int kMesWinTextInset = 0x4B;
constexpr int kMesWinTextGap = 8;
uint32_t g_calcWin = 0u;
std::unordered_map<uint32_t, int32_t> g_winShift;

bool cornerMapShown()
{
    return std::chrono::steady_clock::now() - g_mapPlaced < std::chrono::milliseconds(100);
}

void mesWinCalcPos(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t win = getRegU32(ctx, 4) & 0x1FFFFFFFu;
    g_mesWinCalcPos(rdram, ctx, runtime);
    g_calcWin = win;
    if (win == 0u || win + kMesWinX + 4u > PS2_RAM_SIZE || !cornerMapShown())
    {
        return;
    }
    const auto it = g_winShift.find(win);
    if (it != g_winShift.end() && it->second > 0)
    {
        int32_t x = 0;
        std::memcpy(&x, rdram + win + kMesWinX, sizeof(x));
        x -= it->second;
        std::memcpy(rdram + win + kMesWinX, &x, sizeof(x));
    }
}

void mesWinBg(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t rect = getRegU32(ctx, 5) & 0x1FFFFFFFu;
    if (cornerMapShown() && rect != 0u && rect + 16u <= PS2_RAM_SIZE)
    {
        int32_t r[4];
        std::memcpy(r, rdram + rect, sizeof(r));
        const float left = g_mapLeft >= 1024.0f ? g_mapLeft - 1792.0f : g_mapLeft;
        const float top = g_mapTop >= 1024.0f ? g_mapTop - 1824.0f : g_mapTop;
        const int end = static_cast<int>(left) - kMesWinMapGap;
        if (g_calcWin != 0u && r[1] + r[3] > static_cast<int>(top))
        {
            int32_t &shift = g_winShift[g_calcWin];
            // From the band's full width, not this rect's: it is scaled about its centre
            // while the window opens. MesWinDraw: width 2n + 0x70 + the window's (+0x54),
            // n the word at 0x45F200 less 1.
            int32_t n = 0;
            int16_t winWidth = 0;
            std::memcpy(&n, rdram + kMesWinMargin, sizeof(n));
            std::memcpy(&winWidth, rdram + g_calcWin + kMesWinWidth, sizeof(winWidth));
            n = static_cast<int16_t>(n - 1);
            const int fullWidth = 2 * n + 0x70 + winWidth;
            const int textEnd = r[0] + r[2] / 2 + fullWidth / 2 - kMesWinTextInset + shift;
            const int limit = static_cast<int>(left) - kMesWinTextGap;
            const int32_t want = std::max(0, textEnd - limit);
            // Takes effect from the next draw: this frame's band is placed already.
            shift = want;
        }
        // The fade is drawn past the rect's width, from x + w to x + w + 0x30.
        if (r[1] + r[3] > static_cast<int>(top) && r[0] + r[2] + kMesWinFade > end && end - kMesWinFade - r[0] > kMesWinFade)
        {
            int32_t narrowedRect[4] = {r[0], r[1], end - kMesWinFade - r[0], r[3]};
            std::memcpy(rdram + rect, narrowedRect, sizeof(narrowedRect));
            g_mesWinBg(rdram, ctx, runtime);
            std::memcpy(rdram + rect, r, sizeof(r));
            return;
        }
    }
    g_mesWinBg(rdram, ctx, runtime);
}

// a1 and a2 the window's size.
void setWinSize(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_enabled.load(std::memory_order_relaxed) && int32_t(getRegU32(ctx, 5)) == kNormalWidth &&
        int32_t(getRegU32(ctx, 6)) == kNormalHeight)
    {
        ctx->r[5] = _mm_set_epi64x(0, kWindow);
        ctx->r[6] = _mm_set_epi64x(0, kWindow);
    }
    g_setWinSize(rdram, ctx, runtime);
}

// a1 and a2 the window's corner, -1 for the game's own.
void setAnchor(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_enabled.load(std::memory_order_relaxed) && int32_t(getRegU32(ctx, 5)) == -1 &&
        int32_t(getRegU32(ctx, 6)) == -1)
    {
        ctx->r[5] = _mm_set_epi64x(0, kSourceX);
        ctx->r[6] = _mm_set_epi64x(0, kSourceY);
    }
    g_setAnchor(rdram, ctx, runtime);
}

// a1: 0 nearest, 1 filtered.
void setTexFilter(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_active && getRegU32(ctx, 31) == kCompositeFilterReturn)
    {
        ctx->r[5] = _mm_set_epi64x(0, 1);
    }
    g_setTexFilter(rdram, ctx, runtime);
}

} // namespace



// The floor badge: the floor you are on, read from the end of the map block's place name
// ("Zerard: Gladius Towers: 1st Tower: 5F"; "B2F" below ground). MapUpdatePlayerLocation
// asks MapBlockGetPlaceNameMsgId for the place each frame (from 0x1FF824). The names are
// a message table the transporter menu loads (normal_TransMenuResPoll stores it at
// gp - 0x9FC), not there while exploring: whenever it is, all of its names are read (its
// entries a list from +0x40: id, text, next, as MsgTableLookup walks it) and each place's
// floor kept, in memory and in cache/place-floors.txt, so every floor is known from then
// on, in later runs too.
constexpr uint32_t kPlaceNameId = 0x001E0060u;
constexpr uint32_t kPlaceNameFromLocation = 0x001FF824u;
constexpr int32_t kMsgTableFromGp = -0x9FC;
constexpr const char *kFloorCache = "cache/place-floors.txt";
PS2Runtime::RecompiledFunction g_placeNameId = nullptr;
std::mutex g_floorsMutex;
std::unordered_map<int32_t, int> g_floors;
uint32_t g_scannedTable = 0u;
// 0 none, n the nth floor, -n the nth below ground.
std::atomic<int> g_floor{0};

int floorFromName(const uint8_t *rdram, uint32_t address)
{
    address &= 0x1FFFFFFFu;
    if (address == 0u || address + 160u >= PS2_RAM_SIZE)
    {
        return 0;
    }
    std::string text;
    for (uint32_t i = 0; i < 160u && rdram[address + i] != 0u; ++i)
    {
        text += static_cast<char>(rdram[address + i]);
    }
    // The last word: [B]digits F.
    size_t end = text.size();
    while (end > 0u && (text[end - 1u] == ' ' || static_cast<uint8_t>(text[end - 1u]) < 0x20u))
    {
        --end;
    }
    size_t start = end;
    while (start > 0u && text[start - 1u] != ' ' && text[start - 1u] != ':')
    {
        --start;
    }
    std::string word = text.substr(start, end - start);
    if (word.size() < 2u || (word.back() != 'F' && word.back() != 'f'))
    {
        return 0;
    }
    word.pop_back();
    const bool below = !word.empty() && (word[0] == 'B' || word[0] == 'b');
    if (below)
    {
        word.erase(0, 1);
    }
    if (word.empty() || word.size() > 2u ||
        !std::all_of(word.begin(), word.end(), [](char c) { return c >= '0' && c <= '9'; }))
    {
        return 0;
    }
    const int number = std::atoi(word.c_str());
    return below ? -number : number;
}

void loadFloorCache()
{
    std::FILE *file = std::fopen(kFloorCache, "r");
    if (!file)
    {
        return;
    }
    int id = 0, floor = 0;
    std::lock_guard<std::mutex> lock(g_floorsMutex);
    while (std::fscanf(file, "%d %d", &id, &floor) == 2)
    {
        g_floors[id] = floor;
    }
    std::fclose(file);
}

void scanPlaceNames(const uint8_t *rdram, uint32_t table)
{
    std::unordered_map<int32_t, int> found;
    uint32_t node = (table + 0x40u) & 0x1FFFFFFFu;
    for (int i = 0; i < 8192 && node != 0u && node + 12u < PS2_RAM_SIZE; ++i)
    {
        int32_t id = 0;
        uint32_t text = 0u, next = 0u;
        std::memcpy(&id, rdram + node, 4u);
        std::memcpy(&text, rdram + node + 4u, 4u);
        std::memcpy(&next, rdram + node + 8u, 4u);
        if (const int floor = floorFromName(rdram, text); floor != 0)
        {
            found[id] = floor;
        }
        node = next & 0x1FFFFFFFu;
    }
    if (found.empty())
    {
        return;
    }
    std::lock_guard<std::mutex> lock(g_floorsMutex);
    bool changed = false;
    for (const auto &item : found)
    {
        auto &kept = g_floors[item.first];
        changed = changed || kept != item.second;
        kept = item.second;
    }
    if (changed)
    {
        std::error_code error;
        std::filesystem::create_directories("cache", error);
        if (std::FILE *file = std::fopen(kFloorCache, "w"))
        {
            for (const auto &item : g_floors)
            {
                std::fprintf(file, "%d %d\n", item.first, item.second);
            }
            std::fclose(file);
        }
    }
    if (std::getenv("RG_MAP_FLOOR_LOG"))
    {
        std::fprintf(stderr, "[minimap] place names read: %zu floors\n", found.size());
    }
}


// Stairs. The map art does not mark them (only a little hook in its lines, too like other
// shapes to tell apart), so they are found in the map block's collision: a stair's ramp is
// one sloped plane, big and rising at least 1.5 m, running along a wall's direction; the
// rough ground's slopes are many small ones at all angles. Found once per block
// (MapBlockCollectAllCollTris(block, out, max, box {max corner, min corner}); records 0x60
// bytes, the corners at +0, +0x10, +0x20), drawn in the chest pass (see stairsInPass).
constexpr uint32_t kCollectAllTris = 0x001DF9A0u;
constexpr uint32_t kTriBytes = 0x60u;
constexpr uint32_t kTrisPerCall = 160u;

struct Stair
{
    float x0 = 0.0f, z0 = 0.0f, x1 = 0.0f, z1 = 0.0f; // the ground it covers
    float low = 0.0f, high = 0.0f;
    bool alongX = false; // the way it climbs
};

struct CollTri
{
    float p[3][3];
};

uint32_t g_collBuffer = 0u;
uint32_t g_stairsBlock = 0u;
std::vector<Stair> g_stairs;

int32_t g_place = -1;
int32_t g_stairsPlace = -2; // where g_stairs were found
// Every stair found so far, with the map it belongs on (g_entryKey).
std::map<uint64_t, std::vector<Stair>> g_stairsKnown;
void collectBox(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t block, float x0, float z0, float x1,
                float z1, std::vector<CollTri> &out, int depth)
{
    const uint32_t box = g_collBuffer + kTrisPerCall * kTriBytes;
    const float corners[8] = {x1, 1.0e6f, z1, 1.0f, x0, -1.0e6f, z0, 1.0f};
    std::memcpy(rdram + (box & 0x1FFFFFFFu), corners, sizeof(corners));
    const uint32_t count = callGame(rdram, ctx, runtime, kCollectAllTris, {block, g_collBuffer, kTrisPerCall, box});
    if (count >= kTrisPerCall && depth < 12)
    {
        const float mx = (x0 + x1) * 0.5f, mz = (z0 + z1) * 0.5f;
        collectBox(rdram, ctx, runtime, block, x0, z0, mx, mz, out, depth + 1);
        collectBox(rdram, ctx, runtime, block, mx, z0, x1, mz, out, depth + 1);
        collectBox(rdram, ctx, runtime, block, x0, mz, mx, z1, out, depth + 1);
        collectBox(rdram, ctx, runtime, block, mx, mz, x1, z1, out, depth + 1);
        return;
    }
    for (uint32_t i = 0; i < count && i < kTrisPerCall; ++i)
    {
        float f[12];
        std::memcpy(f, rdram + ((g_collBuffer + i * kTriBytes) & 0x1FFFFFFFu), sizeof(f));
        CollTri t;
        for (int k = 0; k < 3; ++k)
            for (int c = 0; c < 3; ++c)
                t.p[k][c] = f[k * 4 + c];
        out.push_back(t);
    }
}

std::vector<Stair> findStairs(const std::vector<CollTri> &tris)
{
    struct Group
    {
        float n[3], d, area, x0, x1, z0, z1, y0, y1;
    };
    std::vector<Group> groups;
    // Flat ground (centre, reach and height), for the floor at a stair's two ends.
    struct Flat
    {
        float x, z, r, y;
    };
    std::vector<Flat> flats;
    std::unordered_set<std::string> seen;
    for (const CollTri &t : tris)
    {
        char key[160];
        std::snprintf(key, sizeof(key), "%.0f %.0f %.0f %.0f %.0f %.0f %.0f %.0f %.0f", t.p[0][0], t.p[0][1], t.p[0][2],
                      t.p[1][0], t.p[1][1], t.p[1][2], t.p[2][0], t.p[2][1], t.p[2][2]);
        if (!seen.insert(key).second)
            continue;
        const float u[3] = {t.p[1][0] - t.p[0][0], t.p[1][1] - t.p[0][1], t.p[1][2] - t.p[0][2]};
        const float v[3] = {t.p[2][0] - t.p[0][0], t.p[2][1] - t.p[0][1], t.p[2][2] - t.p[0][2]};
        float n[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
        const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
        if (l <= 0.0f)
            continue;
        for (float &c : n)
            c /= l;
        if (n[1] > 0.96f)
        {
            const float cx = (t.p[0][0] + t.p[1][0] + t.p[2][0]) / 3.0f;
            const float cz = (t.p[0][2] + t.p[1][2] + t.p[2][2]) / 3.0f;
            float r = 0.0f;
            for (int k = 0; k < 3; ++k)
                r = std::max(r, std::hypot(t.p[k][0] - cx, t.p[k][2] - cz));
            flats.push_back({cx, cz, r, t.p[0][1]});
            continue;
        }
        // Sloped and walkable: not floor, not wall.
        if (n[1] <= 0.45f || n[1] >= 0.96f)
            continue;
        const float d = n[0] * t.p[0][0] + n[1] * t.p[0][1] + n[2] * t.p[0][2];
        const float x0 = std::min({t.p[0][0], t.p[1][0], t.p[2][0]}), x1 = std::max({t.p[0][0], t.p[1][0], t.p[2][0]});
        const float z0 = std::min({t.p[0][2], t.p[1][2], t.p[2][2]}), z1 = std::max({t.p[0][2], t.p[1][2], t.p[2][2]});
        const float y0 = std::min({t.p[0][1], t.p[1][1], t.p[2][1]}), y1 = std::max({t.p[0][1], t.p[1][1], t.p[2][1]});
        bool placed = false;
        for (Group &g : groups)
        {
            // The same plane (within about 3 degrees and 4 units), touching.
            if (g.n[0] * n[0] + g.n[1] * n[1] + g.n[2] * n[2] > 0.9986f && std::fabs(g.d - d) < 4.0f &&
                x0 <= g.x1 + 2.0f && x1 >= g.x0 - 2.0f && z0 <= g.z1 + 2.0f && z1 >= g.z0 - 2.0f)
            {
                g.area += 0.5f * l;
                g.x0 = std::min(g.x0, x0), g.x1 = std::max(g.x1, x1);
                g.z0 = std::min(g.z0, z0), g.z1 = std::max(g.z1, z1);
                g.y0 = std::min(g.y0, y0), g.y1 = std::max(g.y1, y1);
                placed = true;
                break;
            }
        }
        if (!placed)
            groups.push_back({{n[0], n[1], n[2]}, d, 0.5f * l, x0, x1, z0, z1, y0, y1});
    }
    // Floor at height y within `reach` of (x, z).
    const auto floorNear = [&flats](float x, float z, float y) {
        for (const Flat &f : flats)
        {
            if (std::fabs(f.y - y) <= 6.0f && std::hypot(f.x - x, f.z - z) <= f.r + 24.0f)
                return true;
        }
        return false;
    };
    std::vector<Stair> found;
    for (const Group &g : groups)
    {
        // Rising 1.5 m or more, and built: a hillside is none (logic::builtStair).
        const float ux = -g.n[0], uz = -g.n[2], h = std::sqrt(ux * ux + uz * uz);
        if (g.y1 - g.y0 < 30.0f || h <= 0.0f ||
            !logic::builtStair(g.area * g.n[1], g.x1 - g.x0, g.z1 - g.z0, std::max(std::fabs(ux), std::fabs(uz)) / h))
            continue;
        // Walkable floor at both ends, at their heights: a slope leading to nothing (a
        // ramp's underside, a stair into another block) is not drawn (Dah, 2026-11-20).
        {
            const float cx = 0.5f * (g.x0 + g.x1), cz = 0.5f * (g.z0 + g.z1);
            const float dx = ux / h, dz = uz / h;
            const float half = std::fabs(dx) * (g.x1 - g.x0) * 0.5f + std::fabs(dz) * (g.z1 - g.z0) * 0.5f + 10.0f;
            if (!floorNear(cx + dx * half, cz + dz * half, g.y1) || !floorNear(cx - dx * half, cz - dz * half, g.y0))
                continue;
        }
        Stair stair;
        stair.x0 = g.x0, stair.x1 = g.x1;
        stair.z0 = g.z0, stair.z1 = g.z1;
        stair.low = g.y0;
        stair.high = g.y1;
        stair.alongX = std::fabs(ux) > std::fabs(uz);
        found.push_back(stair);
    }
    return found;
}

void loadStairs(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t block)
{
    static int wait = 0;
    // Once for each part of a place the leader is in; those found in the part before are
    // kept with their map (g_stairsKnown).
    if (block != g_stairsBlock || g_place != g_stairsPlace)
        g_stairs.clear();
    if (block == 0u || (block == g_stairsBlock && g_place == g_stairsPlace) || ++wait % 30 != 0)
        return;
    if (g_collBuffer == 0u)
        g_collBuffer = runtime->guestMalloc(kTrisPerCall * kTriBytes + 64u, 16u);
    if (g_collBuffer == 0u)
        return;
    std::vector<CollTri> tris;
    collectBox(rdram, ctx, runtime, block, -60000.0f, -60000.0f, 60000.0f, 60000.0f, tris, 0);
    // Not loaded yet: asked again a little later.
    if (tris.empty())
        return;
    g_stairsBlock = block;
    g_stairsPlace = g_place;
    g_stairs = findStairs(tris);
    {
        std::fprintf(stderr, "[minimap] block %08x: %zu collision triangles, %zu stairs\n", block, tris.size(),
                     g_stairs.size());
        for (const Stair &st : g_stairs)
            std::fprintf(stderr, "[minimap]   stair at %.0f, %.0f, %.0f to %.0f\n", st.x0, st.z0, st.low, st.high);
    }
}

// The chest pass's first look for a chest (IterNext from 0x326B88, each pass, chests or
// none): its frame holds the minimap (s4), the packet (s1) with the icon sheet bound, the
// floor's height range (sp + 0x7C0 below, + 0x7BC above), the world origin (sp + 0x670)
// and the scale (f29) and offsets (f26, f27, f30, f31) it places a chest by:
// x = f27 + (wx - origin.x) / f29 + f31, y = f26 + (wz - origin.z) / f29 + f30.
// A stair on this floor is laid there over the ground it covers, as a piece of the floor
// itself: in the colour the map shader knows stairs by (the sheet's u 16 for those climbing
// left or right, 28 up or down, v 36: the port's own), which it draws as steps. Only in
// places with numbered floors, where the stairs are the way on (Dah, 2026-12-17: not as
// icons, and not in the open).

void stairsInPass(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t sp = getRegU32(ctx, 29) & 0x1FFFFFFFu;
    if (sp + 0x7D0u > PS2_RAM_SIZE || g_floor.load(std::memory_order_relaxed) == 0 ||
        !g_relief.load(std::memory_order_relaxed))
        return;
    float origin[3], low = 0.0f, high = 0.0f;
    std::memcpy(origin, rdram + sp + 0x670u, sizeof(origin));
    std::memcpy(&high, rdram + sp + 0x7BCu, sizeof(high));
    std::memcpy(&low, rdram + sp + 0x7C0u, sizeof(low));
    const float scale = ctx->f[29];
    if (!(scale > 0.0f) || !std::isfinite(scale))
        return;
    std::vector<Stair> &known = g_stairsKnown[g_entryKey];
    if (g_active && g_stairsPlace == g_place)
    {
        for (const Stair &st : g_stairs)
        {
            if (st.high > low && st.low <= high && onTheMap(0.5f * (st.x0 + st.x1), 0.5f * (st.z0 + st.z1)) &&
                std::none_of(known.begin(), known.end(), [&](const Stair &k) {
                    return std::fabs(k.x0 - st.x0) < 5.0f && std::fabs(k.z0 - st.z0) < 5.0f && std::fabs(k.low - st.low) < 5.0f;
                }))
                known.push_back(st);
        }
    }
    if (known.empty())
        return;
    const uint32_t minimap = getRegU32(ctx, 20), packet = getRegU32(ctx, 17);
    const uint32_t cornerA = sp + 0x720u, cornerB = sp + 0x6F0u;
    float a[2], b[2];
    std::memcpy(a, rdram + cornerA, sizeof(a));
    std::memcpy(b, rdram + cornerB, sizeof(b));
    const R5900Context saved = *ctx;
    callGame(rdram, ctx, runtime, kSetRGBAQ, {packet, 0x80u, 0x80u, 0x80u, 0x80u});
    for (const Stair &st : known)
    {
        const float offset[2] = {saved.f[27] + saved.f[31], saved.f[26] + saved.f[30]};
        // Whole pixels: an edge blended with the map behind it is a colour the shader misreads.
        const float from[2] = {std::round(offset[0] + (st.x0 - origin[0]) / scale), std::round(offset[1] + (st.z0 - origin[2]) / scale)};
        const float to[2] = {std::round(offset[0] + (st.x1 - origin[0]) / scale), std::round(offset[1] + (st.z1 - origin[2]) / scale)};
        if (!std::isfinite(to[0] + to[1]) || std::fabs(from[0]) > 2000.0f || std::fabs(from[1]) > 2000.0f)
            continue;
        std::memcpy(rdram + cornerA, from, sizeof(from));
        std::memcpy(rdram + cornerB, to, sizeof(to));
        callGame(rdram, ctx, runtime, kEmitSprite, {minimap, packet, cornerA, cornerB, 0u, 0u, st.alongX ? 18u : 30u, 38u},
                 {8u, 8u});
    }
    *ctx = saved;
    std::memcpy(rdram + cornerA, a, sizeof(a));
    std::memcpy(rdram + cornerB, b, sizeof(b));
}

void placeNameId(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t block = getRegU32(ctx, 4);
    const uint32_t ra = getRegU32(ctx, 31);
    g_placeNameId(rdram, ctx, runtime);
    if (ra != kPlaceNameFromLocation)
    {
        return;
    }
    {
        // The call's result (v0) is the place's id: kept across the research dump.
        const __m128i v0 = ctx->r[2];
        loadStairs(rdram, ctx, runtime, block);
        ctx->r[2] = v0;
    }
    const uint32_t tableAt = (getRegU32(ctx, 28) + static_cast<uint32_t>(kMsgTableFromGp)) & 0x1FFFFFFFu;
    uint32_t table = 0u;
    if (tableAt + 4u < PS2_RAM_SIZE)
    {
        std::memcpy(&table, rdram + tableAt, sizeof(table));
    }
    if (table != 0u && table != g_scannedTable)
    {
        g_scannedTable = table;
        scanPlaceNames(rdram, table);
    }
    else if (table == 0u)
    {
        g_scannedTable = 0u;
    }
    const int32_t id = static_cast<int32_t>(getRegU32(ctx, 2));
    g_place = id;
    int floor = 0;
    {
        std::lock_guard<std::mutex> lock(g_floorsMutex);
        if (const auto found = g_floors.find(id); found != g_floors.end())
        {
            floor = found->second;
        }
    }
    if (floor != g_floor.load(std::memory_order_relaxed) && std::getenv("RG_MAP_FLOOR_LOG"))
    {
        std::fprintf(stderr, "[minimap] place %d: floor %d\n", id, floor);
    }
    g_floor.store(floor, std::memory_order_relaxed);
}

// Research only (Dah, 12-14): Dorban sits on the game's own list in Salgin, yet the room was
// empty. These log every time the game switches a person off or on, so we can learn how it
// says "not here now" before our maps act on it. Nothing here changes what the game does or
// what our maps draw: each hook calls the game's own function first and only writes a line.
constexpr uint32_t kNpcObjDeactivateById = 0x002FB680u;
constexpr uint32_t kNpcObjActivateById = 0x002FB6C0u;
constexpr uint32_t kEvCmdNpcObjDeactivate = 0x00260510u;
constexpr uint32_t kEvCmdNpcObjActivate = 0x00260550u;
constexpr size_t kNpcObjLogMax = 300u;
PS2Runtime::RecompiledFunction g_npcObjDeactivateById = nullptr;
PS2Runtime::RecompiledFunction g_npcObjActivateById = nullptr;
PS2Runtime::RecompiledFunction g_evCmdNpcObjDeactivate = nullptr;
PS2Runtime::RecompiledFunction g_evCmdNpcObjActivate = nullptr;
std::vector<std::array<uint32_t, 4>> g_npcObjSeen; // the game thread's: what, a0, a1, area

void noteNpcObj(const uint8_t *rdram, const R5900Context *ctx, uint32_t what, const char *name)
{
    const uint32_t a0 = getRegU32(ctx, 4), a1 = getRegU32(ctx, 5), a2 = getRegU32(ctx, 6);
    const uint32_t ra = getRegU32(ctx, 31);
    const int32_t area = partyArea(rdram);
    const std::array<uint32_t, 4> key{what, a0, a1, static_cast<uint32_t>(area)};
    if (g_npcObjSeen.size() >= kNpcObjLogMax ||
        std::find(g_npcObjSeen.begin(), g_npcObjSeen.end(), key) != g_npcObjSeen.end())
    {
        return;
    }
    g_npcObjSeen.push_back(key);
    std::fprintf(stderr, "[npcobj] %s a0=%d (0x%X) a1=%d (0x%X) a2=0x%X from 0x%08X, party in area %d\n", name,
                 static_cast<int32_t>(a0), a0, static_cast<int32_t>(a1), a1, a2, ra, area);
    if (g_npcObjSeen.size() == kNpcObjLogMax)
    {
        std::fprintf(stderr, "[npcobj] %zu lines written, no more this run\n", kNpcObjLogMax);
    }
}

void npcObjDeactivateById(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    noteNpcObj(rdram, ctx, 0u, "off by id");
    g_npcObjDeactivateById(rdram, ctx, runtime);
}

void npcObjActivateById(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    noteNpcObj(rdram, ctx, 1u, "on by id");
    g_npcObjActivateById(rdram, ctx, runtime);
}

void evCmdNpcObjDeactivate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    noteNpcObj(rdram, ctx, 2u, "script off");
    g_evCmdNpcObjDeactivate(rdram, ctx, runtime);
}

void evCmdNpcObjActivate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    noteNpcObj(rdram, ctx, 3u, "script on");
    g_evCmdNpcObjActivate(rdram, ctx, runtime);
}



void install(PS2Runtime &runtime)
{
    loadFloorCache();
    if (const char *value = std::getenv("RG_REVEAL_MAPS"))
    {
        g_reveal.store(*value != '0', std::memory_order_relaxed);
    }
    if (const char *value = std::getenv("RG_MAP_RELIEF"))
    {
        g_relief.store(*value != '0', std::memory_order_relaxed);
    }
    if (const char *value = std::getenv("RG_MODERN_MINIMAP"))
    {
        g_enabled.store(*value != '0', std::memory_order_relaxed);
    }
    const bool complete = rg::timing::hookFunction(runtime, kDrawEntry, &drawEntry, g_drawEntry) &&
                          rg::timing::hookFunction(runtime, kSetRGBAQ, &setRGBAQ, g_setRGBAQ) &&
                          rg::timing::hookFunction(runtime, kSetTexFilter, &setTexFilter, g_setTexFilter) &&
                          rg::timing::hookFunction(runtime, kIterNext, &iterNext, g_iterNext) &&
                          rg::timing::hookFunction(runtime, kFindBlockId, &findBlockId, g_findBlockId) &&
                          rg::timing::hookFunction(runtime, kNpcInfoGet, &npcInfoGet, g_npcInfoGet) &&
                          rg::timing::hookFunction(runtime, kEvFlagSet, &evFlagSet, g_evFlagSet) &&
                          rg::timing::hookFunction(runtime, kStateFlagTest, &stateFlagTest, g_stateFlagTest) &&
                          rg::timing::hookFunction(runtime, kSetWinSize, &setWinSize, g_setWinSize) &&
                          rg::timing::hookFunction(runtime, kGetScaledXZ, &getScaledXZ, g_getScaledXZ) &&
                          rg::timing::hookFunction(runtime, kSlotUpdate, &slotUpdate, g_slotUpdate) &&
                          rg::timing::hookFunction(runtime, kSetColor, &setColor, g_setColor) &&
                          rg::timing::hookFunction(runtime, kMesWinBg, &mesWinBg, g_mesWinBg) &&
                          rg::timing::hookFunction(runtime, kMesWinCalcPos, &mesWinCalcPos, g_mesWinCalcPos) &&
                          rg::timing::hookFunction(runtime, kSetAnchor, &setAnchor, g_setAnchor) &&
                          rg::timing::hookFunction(runtime, kSetXYZf, &setXYZf, g_setXYZf) &&
                          rg::timing::hookFunction(runtime, kEmitQuadTris, &emitQuadTris, g_emitQuadTris) &&
                          rg::timing::hookFunction(runtime, kEmitSprite, &emitSprite, g_emitSprite) &&
                          rg::timing::hookFunction(runtime, kIsCellExplored, &isCellExplored, g_isCellExplored) &&
                          rg::timing::hookFunction(runtime, kBlockCheck, &blockCheck, g_blockCheck) &&
                          rg::timing::hookFunction(runtime, kPlaceNameId, &placeNameId, g_placeNameId);
    if (!complete)
    {
        std::fprintf(stderr, "[rg] modern minimap: some hooks are missing, see above\n");
    }
    // Kept out of `complete`: they only log, so the maps work without them.
    const bool npcObjWatched =
        rg::timing::hookFunction(runtime, kNpcObjDeactivateById, &npcObjDeactivateById, g_npcObjDeactivateById) &&
        rg::timing::hookFunction(runtime, kNpcObjActivateById, &npcObjActivateById, g_npcObjActivateById) &&
        rg::timing::hookFunction(runtime, kEvCmdNpcObjDeactivate, &evCmdNpcObjDeactivate, g_evCmdNpcObjDeactivate) &&
        rg::timing::hookFunction(runtime, kEvCmdNpcObjActivate, &evCmdNpcObjActivate, g_evCmdNpcObjActivate);
    std::fprintf(stderr, "[npcobj] people switched off or on by the game: %s\n",
                 npcObjWatched ? "watched" : "not watched (a hook is missing, see above)");
    std::fprintf(stderr,
                 "[orbs] rewards known for %zu orbs (off our maps once owned); for the others, learning which flag "
                 "means an orb taken: %s; %s\n",
                 std::size(logic::kOrbRewards),
                 g_evFlagSet != nullptr ? "scripts and pauses watched" : "pauses watched only (no script hook)",
                 g_stateFlagTest != nullptr ? "talks watched for a reward had before" : "talks not watched (no flag check hook)");
}

int floorOf(float height, float leaderHeight, bool &known)
{
    const float low = g_floorLow.load(std::memory_order_relaxed), high = g_floorHigh.load(std::memory_order_relaxed);
    // A range that doesn't hold the leader is another pass's (one was -1200..2000 with the
    // leader at 6962): no answer then.
    known = secondsNow() - g_floorSeen.load(std::memory_order_relaxed) < 0.5 && low < leaderHeight && leaderHeight <= high;
    if (!known)
    {
        return 0;
    }
    return height > high ? 1 : height < low ? -1 : 0;
}

void floorRange(float &low, float &high)
{
    low = g_floorLow.load(std::memory_order_relaxed);
    high = g_floorHigh.load(std::memory_order_relaxed);
}

int objectiveFloor(bool *known)
{
    const bool fresh = secondsNow() - g_objectiveSeen.load(std::memory_order_relaxed) <= 0.5;
    if (known)
    {
        *known = fresh;
    }
    if (!fresh)
    {
        return 0;
    }
    return g_objectiveFloor.load(std::memory_order_relaxed);
}

void setReveal(bool on)
{
    g_reveal.store(on, std::memory_order_relaxed);
}

int currentFloor()
{
    return g_floor.load(std::memory_order_relaxed);
}

void badgeSpot(float &x, float &y, float &radius)
{
    // The corner map's window in the picture (kSourceX, kSourceY, kWindow): the badge at
    // its lower right, inside its edge.
    const float grow = g_window / float(kWindow);
    radius = 21.0f * grow;
    x = float(kSourceX) + g_window - radius - 7.0f * grow;
    y = float(kSourceY) + g_window - radius - 7.0f * grow;
}

void setRelief(bool on)
{
    g_relief.store(on, std::memory_order_relaxed);
}

bool relief()
{
    return g_relief.load(std::memory_order_relaxed);
}

void gameSaved(int folder)
{
    marksForSession();
    saveMarks(folder);
}

void gameLoaded(int folder)
{
    g_sessionWatch.loaded();
    loadMarks(folder);
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::squareminimap
