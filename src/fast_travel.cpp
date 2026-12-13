#include "fast_travel.h"

#include <smmintrin.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <utility>
#include <vector>

#include "bounty_places.h"
#include "fast_travel_logic.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "runtime/ps2_memory.h"
#include "scene_timing.h"

namespace rg::fasttravel
{
namespace
{

// PadIsTriggered(pad, mask) and the calls of FieldExploreModeUpdate's
// phases around the full map.
constexpr uint32_t kPadIsTriggered = 0x001839F0u;
constexpr uint32_t kFullMapCloseReturn = 0x00283DE4u; // the jal at 0x283DDC: Select closes the map
constexpr uint32_t kFieldSelectReturn = 0x0028377Cu;  // the jal at 0x283774: Select opens it

// Guest functions called from the host (they only read, or queue, as the
// game's own code does at these points).
constexpr uint32_t kGetGameData = 0x001FEDE0u;
constexpr uint32_t kGetMapMgr = 0x00201A90u;
// The minimap manager's three slots (MinimapMgrSetWinSize), each one's crossfade step.
constexpr uint32_t kGetMinimapMgr = 0x00201A70u;
constexpr uint32_t kMinimapSlots = 3u;
constexpr uint32_t kMinimapSlotSize = 0x1B0u;
constexpr uint32_t kCrossfadeStep = 0xE8u;
constexpr uint32_t kGetCurrentScene = 0x001F5BE0u;
constexpr uint32_t kFuncPointGetPos = 0x0025AE60u;
constexpr uint32_t kFuncPointGetActiveId = 0x00201A00u;
constexpr uint32_t kGetActionMgr = 0x001FDB50u;
constexpr uint32_t kActionMgrFindById = 0x00233B50u;
constexpr uint32_t kCharaGetPos = 0x002388A0u;
constexpr uint32_t kScreenFadeIn = 0x001CF740u;
constexpr uint32_t kMapSlotsFindBlockById = 0x001E49B0u;
constexpr uint32_t kGroupViewCtor = 0x00425440u;
constexpr uint32_t kGroupGetRecordById = 0x00425590u;
// The active transporter's id (FuncPointGetActiveId reads it), -1 when none.
constexpr uint32_t kActiveFuncPoint = 0x00481B2Cu;
constexpr uint32_t kViewIterBegin = 0x00370170u;
constexpr uint32_t kViewIterNext = 0x00370040u;
constexpr uint32_t kGameReqQueuePushWarp = 0x001F5AF0u;
constexpr uint32_t kGameReqQueuePushBack = 0x001F5B50u;

// Pad 1: its buttons held this frame at +4 and last frame's at +0x5C, off
// when +0x24C is not zero (PadIsTriggered).
constexpr uint32_t kPad1 = 0x004B2570u;
constexpr uint32_t kButtonCross = 0x0040u;
constexpr uint32_t kButtonUp = 0x1000u;
constexpr uint32_t kButtonRight = 0x2000u;
constexpr uint32_t kButtonDown = 0x4000u;
constexpr uint32_t kButtonLeft = 0x8000u;

// The full map's view is the leader's position plus an offset in the map
// manager (MapMgrMinimapUpdate, 0x1E2860: x at +0x22A0, z at +0x22A8), which
// the left stick moves.
constexpr uint32_t kMapOffsetX = 0x22A0u;
constexpr uint32_t kMapOffsetZ = 0x22A8u;

// The warp record the transporter menu fills, and the float it adds to the
// destination's angle (gp-0x7F74).
constexpr uint32_t kWarpRecord = 0x004D7E00u;
constexpr uint32_t kAngleBase = 0x0047D1FCu;

// A transporter record (the game's data, read in place): id at +0, its
// block at +0x18, its position and angle at +0x20..+0x2C, bit 0 of the
// word at +0x40 once activated.
constexpr uint32_t kRecId = 0x00;
constexpr uint32_t kRecBlock = 0x18;
constexpr uint32_t kRecPos = 0x20;
constexpr uint32_t kRecAngle = 0x2C;
constexpr uint32_t kRecState = 0x40;
// The record's transporter group (TranspRowGetGroupIdMaybe, 0x426560), its name at +4.
constexpr uint32_t kRecGroup = 0x10;
constexpr uint32_t kGroupName = 0x4;
// The party's location row (PartyGetLocationGroupIdMaybe reads it): its area id at +0.
constexpr uint32_t kPartyLocation = 0x24;
// The map manager's four loaded map areas (MapSlotsFindBlockById) and a block's area.
constexpr uint32_t kMapAreaFindBlockById = 0x001DC760u;
constexpr uint32_t kMapSlotsAt = 0x1928u;
constexpr uint32_t kMapSlotSize = 0x1CCu;
constexpr uint32_t kMapSlots = 4u;
constexpr uint32_t kBlockLocationId = 0x6Cu;

constexpr uint32_t kScratchSize = 0x100u;
constexpr uint32_t kIterOffset = 0x80u;
constexpr size_t kMaxPoints = 64;

PS2Runtime::RecompiledFunction g_padIsTriggered = nullptr;
PS2Runtime::RecompiledFunction g_funcPointGetPos = nullptr;
PS2Runtime *g_runtime = nullptr;
std::atomic<bool> g_enabled{false};

struct Point
{
    uint32_t record = 0;
    int32_t id = 0;
    int32_t block = 0;
    std::string name;
};
// Built when the full map opens; empty while it is closed.
std::vector<Point> g_points;
bool g_open = false;
// The full map was opened while standing on a transporter: the picker is shown.
bool g_onTransporter = false;
int g_selected = -1; // -1: none chosen
// The area's name (its transporter group's), shown over the choices.
std::string g_area;
std::string g_bountyLine;
std::vector<rg::bountyplaces::Spot> g_spots;
std::chrono::steady_clock::time_point g_spotsFound;
uint32_t g_spotsPlace = 0u; // the place they were found in (bounty_places.h's place())
int32_t g_spotsArea = -1;   // and its area (the party's location row, +0), -1 none
// The map shown for the chosen transporter: MapMgrMinimapUpdate (a1 the block the
// party is in) picks the map's page by the block's name and the leader's height
// (MinimapSelectEntryByName, from the leader's place it takes with CharaGetPos,
// returning to 0x1E294C), and centres the view there. While a transporter is
// chosen it is given the transporter's block and a place gliding from the leader's
// to the transporter's: the map turns to that floor (with its own crossfade) and
// shows what is around it.
constexpr uint32_t kMapMgrMinimapUpdate = 0x001E2860u;
constexpr uint32_t kMinimapLeaderPosReturn = 0x001E294Cu;
PS2Runtime::RecompiledFunction g_minimapUpdate = nullptr;
PS2Runtime::RecompiledFunction g_charaGetPos = nullptr;
bool g_viewActive = false;
int32_t g_viewBlock = 0;
float g_view[3] = {};
float g_viewTo[3] = {};
std::chrono::steady_clock::time_point g_glideFrame;
uint32_t g_scratch = 0;
// A warp has been queued: the field's first frame after the warp ends (the
// field's Select test is not asked while the warp's modes run) gets the
// fade in the Teleport page's phase 0x12D asks for, which the warp's own
// modes do not.
bool g_arrivalPending = false;
// The departure script (0x320) puts the light at the active transporter's
// position (FuncPointGetPos): for the next call, the leader's own.
bool g_departOverride = false;
std::chrono::steady_clock::time_point g_lastFieldFrame;

std::mutex g_listMutex;
List g_list;

uint32_t read32(const uint8_t *rdram, uint32_t address)
{
    uint32_t value = 0;
    if (const uint8_t *p = getConstMemPtr(rdram, address))
    {
        std::memcpy(&value, p, sizeof(value));
    }
    return value;
}

int32_t read16s(const uint8_t *rdram, uint32_t address)
{
    int16_t value = 0;
    if (const uint8_t *p = getConstMemPtr(rdram, address))
    {
        std::memcpy(&value, p, sizeof(value));
    }
    return value;
}

float readFloat(const uint8_t *rdram, uint32_t address)
{
    float value = 0.0f;
    if (const uint8_t *p = getConstMemPtr(rdram, address))
    {
        std::memcpy(&value, p, sizeof(value));
    }
    return value;
}

void write16(uint8_t *rdram, uint32_t address, int16_t value)
{
    if (uint8_t *p = getMemPtr(rdram, address))
    {
        std::memcpy(p, &value, sizeof(value));
    }
}

void write32(uint8_t *rdram, uint32_t address, uint32_t value)
{
    if (uint8_t *p = getMemPtr(rdram, address))
    {
        std::memcpy(p, &value, sizeof(value));
    }
}

void writeFloat(uint8_t *rdram, uint32_t address, float value)
{
    if (uint8_t *p = getMemPtr(rdram, address))
    {
        std::memcpy(p, &value, sizeof(value));
    }
}

// Calls a guest function from the host with the caller's registers (its
// stack included), as text_language.cpp does, to its end. Arguments are signed words.
uint32_t callGuest(uint8_t *rdram, const R5900Context *caller, uint32_t address, int32_t a0 = 0, int32_t a1 = 0,
                   int32_t a2 = 0, int32_t a3 = 0)
{
    PS2Runtime::RecompiledFunction fn = g_runtime ? g_runtime->lookupFunction(address) : nullptr;
    if (!fn)
    {
        return 0;
    }
    R5900Context local = *caller;
    local.r[4] = _mm_set_epi64x(0, static_cast<int64_t>(a0));
    local.r[5] = _mm_set_epi64x(0, static_cast<int64_t>(a1));
    local.r[6] = _mm_set_epi64x(0, static_cast<int64_t>(a2));
    local.r[7] = _mm_set_epi64x(0, static_cast<int64_t>(a3));
    // Through the dispatcher: the game's indirect jumps (a virtual call that
    // tail-jumps) only complete there.
    if (!rg::hooks::runToEnd(fn, address, rdram, local, g_runtime))
    {
        return 0;
    }
    return getRegU32(&local, 2);
}


// A name in the game's data, as the game writes it (ASCII, the European text's
// accents as tags, which its font draws); empty when it reads as nothing.
std::string readName(const uint8_t *rdram, uint32_t pointer)
{
    std::string raw;
    if (pointer >= 0x00100000u && pointer < 0x02000000u)
    {
        for (uint32_t i = 0; i < 48; ++i)
        {
            const uint8_t *p = getConstMemPtr(rdram, pointer + i);
            if (!p || *p == 0u)
            {
                break;
            }
            if (*p < 0x20u || *p > 0x7Eu)
            {
                raw.clear();
                break;
            }
            raw.push_back(static_cast<char>(*p));
        }
    }
    return raw;
}

// The name a transporter's record points at (+8); "Transporter N" when it reads as nothing.
std::string recordName(const uint8_t *rdram, uint32_t record, int32_t id)
{
    const std::string name = readName(rdram, read32(rdram, record + 8u));
    return name.empty() ? "Transporter " + std::to_string(id) : name;
}

// What the menu draws: copied under the lock whenever the choice changes.
void publish(bool open)
{
    std::lock_guard<std::mutex> lock(g_listMutex);
    g_list.open = open;
    g_list.selected = g_selected;
    g_list.area = open ? g_area : std::string();
    g_list.names.clear();
    g_list.mapOpen = g_open;
    g_list.bounties = g_open ? g_bountyLine : std::string();
    if (open)
    {
        for (const Point &point : g_points)
            g_list.names.push_back(point.name);
    }
}

// The area a map block belongs to: the block found among the map's loaded areas
// (MapSlotsFindBlockById's four slots, MapAreaFindBlockById), its location id at
// +0x6C (MapBlockGetLocationId). These are the game's coarse areas, the ones
// PartySetLocationMaybe gives the party (Zerard: 410 Central Plaza, 430 Galaxy
// Corporation, 440 the Prison and its west side, 450 the Factory, 460 and 470 the
// Gladius Towers, every floor of a tower in one). -1 when not loaded.
int32_t blockArea(uint8_t *rdram, const R5900Context *caller, uint32_t mapMgr, int32_t block)
{
    for (uint32_t slot = 0; slot < kMapSlots && mapMgr; ++slot)
    {
        if (const uint32_t found = callGuest(rdram, caller, kMapAreaFindBlockById,
                                             static_cast<int32_t>(mapMgr + kMapSlotsAt + kMapSlotSize * slot), block))
        {
            return read16s(rdram, found + kBlockLocationId);
        }
    }
    return -1;
}

// The transporters the Teleport page lists (its own view over the group of
// records, TransWarpListBuild, 0x51B120), activated, and in the area the party
// is in: the party's location row (party +0x24) has the area's id at +0.
bool g_quietBuild = false;
void buildPoints(uint8_t *rdram, const R5900Context *caller)
{
    g_points.clear();
    g_area.clear();
    g_selected = -1; // none: the map stays on the leader until the d-pad chooses
    if (!g_scratch)
    {
        g_scratch = g_runtime->guestMalloc(kScratchSize, 16u);
    }
    if (!g_scratch)
    {
        std::fprintf(stderr, "[fast-travel] no scratch memory\n");
        return;
    }
    std::memset(getMemPtr(rdram, g_scratch), 0, kScratchSize);
    const uint32_t gameData = callGuest(rdram, caller, kGetGameData);
    const uint32_t mapMgr = callGuest(rdram, caller, kGetMapMgr);
    if (!gameData || !mapMgr)
    {
        return;
    }
    const uint32_t here = read32(rdram, gameData + 0x18u);
    const int32_t planet = read16s(rdram, here + 4u);
    const uint32_t location = read32(rdram, here + kPartyLocation);
    const int32_t partyArea = location ? read16s(rdram, location) : -1;
    const uint32_t group = read32(rdram, read32(rdram, gameData + 8u) + 0x74u);
    const uint32_t view = g_scratch;
    const uint32_t iter = g_scratch + kIterOffset;
    callGuest(rdram, caller, kGroupViewCtor, static_cast<int32_t>(view), static_cast<int32_t>(gameData), planet, 1);
    callGuest(rdram, caller, kViewIterBegin, static_cast<int32_t>(iter), static_cast<int32_t>(view));
    // The area's name: the transporter group most of the listed ones are in.
    std::vector<std::pair<uint32_t, int>> groups;
    for (int guard = 0; guard < 4096; ++guard)
    {
        uint32_t record = callGuest(rdram, caller, kViewIterNext, static_cast<int32_t>(iter));
        if (!record)
        {
            break;
        }
        // The iterator may give the record's key: the record is the group's entry for it.
        if (record < 0x00100000u)
        {
            record = callGuest(rdram, caller, kGroupGetRecordById, static_cast<int32_t>(group),
                               static_cast<int32_t>(record));
            if (!record)
            {
                continue;
            }
        }
        if ((read32(rdram, record + kRecState) & 1u) == 0u || g_points.size() >= kMaxPoints)
        {
            continue;
        }
        Point p;
        p.record = record;
        p.id = read16s(rdram, record + kRecId);
        p.block = read16s(rdram, record + kRecBlock);
        if (partyArea < 0 || blockArea(rdram, caller, mapMgr, p.block) != partyArea)
        {
            continue;
        }
        p.name = recordName(rdram, record, p.id);
        g_points.push_back(p);
        const uint32_t row = read32(rdram, record + kRecGroup);
        auto counted = std::find_if(groups.begin(), groups.end(), [&](const auto &g) { return g.first == row; });
        if (counted == groups.end())
        {
            groups.emplace_back(row, 1);
        }
        else
        {
            ++counted->second;
        }
    }
    if (!groups.empty())
    {
        const auto most = std::max_element(groups.begin(), groups.end(),
                                           [](const auto &a, const auto &b) { return a.second < b.second; });
        g_area = readName(rdram, read32(rdram, most->first + kGroupName));
    }
    if (!g_quietBuild)
        std::fprintf(stderr, "[fast-travel] area %d (%s): %zu transporters\n", partyArea, g_area.c_str(), g_points.size());
}

// Turns the map to the chosen transporter: its block, and the view gliding there
// (from the leader the first time).
void centerMap(uint8_t *rdram, const R5900Context *caller, const Point &p)
{
    const uint32_t gameData = callGuest(rdram, caller, kGetGameData);
    const uint32_t mapMgr = callGuest(rdram, caller, kGetMapMgr);
    if (!gameData || !mapMgr || !g_scratch)
    {
        return;
    }
    if (!g_viewActive)
    {
        const uint32_t actionMgr = callGuest(rdram, caller, kGetActionMgr);
        const uint32_t leaderId = static_cast<uint32_t>(read16s(rdram, read32(rdram, gameData + 0x18u) + 0x18Eu));
        const uint32_t leader = callGuest(rdram, caller, kActionMgrFindById, static_cast<int32_t>(actionMgr),
                                          static_cast<int32_t>(leaderId));
        if (!leader)
        {
            return;
        }
        const uint32_t vec = g_scratch + 0xE0u;
        callGuest(rdram, caller, kCharaGetPos, static_cast<int32_t>(leader), static_cast<int32_t>(vec));
        for (uint32_t i = 0; i < 3; ++i)
        {
            g_view[i] = readFloat(rdram, vec + 4u * i);
        }
    }
    for (uint32_t i = 0; i < 3; ++i)
    {
        g_viewTo[i] = readFloat(rdram, p.record + kRecPos + 4u * i);
    }
    // The height at once: the page is the transporter's floor from the first frame.
    g_view[1] = g_viewTo[1];
    g_viewBlock = p.block;
    g_viewActive = true;
    g_glideFrame = std::chrono::steady_clock::now();
    // The stick's own offset dropped: the view is on the transporter.
    writeFloat(rdram, mapMgr + kMapOffsetX, 0.0f);
    writeFloat(rdram, mapMgr + kMapOffsetZ, 0.0f);
}

// Puts the full map's view back on the leader (no offset).
void centerOnLeader(uint8_t *rdram, const R5900Context *caller)
{
    g_viewActive = false;
    const uint32_t mapMgr = callGuest(rdram, caller, kGetMapMgr);
    if (!mapMgr)
    {
        return;
    }
    writeFloat(rdram, mapMgr + kMapOffsetX, 0.0f);
    writeFloat(rdram, mapMgr + kMapOffsetZ, 0.0f);
}

void minimapUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_open && g_viewActive)
    {
        // Most of the way in about a fifth of a second.
        const auto now = std::chrono::steady_clock::now();
        const float seconds = std::min(std::chrono::duration<float>(now - g_glideFrame).count(), 0.1f);
        g_glideFrame = now;
        const float share = 1.0f - std::exp(-seconds * 14.0f);
        g_view[0] += (g_viewTo[0] - g_view[0]) * share;
        g_view[2] += (g_viewTo[2] - g_view[2]) * share;
        ctx->r[5] = _mm_set_epi64x(0, static_cast<int64_t>(g_viewBlock));
        // No offset: the game keeps, as the stick's offset, what its scroll was clamped
        // by, and it clamps to the page shown before it turns to the new floor's (in the
        // same update), so a transporter near that page's edge stayed off the middle.
        const uint32_t mapMgr = getRegU32(ctx, 4);
        writeFloat(rdram, mapMgr + kMapOffsetX, 0.0f);
        writeFloat(rdram, mapMgr + kMapOffsetZ, 0.0f);
    }
    g_minimapUpdate(rdram, ctx, runtime);
    if (g_open && g_viewActive)
    {
        // A new floor's page at once: the game crossfades the pages (each slot's step at
        // +0xE8, MinimapCrossfadeUpdate), and every icon faded out and back with them.
        if (const uint32_t mgr = callGuest(rdram, ctx, kGetMinimapMgr))
        {
            for (uint32_t slot = 0; slot < kMinimapSlots; ++slot)
            {
                const uint32_t step = mgr + slot * kMinimapSlotSize + kCrossfadeStep;
                const float f = readFloat(rdram, step);
                if (f != 0.0f && std::fabs(f) < 1.0f)
                {
                    writeFloat(rdram, step, f > 0.0f ? 1.0f : -1.0f);
                }
            }
        }
    }
}

void charaGetPos(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    const uint32_t out = getRegU32(ctx, 5);
    g_charaGetPos(rdram, ctx, runtime);
    if (ra == kMinimapLeaderPosReturn && g_open && g_viewActive)
    {
        for (uint32_t i = 0; i < 3; ++i)
        {
            writeFloat(rdram, out + 4u * i, g_view[i]);
        }
    }
}

// The warp record the transporter menu fills for a Teleport choice
// (TransporterMenuModeUpdate 0x27CEBC to 0x27D040), then the requests of
// its phase 0x12C (0x27D054 to 0x27D098).
void travel(uint8_t *rdram, const R5900Context *caller, const Point &p)
{
    const uint32_t gameData = callGuest(rdram, caller, kGetGameData);
    if (!gameData)
    {
        return;
    }
    const uint32_t here = read32(rdram, gameData + 0x18u);
    const uint32_t mapMgr = callGuest(rdram, caller, kGetMapMgr);
    callGuest(rdram, caller, kMapSlotsFindBlockById, static_cast<int32_t>(mapMgr), p.block, 0);

    std::memset(getMemPtr(rdram, kWarpRecord), 0, 0x44);
    getMemPtr(rdram, kWarpRecord)[0] = 1;
    write16(rdram, kWarpRecord + 0x02, static_cast<int16_t>(read16s(rdram, here + 4u)));
    write16(rdram, kWarpRecord + 0x04, static_cast<int16_t>(read16s(rdram, here + 6u)));
    write16(rdram, kWarpRecord + 0x06, static_cast<int16_t>(p.block));
    write16(rdram, kWarpRecord + 0x08, static_cast<int16_t>(read16s(rdram, here + 0xCu)));
    write16(rdram, kWarpRecord + 0x0A, static_cast<int16_t>(read32(rdram, here + 0x10u)));
    writeFloat(rdram, kWarpRecord + 0x0C, readFloat(rdram, p.record + kRecPos));
    writeFloat(rdram, kWarpRecord + 0x10, readFloat(rdram, p.record + kRecPos + 4u));
    writeFloat(rdram, kWarpRecord + 0x14, readFloat(rdram, p.record + kRecPos + 8u));
    constexpr float kPi = 3.14159265358979f;
    float angle = readFloat(rdram, kAngleBase) + readFloat(rdram, p.record + kRecAngle);
    while (angle > kPi)
    {
        angle -= 2.0f * kPi;
    }
    while (angle < -kPi)
    {
        angle += 2.0f * kPi;
    }
    writeFloat(rdram, kWarpRecord + 0x18, angle);
    writeFloat(rdram, kWarpRecord + 0x1C, 28.0f);
    writeFloat(rdram, kWarpRecord + 0x20, -28.0f);
    writeFloat(rdram, kWarpRecord + 0x24, -28.0f);
    writeFloat(rdram, kWarpRecord + 0x28, -28.0f);

    const int32_t site = read16s(rdram, here + 0xAu);
    callGuest(rdram, caller, kGameReqQueuePushWarp, site, 0x320, 0, -1);
    callGuest(rdram, caller, kGameReqQueuePushBack, 5, -1);
    callGuest(rdram, caller, kGameReqQueuePushWarp, site, 0x321, 0, -1);
    publish(false);
    g_arrivalPending = true;
    g_departOverride = true;
    g_lastFieldFrame = std::chrono::steady_clock::now();
    std::fprintf(stderr, "[fast-travel] warp to transporter %d (block %d)\n", p.id, p.block);
}

// The quarries still to be hunted: looked up as the field comes back (from a battle, a
// menu, an event, the full map) and as another place loads, the only times they change, and
// every ten seconds besides (about a millisecond).
void findBounties(uint8_t *rdram, const R5900Context *ctx)
{
    const auto started = std::chrono::steady_clock::now();
    g_spots = rg::bountyplaces::spots(rdram, ctx, g_runtime);
    g_spotsFound = started;
    const uint32_t row = read32(rdram, read32(rdram, 0x004B8B30u + 0x18u) + 0x24u);
    g_spotsArea = row != 0u ? read16s(rdram, row) : -1;
    static int logged = 0;
    if (logged++ < 20)
        std::fprintf(stderr, "[bounty] %zu quarries to hunt here, found in %.1f ms\n", g_spots.size(),
                     std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
}

// Once per frame while the full map is open, with the result the game
// would give to "Select pressed?"; returns what to give instead.
bool onFullMapFrame(uint8_t *rdram, R5900Context *ctx, bool selectPressed)
{
    if (!g_open)
    {
        g_open = true;
        // Only on a transporter (Dah, 2026-12-11: not from anywhere while exploring): the
        // one the party stands on is at 0x481B2C, -1 when none. Elsewhere, and with fast
        // travel off, the map is the game's own, with the quarries' line under it.
        g_onTransporter = logic::pickerOpens(g_enabled.load(std::memory_order_relaxed),
                                             static_cast<int32_t>(read32(rdram, kActiveFuncPoint)));
        if (!g_onTransporter)
        {
            g_points.clear();
            findBounties(rdram, ctx);
            publish(false);
            return selectPressed;
        }
        buildPoints(rdram, ctx);
        findBounties(rdram, ctx);
        publish(true);
        centerOnLeader(rdram, ctx); // the map opens on the leader, as the game's does
    }
    if (!g_onTransporter)
    {
        return selectPressed;
    }
    const uint32_t held = read32(rdram, kPad1 + 4u);
    const uint32_t before = read32(rdram, kPad1 + 0x5Cu);
    const bool padOff = read32(rdram, kPad1 + 0x24Cu) != 0u;
    const uint32_t pressed = padOff ? 0u : (held & ~before);
    if (g_points.empty())
    {
        return selectPressed;
    }
    const int count = static_cast<int>(g_points.size());
    // The d-pad goes round the area's transporters, right and down forward, left and
    // up back; the first press picks the first (or the last).
    const auto choose = [&](int selected)
    {
        g_selected = selected;
        publish(true);
        centerMap(rdram, ctx, g_points[static_cast<size_t>(g_selected)]);
    };
    if (pressed & (kButtonRight | kButtonDown))
    {
        choose(g_selected + 1 >= count ? 0 : g_selected + 1);
    }
    else if (pressed & (kButtonLeft | kButtonUp))
    {
        choose(g_selected <= 0 ? count - 1 : g_selected - 1);
    }
    else if ((pressed & kButtonCross) && g_selected >= 0)
    {
        travel(rdram, ctx, g_points[static_cast<size_t>(g_selected)]);
        return true; // the game closes the map as it does for Select
    }
    return selectPressed;
}

// EvCmdFuncPointGetPosMaybe reads the position of the active transporter's
// record into the script's variables. For the fast travel's departure the
// record, for that one call, holds the leader's position.
void funcPointGetPos(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_departOverride)
    {
        g_funcPointGetPos(rdram, ctx, runtime);
        return;
    }
    g_departOverride = false;
    uint32_t record = 0;
    uint32_t savedActive = 0xFFFFFFFFu;
    float saved[3] = {};
    const uint32_t gameData = callGuest(rdram, ctx, kGetGameData);
    if (gameData && g_scratch)
    {
        uint32_t activeId = callGuest(rdram, ctx, kFuncPointGetActiveId);
        savedActive = activeId;
        if (activeId == 0xFFFFFFFFu && !g_points.empty())
        {
            // No transporter is active (the player is not on one): any record
            // of the list gives the script a place to read, which is the
            // leader's below.
            activeId = static_cast<uint32_t>(g_points.front().id);
            write32(rdram, kActiveFuncPoint, activeId);
        }
        const uint32_t group = read32(rdram, read32(rdram, gameData + 8u) + 0x74u);
        record = callGuest(rdram, ctx, kGroupGetRecordById, static_cast<int32_t>(group), static_cast<int32_t>(activeId));
        const uint32_t actionMgr = callGuest(rdram, ctx, kGetActionMgr);
        const uint32_t leaderId = static_cast<uint32_t>(read16s(rdram, read32(rdram, gameData + 0x18u) + 0x18Eu));
        const uint32_t leader = callGuest(rdram, ctx, kActionMgrFindById, static_cast<int32_t>(actionMgr),
                                          static_cast<int32_t>(leaderId));
        const uint32_t vec = g_scratch + 0xC0u;
        if (record && leader)
        {
            callGuest(rdram, ctx, kCharaGetPos, static_cast<int32_t>(leader), static_cast<int32_t>(vec));
            for (int i = 0; i < 3; ++i)
            {
                saved[i] = readFloat(rdram, record + kRecPos + 4u * static_cast<uint32_t>(i));
                writeFloat(rdram, record + kRecPos + 4u * static_cast<uint32_t>(i),
                           readFloat(rdram, vec + 4u * static_cast<uint32_t>(i)));
            }
        }
        std::fprintf(stderr, "[fast-travel] departure light: active %u record %08x leader %08x\n", activeId, record,
                     leader);
    }
    g_funcPointGetPos(rdram, ctx, runtime);
    write32(rdram, kActiveFuncPoint, savedActive);
    if (record)
    {
        for (int i = 0; i < 3; ++i)
        {
            writeFloat(rdram, record + kRecPos + 4u * static_cast<uint32_t>(i), saved[i]);
        }
    }
}

// Once a field frame: the circles looked up again when the place changes, the field comes
// back, or ten seconds have passed.
void refreshBounties(uint8_t *rdram, R5900Context *ctx, std::chrono::steady_clock::time_point now)
{
    const uint32_t place = rg::bountyplaces::place(rdram, ctx, g_runtime);
    if (place != g_spotsPlace || now - g_lastFieldFrame > std::chrono::milliseconds(200) ||
        now - g_spotsFound > std::chrono::seconds(10))
    {
        g_spotsPlace = place;
        findBounties(rdram, ctx);
    }
    g_lastFieldFrame = now;
}

void padIsTriggered(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t returnPc = getRegU32(ctx, 31);
    g_padIsTriggered(rdram, ctx, runtime);
    // With fast travel off too: the full map's opening and closing are followed all the same,
    // for the quarries' line under it and the guide kept off it, and the maps' "?" circles
    // are looked up; only the picker is fast travel's (onFullMapFrame).
    if (returnPc == kFieldSelectReturn)
    {
        if (g_open)
        {
            g_open = false; // the field is running: the map is closed
            g_bountyLine.clear();
            publish(false);
        }
        g_viewActive = false;
        const auto now = std::chrono::steady_clock::now();
        if (g_arrivalPending && now - g_lastFieldFrame > std::chrono::milliseconds(300))
        {
            g_arrivalPending = false;
            const uint32_t scene = callGuest(rdram, ctx, kGetCurrentScene);
            callGuest(rdram, ctx, kScreenFadeIn, static_cast<int32_t>(scene), 15);
            std::fprintf(stderr, "[fast-travel] arrived: fade in\n");
        }
        refreshBounties(rdram, ctx, now);
    }
    else if (returnPc == kFullMapCloseReturn && getRegU32(ctx, 4) == kPad1)
    {
        const bool answer = onFullMapFrame(rdram, ctx, getRegU32(ctx, 2) != 0u);
        setReturnS32(ctx, answer ? 1 : 0);
    }
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_runtime = &runtime;
    if (const char *value = std::getenv("RG_FAST_TRAVEL"))
    {
        setEnabled(*value && *value != '0');
    }
    rg::timing::hookFunction(runtime, kFuncPointGetPos, &funcPointGetPos, g_funcPointGetPos);
    if (!rg::timing::hookFunction(runtime, kMapMgrMinimapUpdate, &minimapUpdate, g_minimapUpdate) ||
        !rg::timing::hookFunction(runtime, kCharaGetPos, &charaGetPos, g_charaGetPos))
    {
        std::fprintf(stderr, "[rg] fast travel: the map cannot follow the choice\n");
    }
    if (!rg::timing::hookFunction(runtime, kPadIsTriggered, &padIsTriggered, g_padIsTriggered))
    {
        std::fprintf(stderr, "[rg] fast travel from the map is unavailable\n");
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

bool enabled()
{
    return g_enabled.load(std::memory_order_relaxed);
}

int nearestTransporterBlock(uint8_t *rdram, const R5900Context *ctx, float x, float y, float z, bool &known)
{
    // The area's transporters: the picker's own list while it is open, else one built
    // for the purpose (the Teleport page's map), kept a second.
    static std::vector<Point> cache;
    static std::chrono::steady_clock::time_point built{};
    // g_points outlives the picker (the departure still reads it): another area's list once
    // the map is closed, so only the open picker's is used.
    const std::vector<Point> *list = &g_points;
    if (!pickerOpen() || g_points.empty())
    {
        const auto now = std::chrono::steady_clock::now();
        if (cache.empty() || now - built > std::chrono::seconds(1))
        {
            const int selected = g_selected;
            const std::string area = g_area;
            // The list kept for the departure stays as it is.
            std::vector<Point> kept;
            kept.swap(g_points);
            g_quietBuild = true;
            buildPoints(rdram, ctx);
            g_quietBuild = false;
            cache.swap(g_points);
            g_points.swap(kept);
            g_selected = selected;
            g_area = area;
            built = now;
        }
        list = &cache;
    }
    int best = -1;
    float bestDistance = 0.0f;
    for (const Point &p : *list)
    {
        const float dx = readFloat(rdram, p.record + kRecPos) - x;
        const float dy = readFloat(rdram, p.record + kRecPos + 4u) - y;
        const float dz = readFloat(rdram, p.record + kRecPos + 8u) - z;
        // A floor apart counts for more than the same distance across.
        const float distance = dx * dx + dz * dz + 4.0f * dy * dy;
        if (best < 0 || distance < bestDistance)
        {
            best = p.block;
            bestDistance = distance;
        }
    }
    known = !list->empty();
    return best;
}

void setBountyLine(const std::vector<rg::bountyplaces::Bounty> &shown)
{
    constexpr size_t kLetters = 38;
    const std::string line = g_open ? rg::bountyplaces::line(shown, kLetters) : std::string();
    if (line == g_bountyLine)
        return;
    g_bountyLine = line;
    std::lock_guard<std::mutex> lock(g_listMutex);
    g_list.bounties = line;
}

bool bountyLineShown()
{
    return !g_bountyLine.empty();
}

const std::vector<rg::bountyplaces::Spot> &bountySpots()
{
    return g_spots;
}

int bountyArea()
{
    return g_spotsArea;
}

int viewedBlock()
{
    return g_viewActive ? g_viewBlock : -1;
}

bool pickerOpen()
{
    return g_open && g_onTransporter && g_enabled.load(std::memory_order_relaxed);
}

List list()
{
    std::lock_guard<std::mutex> lock(g_listMutex);
    return g_list;
}

} // namespace rg::fasttravel
