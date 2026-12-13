#include "bounty_places.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <smmintrin.h>

#include "bestiary.h"
#include "ps2_runtime.h"
#include "return_hook.h"

namespace rg::bountyplaces
{
namespace
{

constexpr uint32_t kGameData = 0x004B8B30u;   // +8 the tables, +0x18 the party's state
constexpr uint32_t kHunterData = 0x00483B28u; // gp-0x1648
constexpr uint32_t kGetMapMgr = 0x00201A90u;
constexpr uint32_t kHunterUnlocked = 0x0029AC90u;
constexpr uint32_t kDefeatedCount = 0x003C3440u;
// The party's state: its area row.
constexpr uint32_t kAreaRow = 0x24u;

uint32_t g_scratch = 0u; // the calls' results

template <typename T> T get(const uint8_t *rdram, uint32_t address)
{
    T value{};
    address &= 0x1FFFFFFFu;
    if (address >= 0x00080000u && address + sizeof(T) <= PS2_RAM_SIZE)
        std::memcpy(&value, rdram + address, sizeof(T));
    return value;
}

uint32_t call(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t address, uint32_t a0 = 0u,
              uint32_t a1 = 0u, uint32_t a2 = 0u, uint32_t a3 = 0u, uint32_t t0 = 0u)
{
    const PS2Runtime::RecompiledFunction fn = runtime ? runtime->lookupFunction(address) : nullptr;
    if (!fn)
        return 0u;
    R5900Context local = *ctx;
    const uint32_t values[] = {a0, a1, a2, a3, t0};
    for (int i = 0; i < 5; ++i)
        local.r[4 + i] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(values[i])));
    local.f[12] = 0.0f;
    return rg::hooks::runToEnd(fn, address, rdram, local, runtime) ? getRegU32(&local, 2) : 0u;
}

float callFloat(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t address, uint32_t a0)
{
    const PS2Runtime::RecompiledFunction fn = runtime ? runtime->lookupFunction(address) : nullptr;
    R5900Context local = *ctx;
    local.r[4] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(a0)));
    return fn && rg::hooks::runToEnd(fn, address, rdram, local, runtime) ? local.f[0] : 0.0f;
}

std::string text(const uint8_t *rdram, uint32_t at)
{
    std::string out;
    for (uint32_t i = 0u; at != 0u && i < 40u; ++i)
    {
        const uint8_t c = get<uint8_t>(rdram, at + i);
        if (c < 0x20u || c > 0x7Eu)
            break;
        out.push_back(static_cast<char>(c));
    }
    return out;
}

// The monster's name, as HunterBountyFormatLabel takes it.
std::string monsterName(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, int32_t monster)
{
    const uint32_t tables = get<uint32_t>(rdram, get<uint32_t>(rdram, kHunterData) + 8u);
    const uint32_t table = get<uint32_t>(rdram, get<uint32_t>(rdram, tables + 0x64u) + 0xCu);
    const uint32_t lookup = table ? get<uint32_t>(rdram, get<uint32_t>(rdram, table) + 0x70u) : 0u;
    const uint32_t record = lookup ? call(rdram, ctx, runtime, lookup, table, static_cast<uint32_t>(monster)) : 0u;
    return record ? text(rdram, get<uint32_t>(rdram, record + 4u)) : std::string();
}

// The quarries (the game has them in memory only while its Hunter menu is open, so from
// the same file on the disc): hunter_point_param's rows of kind 4, whose values are id,
// text, monster, quarry or not, kills to be named, kills wanted, points, flag, index. The
// file's: a count of rows, the texts' offset, size and count, then each row: its kind (2
// bytes), how many values (1), 2 bits a value for its type, padded to 4, and 4 bytes a
// value.
struct Wanted
{
    int32_t id = 0, monster = 0, kills = 0;
};

const std::vector<Wanted> &wantedList()
{
    static const std::vector<Wanted> list = [] {
        std::vector<Wanted> out;
        const std::vector<uint8_t> file = rg::bestiary::readDiscFile("rc\\param\\purpose\\btl_recorder_2_en.pac");
        static constexpr char kName[] = "hunter_point_param";
        static constexpr uint8_t kRows[] = {1, 0, 1, 0, 0, 0, 0, 0};
        const auto name = std::search(file.begin(), file.end(), kName, kName + sizeof(kName) - 1u);
        const auto rows = std::search(name, file.end(), std::begin(kRows), std::end(kRows));
        if (rows == file.end() || rows - name > 0x90 || rows - file.begin() < 16)
            return out;
        const auto word = [&](size_t at) {
            int32_t value = 0;
            if (at + 4u <= file.size())
                std::memcpy(&value, file.data() + at, 4u);
            return value;
        };
        size_t at = static_cast<size_t>(rows - file.begin());
        const int32_t count = word(at - 16u);
        for (int32_t i = 0; i < count && at + 4u <= file.size(); ++i)
        {
            const int kind = file[at] | file[at + 1u] << 8;
            const size_t values = file[at + 2u];
            const size_t first = (at + 3u + (values + 3u) / 4u + 3u) & ~size_t{3};
            if (kind == 4 && values >= 6u && word(first + 12u) != 0)
                out.push_back({word(first), word(first + 8u), word(first + 20u)});
            at = first + values * 4u;
        }
        return out;
    }();
    return list;
}

// Where a quarry is, in the words of the sheet the Galaxy Corporation sells for it:
// "Factory/3A Hall" of "Area: Zerard: Factory/3A Hall" and a line about the beast. The
// sheets' texts follow one another in the items' table. Sheet k (item 16790 + k) is the
// one of quarry 1001 + k, but for the first two, which are the other way round (each
// circle's condition names its item).
std::string sheetPlace(int32_t id)
{
    static const std::vector<std::string> places = [] {
        std::vector<std::string> out;
        const std::vector<uint8_t> file = rg::bestiary::readDiscFile("rc\\param\\param_2_en.pac");
        static constexpr char kFirst[] = "The Scorching Alchemist", kArea[] = "Area: ";
        auto at = std::search(file.begin(), file.end(), kFirst, kFirst + sizeof(kFirst) - 1u);
        while (out.size() < 22u && (at = std::search(at, file.end(), kArea, kArea + sizeof(kArea) - 1u)) != file.end())
        {
            at += sizeof(kArea) - 1u;
            std::string place;
            // A line ends in the table as a backslash and an n.
            for (; at != file.end() && *at >= 0x20u && *at <= 0x7Eu && *at != '\\'; ++at)
                place.push_back(static_cast<char>(*at));
            const size_t planet = place.find(": ");
            out.push_back(planet == std::string::npos ? place : place.substr(planet + 2u));
        }
        return out;
    }();
    const int32_t number = id - 1001;
    const size_t sheet = static_cast<size_t>(number == 0 ? 1 : number == 1 ? 0 : number);
    return places.size() == 22u && sheet < places.size() ? places[sheet] : std::string();
}

// A map area's boxes (MapAreaGetBoxCount, MapAreaGetBoxes): its middle, top and bottom,
// size, room number and block id.
constexpr uint32_t kMapSlotsAt = 0x1928u, kMapSlotSize = 0x1CCu, kMapSlots = 4u;
constexpr uint32_t kAreaBoxCount = 0x54u + 0x3Eu, kAreaBoxes = 0x54u + 0x4Cu, kBoxSize = 0x50u;
constexpr uint32_t kBoxVolume = 0x18u, kBoxMiddle = 0x28u, kBoxBottom = 0x48u, kBoxRoom = 0x4Cu;
// Its blocks (the floors), each a record in the map's own table: which holds a place is
// asked of its box list (+0x54), the smallest of them, as MapAreaFindSmallestBlockAt
// does of the loaded ones.
constexpr uint32_t kAreaBlockCount = 0x54u + 0x3Au, kAreaBlocks = 0x54u + 0x44u, kBlockSize = 0xCCu;
constexpr uint32_t kBlockBoxList = 0x54u, kBlockLocationId = 0x6Cu;
constexpr uint32_t kBoxListHit = 0x001E02E0u, kBlockVolume = 0x001DFE80u, kBlockId = 0x001E7BD0u;

// A box's middle, a little above its floor.
std::array<float, 3> middleOf(const uint8_t *rdram, uint32_t box)
{
    return {get<float>(rdram, box + kBoxMiddle), get<float>(rdram, box + kBoxBottom) + 1.0f,
            get<float>(rdram, box + kBoxMiddle + 8u)};
}

uint32_t blockAt(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t area, const std::array<float, 3> &place,
                 int32_t here) // -1: of any location
{
    const float point[4] = {place[0], place[1], place[2], 1.0f};
    std::memcpy(rdram + (g_scratch & 0x1FFFFFFFu) + 0xB0u, point, sizeof(point));
    const uint32_t blocks = get<uint32_t>(rdram, area + kAreaBlocks);
    const int32_t count = blocks ? get<int16_t>(rdram, area + kAreaBlockCount) : 0;
    uint32_t best = 0u;
    float bestVolume = 0.0f;
    // Only the area's own are asked: a planet has some sixty blocks, each a call.
    for (int32_t i = 0; i < count; ++i)
    {
        const uint32_t block = blocks + static_cast<uint32_t>(i) * kBlockSize;
        if (here >= 0 && get<int16_t>(rdram, block + kBlockLocationId) != here)
            continue;
        if ((call(rdram, ctx, runtime, kBoxListHit, block + kBlockBoxList, g_scratch + 0xB0u) & 0xFFu) == 0u)
            continue;
        const float volume = callFloat(rdram, ctx, runtime, kBlockVolume, block);
        if (best == 0u || volume < bestVolume)
        {
            best = block;
            bestVolume = volume;
        }
    }
    return best;
}

// Whether a place is on a floor of any area.
bool onAnyFloor(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t area,
                const std::array<float, 3> &place)
{
    const float point[4] = {place[0], place[1], place[2], 1.0f};
    std::memcpy(rdram + (g_scratch & 0x1FFFFFFFu) + 0xB0u, point, sizeof(point));
    const uint32_t blocks = get<uint32_t>(rdram, area + kAreaBlocks);
    const int32_t count = blocks ? get<int16_t>(rdram, area + kAreaBlockCount) : 0;
    for (int32_t i = 0; i < count; ++i)
        if (call(rdram, ctx, runtime, kBoxListHit, blocks + static_cast<uint32_t>(i) * kBlockSize + kBlockBoxList,
                 g_scratch + 0xB0u) & 0xFFu)
            return true;
    return false;
}

// The middle of the numbered room nearest a place, of those on a floor.
std::array<float, 3> nearestRoom(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t area,
                                 const std::array<float, 3> &place)
{
    const uint32_t boxes = get<uint32_t>(rdram, area + kAreaBoxes);
    const int32_t count = boxes ? get<int16_t>(rdram, area + kAreaBoxCount) : 0;
    std::array<float, 3> best = place;
    float bestDistance = -1.0f;
    for (int32_t i = 0; i < count; ++i)
    {
        const uint32_t box = boxes + static_cast<uint32_t>(i) * kBoxSize;
        if (get<int16_t>(rdram, box + kBoxRoom) < 0)
            continue;
        const std::array<float, 3> middle = middleOf(rdram, box);
        float distance = 0.0f;
        for (size_t axis = 0; axis < 3u; ++axis)
            distance += (middle[axis] - place[axis]) * (middle[axis] - place[axis]);
        if ((bestDistance < 0.0f || distance < bestDistance) && onAnyFloor(rdram, ctx, runtime, area, middle))
        {
            best = middle;
            bestDistance = distance;
        }
    }
    return best;
}

// The red circles with a "?" (the game's hatena marks, its Thinking Circles), where an item
// is used: a quarry's sheet, or what a quest asks for. Each of the two loaded maps'
// objects (WorldDataMgr +0xC, 28 bytes a map: +8 its list's index; the lists at +0x34) has
// them as kind 3, the name of a node of the map at +4, and bit 1 of +0x1C while the circle
// is there, which the game keeps (MapObjParamRefreshConds, from its conditions: for a
// quarry's, id 18000 + the quarry's own number, the party holds its sheet and has not
// hunted it yet; the story's, where a key item opens the way, only for that while). Using
// the sheet in the circle brings the beast out. Every circle up is marked, on the game's
// bit alone (Dah, 2026-12-12: a quarry's "?" by the Crashed Cruiser in Juraika, its sheet
// held, was on no map); only a quarry's has a line under the full map.
constexpr uint32_t kGetWorldData = 0x001FEDF0u, kMapObjLists = 0x34u, kMapObjListSize = 180u;
constexpr uint32_t kMapOfFirst = 0x001E5750u, kMapOfSecond = 0x001E5760u, kFindNode = 0x001E7190u;
constexpr uint32_t kNodePlace = 0x00186650u, kIterInit = 0x00370170u, kIterNext = 0x00370040u;
constexpr int32_t kCircleIds = 17000; // less a bounty's id, 1001 on

void addQuarries(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t mapMgr, int32_t here,
                 bool hunter, std::vector<Spot> &out)
{
    const uint32_t world = call(rdram, ctx, runtime, kGetWorldData);
    const uint32_t state = get<uint32_t>(rdram, kGameData + 0x18u);
    const uint32_t lists = get<uint32_t>(rdram, get<uint32_t>(rdram, world + kMapObjLists) + 0x4Cu);
    static int logged = 0;
    static std::string reported;
    std::string report;
    for (uint32_t slot = 0u; lists != 0u && slot < 2u; ++slot)
    {
        const uint32_t entry = get<uint32_t>(rdram, world + 0xCu) + slot * 28u;
        const int32_t index = get<int16_t>(rdram, entry + 8u);
        const uint32_t map = call(rdram, ctx, runtime, slot == 0u ? kMapOfFirst : kMapOfSecond, mapMgr);
        if (get<uint32_t>(rdram, entry) == 0u || index < 0 || index > 1 || map == 0u)
            continue;
        const uint32_t iter = g_scratch + 0xC0u;
        call(rdram, ctx, runtime, kIterInit, iter, lists + static_cast<uint32_t>(index) * kMapObjListSize + 0x88u);
        for (int guard = 0; guard < 2000; ++guard)
        {
            const uint32_t object = call(rdram, ctx, runtime, kIterNext, iter);
            if (object == 0u)
                break;
            if (get<int16_t>(rdram, object + 8u) != 3)
                continue;
            const uint32_t bits = get<uint32_t>(rdram, object + 0x1Cu);
            const int32_t id = get<int32_t>(rdram, object) - kCircleIds;
            const auto wanted = std::find_if(wantedList().begin(), wantedList().end(),
                                             [&](const Wanted &w) { return w.id == id; });
            // Each circle as it stands, logged whenever one changes: which bit goes when a
            // quarry is beaten (Dah, 2026-12-12: two stayed on the maps after the kill).
            {
                char one[160];
                int have = -1;
                if (wanted != wantedList().end() && hunter)
                {
                    const uint32_t defeated =
                        call(rdram, ctx, runtime, kDefeatedCount, state, static_cast<uint32_t>(wanted->monster));
                    have = defeated ? get<int16_t>(rdram, defeated + 2u) : 0;
                }
                std::snprintf(one, sizeof(one), "[bounty] circle %d: bits %X, %s monster %d, kills %d of %d\n",
                              id + kCircleIds, bits, wanted != wantedList().end() ? "quarry" : "not a known quarry",
                              wanted != wantedList().end() ? wanted->monster : -1, have,
                              wanted != wantedList().end() ? wanted->kills : -1);
                report += one;
            }
            if ((bits & 2u) == 0u)
                continue;
            Spot spot;
            // The game's own bit says the circle is there (for a quarry's: its sheet held, the
            // beast not hunted yet), so it is marked whatever else; a quarry's also gets its
            // line under the full map. But the game keeps a quarry's circle up for a while
            // after its beast is beaten (Dah, 2026-12-12: the "?" stayed on the maps after the
            // kill), so one whose kills are counted is taken off here.
            if (wanted != wantedList().end() && hunter)
            {
                const uint32_t defeated =
                    call(rdram, ctx, runtime, kDefeatedCount, state, static_cast<uint32_t>(wanted->monster));
                Bounty bounty;
                bounty.monster = wanted->monster;
                bounty.have = defeated ? get<int16_t>(rdram, defeated + 2u) : 0;
                bounty.need = wanted->kills;
                bounty.name = monsterName(rdram, ctx, runtime, bounty.monster);
                bounty.area = sheetPlace(id);
                if (bounty.have >= bounty.need)
                    continue;
                if (!bounty.name.empty())
                    spot.bounties.push_back(bounty);
            }
            const uint32_t node = call(rdram, ctx, runtime, kFindNode, map, get<uint32_t>(rdram, object + 4u));
            if (node == 0u)
            {
                if (logged++ < 40)
                    std::fprintf(stderr, "[bounty] circle %d: its place is not found\n", id + kCircleIds);
                continue;
            }
            call(rdram, ctx, runtime, kNodePlace, node, g_scratch + 0xD0u);
            for (uint32_t i = 0u; i < 3u; ++i)
                spot.place[i] = get<float>(rdram, g_scratch + 0xD0u + i * 4u);
            // A circle can lie outside every floor's box (the one in the factory does):
            // then it is on the floor of the room nearest to it. One on a floor that is not
            // the party's own location's is on that floor all the same.
            uint32_t block = blockAt(rdram, ctx, runtime, map, spot.place, here);
            if (block == 0u)
                block = blockAt(rdram, ctx, runtime, map, spot.place, -1);
            const bool onFloor = block != 0u;
            if (!onFloor)
                block = blockAt(rdram, ctx, runtime, map, nearestRoom(rdram, ctx, runtime, map, spot.place), -1);
            if (block == 0u)
            {
                if (logged++ < 40)
                    std::fprintf(stderr, "[bounty] circle %d at %.0f %.0f %.0f: on no floor\n", id + kCircleIds,
                                 spot.place[0], spot.place[1], spot.place[2]);
                continue;
            }
            spot.block = onFloor ? static_cast<int32_t>(call(rdram, ctx, runtime, kBlockId, block)) : -1;
            if (logged++ < 40 || std::getenv("RG_BOUNTY_LOG"))
                std::fprintf(stderr, "[bounty] circle %d (block %d) at %.0f %.0f %.0f: %s\n", id + kCircleIds,
                             spot.block, spot.place[0], spot.place[1], spot.place[2],
                             spot.bounties.empty() ? "no quarry" : line(spot.bounties, 200).c_str());
            out.push_back(spot);
        }
    }
    if (report != reported)
    {
        reported = report;
        std::fputs(report.c_str(), stderr);
    }
}

} // namespace

uint32_t place(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t state = get<uint32_t>(rdram, kGameData + 0x18u);
    const uint32_t row = state ? get<uint32_t>(rdram, state + kAreaRow) : 0u;
    const uint32_t mapMgr = call(rdram, ctx, runtime, kGetMapMgr);
    uint32_t sum = row;
    for (uint32_t slot = 0u; mapMgr != 0u && slot < kMapSlots; ++slot)
        sum = sum * 31u + get<uint32_t>(rdram, mapMgr + kMapSlotsAt + slot * kMapSlotSize + kAreaBoxes);
    return sum;
}

std::vector<Spot> spots(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    std::vector<Spot> out;
    if (g_scratch == 0u && runtime != nullptr)
        g_scratch = runtime->guestMalloc(0x100u, 16u);
    if (g_scratch == 0u)
        return out;
    const bool hunter = (call(rdram, ctx, runtime, kHunterUnlocked) & 0xFFu) != 0u;
    const uint32_t state = get<uint32_t>(rdram, kGameData + 0x18u);
    const int32_t here = get<int16_t>(rdram, get<uint32_t>(rdram, state + kAreaRow));
    const uint32_t mapMgr = call(rdram, ctx, runtime, kGetMapMgr);
    if (mapMgr != 0u)
        addQuarries(rdram, ctx, runtime, mapMgr, here, hunter, out);
    return out;
}

void merge(std::vector<Bounty> &into, const std::vector<Bounty> &from)
{
    for (const Bounty &bounty : from)
        if (std::none_of(into.begin(), into.end(), [&](const Bounty &b) { return b.monster == bounty.monster; }))
            into.push_back(bounty);
}

std::string line(const std::vector<Bounty> &bounties, size_t letters)
{
    std::string out;
    for (size_t i = 0; i < bounties.size(); ++i)
    {
        const Bounty &b = bounties[i];
        const std::string one = (i ? ", " : "") + b.name + (b.area.empty() ? "" : ": " + b.area) +
                                (b.where > 0 ? " (above)" : b.where < 0 ? " (below)" : "");
        const size_t left = bounties.size() - i - 1u;
        if (i > 0 && out.size() + one.size() + (left ? 4u : 0u) > letters)
            return out + ", +" + std::to_string(left + 1u);
        out += one;
    }
    return out;
}

} // namespace rg::bountyplaces
