#include "full_map.h"

#include <smmintrin.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

#include "bounty_places.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "runtime/ps2_memory.h"
#include "scene_timing.h"

namespace rg::fullmap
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
constexpr uint32_t kGroupViewCtor = 0x00425440u;
constexpr uint32_t kGroupGetRecordById = 0x00425590u;
constexpr uint32_t kViewIterBegin = 0x00370170u;
constexpr uint32_t kViewIterNext = 0x00370040u;
constexpr uint32_t kPad1 = 0x004B2570u;

// A transporter record (the game's data, read in place): its
// block at +0x18, its position at +0x20, bit 0 of the
// word at +0x40 once activated.
constexpr uint32_t kRecBlock = 0x18;
constexpr uint32_t kRecPos = 0x20;
constexpr uint32_t kRecState = 0x40;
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
PS2Runtime *g_runtime = nullptr;

struct Point
{
    uint32_t record = 0;
    int32_t block = 0;
};
bool g_open = false;
std::string g_bountyLine;
std::vector<rg::bountyplaces::Spot> g_spots;
std::chrono::steady_clock::time_point g_spotsFound;
uint32_t g_spotsPlace = 0u; // the place they were found in (bounty_places.h's place())
int32_t g_spotsArea = -1;   // and its area (the party's location row, +0), -1 none
uint32_t g_scratch = 0;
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


// What is drawn over the map: copied under the lock whenever it changes.
void publish()
{
    std::lock_guard<std::mutex> lock(g_listMutex);
    g_list.mapOpen = g_open;
    g_list.bounties = g_open ? g_bountyLine : std::string();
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
std::vector<Point> findPoints(uint8_t *rdram, const R5900Context *caller)
{
    std::vector<Point> points;
    if (!g_scratch)
    {
        g_scratch = g_runtime->guestMalloc(kScratchSize, 16u);
    }
    if (!g_scratch)
    {
        std::fprintf(stderr, "[full-map] no scratch memory\n");
        return points;
    }
    std::memset(getMemPtr(rdram, g_scratch), 0, kScratchSize);
    const uint32_t gameData = callGuest(rdram, caller, kGetGameData);
    const uint32_t mapMgr = callGuest(rdram, caller, kGetMapMgr);
    if (!gameData || !mapMgr)
    {
        return points;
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
        if ((read32(rdram, record + kRecState) & 1u) == 0u || points.size() >= kMaxPoints)
        {
            continue;
        }
        Point p;
        p.record = record;
        p.block = read16s(rdram, record + kRecBlock);
        if (partyArea < 0 || blockArea(rdram, caller, mapMgr, p.block) != partyArea)
        {
            continue;
        }
        points.push_back(p);
    }
    return points;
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
    if (returnPc == kFieldSelectReturn)
    {
        if (g_open)
        {
            g_open = false; // the field is running: the map is closed
            g_bountyLine.clear();
            publish();
        }
        refreshBounties(rdram, ctx, std::chrono::steady_clock::now());
    }
    else if (returnPc == kFullMapCloseReturn && getRegU32(ctx, 4) == kPad1 && !g_open)
    {
        g_open = true;
        findBounties(rdram, ctx);
        publish();
    }
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_runtime = &runtime;
    if (!rg::timing::hookFunction(runtime, kPadIsTriggered, &padIsTriggered, g_padIsTriggered))
    {
        std::fprintf(stderr, "[rg] the full map's quarry line is unavailable\n");
    }
}

int nearestTransporterBlock(uint8_t *rdram, const R5900Context *ctx, float x, float y, float z, bool &known)
{
    // The area's transporters, kept a second.
    static std::vector<Point> points;
    static std::chrono::steady_clock::time_point built{};
    const auto now = std::chrono::steady_clock::now();
    if (points.empty() || now - built > std::chrono::seconds(1))
    {
        points = findPoints(rdram, ctx);
        built = now;
    }
    int best = -1;
    float bestDistance = 0.0f;
    for (const Point &p : points)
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
    known = !points.empty();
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

List list()
{
    std::lock_guard<std::mutex> lock(g_listMutex);
    return g_list;
}

} // namespace rg::fullmap
