#include "insect_care.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include <smmintrin.h>

#include "battle_hints.h"
#include "game_call.h"
#include "menu_rows.h"
#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::insectcare
{
namespace
{

constexpr uint32_t kSatietyUnderCap = 0x003D1510u;
constexpr uint32_t kAddLife = 0x003D1C50u;
constexpr uint32_t kTrapTick = 0x003D0630u;
constexpr uint32_t kSoundPlay = 0x001D05F0u;
// The placing cursor's Cross on a spot it refuses, and the sound it plays.
constexpr uint32_t kRefusedReturn = 0x0039AD1Cu;
constexpr uint32_t kRefusedSound = 6u;
// A trap's record, and in it the kind of Insector caught, or none.
constexpr uint32_t kTrapRecord = 0x18u;
constexpr uint32_t kRecordCaught = 0x4u;
// Where a trap was set: CageRecSetPlacement(trap, a1, a2, position) keeps a1 and a2 in its
// record (+6, +8), ids of the area. The area's name is only known while there, so the place
// the menu shows then (the party's +0x4CA0, a message of the table at 0x4823DC) is noted for
// the pair, and kept beside the memory card (trap-places.txt).
constexpr uint32_t kSetPlacement = 0x003D0BC0u;
constexpr uint32_t kRecordPlaceA = 0x6u, kRecordPlaceB = 0x8u;
constexpr uint32_t kGameData = 0x004B8B30u;
constexpr uint32_t kGameDataParty = 0x18u;
constexpr uint32_t kPartyPlaceMessage = 0x4CA0u;
constexpr uint32_t kMessageTable = 0x004823DCu;
constexpr uint32_t kMsgTableLookup = 0x0028AA30u;

PS2Runtime::RecompiledFunction g_satietyUnderCap = nullptr;
PS2Runtime::RecompiledFunction g_addLife = nullptr;
PS2Runtime::RecompiledFunction g_trapTick = nullptr;
PS2Runtime::RecompiledFunction g_soundPlay = nullptr;
PS2Runtime::RecompiledFunction g_setPlacement = nullptr;
std::atomic<bool> g_enabled{true};
// The places traps were set, by their record's pair (the game thread's alone).
std::map<uint32_t, std::string> g_places;
bool g_placesLoaded = false;
std::string g_menuPlace; // the last the menu showed, for a trap set from it

uint32_t readWord(const uint8_t *rdram, uint32_t address)
{
    uint32_t value = 0u;
    address &= 0x1FFFFFFFu;
    if (address != 0u && address + 4u <= PS2_RAM_SIZE)
    {
        std::memcpy(&value, rdram + address, sizeof(value));
    }
    return value;
}

uint32_t placeKey(uint16_t a, uint16_t b)
{
    return (static_cast<uint32_t>(a) << 16u) | b;
}

std::filesystem::path placesFile()
{
    return PS2Runtime::getIoPaths().mcRoot / "trap-places.txt";
}

void loadPlaces()
{
    if (g_placesLoaded)
    {
        return;
    }
    g_placesLoaded = true;
    std::ifstream in(placesFile());
    uint32_t key = 0u;
    std::string name;
    while (in >> std::hex >> key && std::getline(in, name))
    {
        if (!name.empty() && name.front() == ' ')
        {
            name.erase(0, 1);
        }
        g_places[key] = name;
    }
}

void savePlaces()
{
    std::ofstream out(placesFile(), std::ios::trunc);
    for (const auto &[key, name] : g_places)
    {
        out << std::hex << key << ' ' << name << '\n';
    }
}

// The place a trap's record names, or "" when it was set before this was noted.
std::string placeOf(const uint8_t *rdram, uint32_t data)
{
    loadPlaces();
    uint16_t a = 0u, b = 0u;
    data &= 0x1FFFFFFFu;
    if (data == 0u || data + kRecordPlaceB + 2u > PS2_RAM_SIZE)
    {
        return "";
    }
    std::memcpy(&a, rdram + data + kRecordPlaceA, sizeof(a));
    std::memcpy(&b, rdram + data + kRecordPlaceB, sizeof(b));
    const auto found = g_places.find(placeKey(a, b));
    return found == g_places.end() ? "" : found->second;
}

// The place the menu shows now, as plain text.
std::string currentPlace(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t party = readWord(rdram, kGameData + kGameDataParty);
    int16_t message = -1;
    if (!party || (party & 0x1FFFFFFFu) + kPartyPlaceMessage + 2u > PS2_RAM_SIZE)
    {
        return "";
    }
    std::memcpy(&message, rdram + ((party + kPartyPlaceMessage) & 0x1FFFFFFFu), sizeof(message));
    const uint32_t table = readWord(rdram, kMessageTable);
    if (message < 0 || !table)
    {
        return "";
    }
    const uint32_t text = rg::callGame(rdram, ctx, runtime, kMsgTableLookup,
                                       {table, static_cast<uint32_t>(static_cast<int32_t>(message))}) &
                          0x1FFFFFFFu;
    std::string name;
    for (uint32_t i = 0; text != 0u && text + i < PS2_RAM_SIZE && i < 48u; ++i)
    {
        const char c = static_cast<char>(rdram[text + i]);
        if (c == '\0' || c == '\n' || static_cast<unsigned char>(c) < 0x20u)
        {
            break;
        }
        name += c;
    }
    return name;
}

// The traps set out: each a stack in the bag that is a trap (InvObjCastToItem4B0, kind 5,
// as InvCollectPlacedCages asks it), whose record says it is placed (+0x7EC not below 0,
// as CageRecIsPlaced reads it). For each: its place and whether it holds a catch.
constexpr uint32_t kCastToTrap = 0x003D3CD0u;
constexpr uint32_t kRecordPlaced = 0x7ECu;
constexpr uint32_t kPartyPool = 0x168u;
constexpr uint32_t kPoolElements = 0x8u, kPoolStride = 0x10u, kPoolSize = 0x14u, kPoolUsed = 0x20u;
constexpr uint32_t kBagFirst = 0x00465A08u, kBagLast = 0x00465A10u;
constexpr uint32_t kStackPlace = 0x6u;

struct Trap
{
    std::string place;
    bool caught = false;
};

std::vector<Trap> trapsOut(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    std::vector<Trap> traps;
    const uint32_t party = readWord(rdram, kGameData + kGameDataParty);
    const uint32_t pool = readWord(rdram, party + kPartyPool);
    const uint32_t elements = readWord(rdram, pool + kPoolElements), stride = readWord(rdram, pool + kPoolStride);
    const uint32_t size = readWord(rdram, pool + kPoolSize), used = readWord(rdram, pool + kPoolUsed);
    const int32_t first = static_cast<int32_t>(readWord(rdram, kBagFirst));
    const int32_t last = static_cast<int32_t>(readWord(rdram, kBagLast));
    for (uint32_t index = 0u; pool && index < size && index < 4096u; ++index)
    {
        if (!(readWord(rdram, used + (index >> 5u) * 4u) & (1u << (index & 31u))))
        {
            continue;
        }
        const uint32_t stack = elements + stride * index;
        const int16_t place = static_cast<int16_t>(readWord(rdram, stack + kStackPlace) & 0xFFFFu);
        if (place < first || place > last)
        {
            continue;
        }
        const uint32_t trap = rg::callGame(rdram, ctx, runtime, kCastToTrap, {stack});
        const uint32_t data = trap ? readWord(rdram, trap + kTrapRecord) : 0u;
        if (!data)
        {
            continue;
        }
        float placed = -1.0f;
        const uint32_t word = readWord(rdram, data + kRecordPlaced);
        std::memcpy(&placed, &word, sizeof(placed));
        if (!(placed >= 0.0f))
        {
            continue;
        }
        Trap out;
        out.place = placeOf(rdram, data);
        out.caught = static_cast<int16_t>(readWord(rdram, data + kRecordCaught) & 0xFFFFu) > 0;
        traps.push_back(out);
    }
    return traps;
}

// "Insector traps out: 2", then a line each (two at most): where, and whether one is caught.
std::string trapSummary(const std::vector<Trap> &traps)
{
    std::string text = "Insector traps out: " + std::to_string(traps.size());
    int shown = 0;
    for (const Trap &trap : traps)
    {
        if (shown++ == 2)
        {
            text += "\n...and " + std::to_string(traps.size() - 2u) + " more";
            break;
        }
        text += "\n- " + (trap.place.empty() ? std::string("(placed earlier)") : trap.place) +
                (trap.caught ? ": caught one!" : "");
    }
    return text;
}

// a0 the trap, a1 and a2 where.
std::string catchLine(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t record);

void setPlacement(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_enabled.load(std::memory_order_relaxed))
    {
        loadPlaces();
        std::string place = currentPlace(rdram, ctx, runtime);
        if (place.empty())
        {
            place = g_menuPlace;
        }
        g_menuPlace.clear();
        const uint32_t key = placeKey(static_cast<uint16_t>(getRegU32(ctx, 5)), static_cast<uint16_t>(getRegU32(ctx, 6)));
        if (!place.empty())
        {
            g_places[key] = place;
            savePlaces();
        }
        // The trap counts as out once the game has placed it: one more than now.
        const size_t out = trapsOut(rdram, ctx, runtime).size() + 1u;
        // Lines of some 36 letters: longer ones run off the window's left edge.
        std::string text = place.empty() ? "Trap set" : "Trap set at\n" + place;
        text += " (" + std::to_string(out) + " out).";
        // What can come here, by the game's own catch rules (the party stands on the trap).
        R5900Context call = *ctx;
        const std::string line = catchLine(rdram, &call, runtime, getRegU32(ctx, 4));
        if (!line.empty())
        {
            text += "\n" + line;
        }
        text += "\nThe Info Edge tells you of a catch.";
        rg::battlehints::say(text.c_str());
    }
    g_setPlacement(rdram, ctx, runtime);
}
// Whether each trap seen held a catch, which a change from none announces (the
// game thread's alone).
std::map<uint32_t, bool> g_trapCaught;

void satietyUnderCap(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_enabled.load(std::memory_order_relaxed))
    {
        g_satietyUnderCap(rdram, ctx, runtime);
        return;
    }
    setReturnS32(ctx, 1);
    ctx->pc = getRegU32(ctx, 31);
}

// a0 the Insector, a1 how much to add.
void addLife(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_enabled.load(std::memory_order_relaxed) && static_cast<int32_t>(getRegU32(ctx, 5)) < 0)
    {
        ctx->r[5] = _mm_setzero_si128();
    }
    g_addLife(rdram, ctx, runtime);
}

// a0 the trap.
void trapTick(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    // Once after a load (the first trap's tick in the field): where the traps are.
    static bool listed = false;
    if (!listed && g_enabled.load(std::memory_order_relaxed))
    {
        listed = true;
        const std::vector<Trap> traps = trapsOut(rdram, ctx, runtime);
        if (!traps.empty())
        {
            rg::battlehints::say(trapSummary(traps).c_str());
        }
    }
    const uint32_t record = getRegU32(ctx, 4) + kTrapRecord;
    uint32_t data = 0u;
    int16_t caught = 0;
    std::memcpy(&data, rdram + (record & 0x1FFFFFFFu), sizeof(data));
    if ((data & 0x1FFFFFFFu) != 0u && (data & 0x1FFFFFFFu) + kRecordCaught + sizeof(caught) < PS2_RAM_SIZE)
    {
        std::memcpy(&caught, rdram + ((data + kRecordCaught) & 0x1FFFFFFFu), sizeof(caught));
        const auto seen = g_trapCaught.find(record);
        if (seen != g_trapCaught.end() && !seen->second && caught > 0 && g_enabled.load(std::memory_order_relaxed))
        {
            const std::string place = placeOf(rdram, data);
            const std::string how = rg::menurows::enabled() ? "Collect it under Insectron." : "Collect it from Items.";
            const std::string text = place.empty() ? "An Insector is in your trap!\n" + how
                                                   : "An Insector is in your trap at\n" + place +
                                                         "!\n" + how;
            rg::battlehints::say(text.c_str());
        }
        g_trapCaught[record] = caught > 0;
    }
    // RG_TRAP_FAST: so many times as fast, for the test runs.
    static const float fast = std::getenv("RG_TRAP_FAST") ? static_cast<float>(std::atof(std::getenv("RG_TRAP_FAST"))) : 1.0f;
    ctx->f[12] *= fast;
    g_trapTick(rdram, ctx, runtime);
}

void soundPlay(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (getRegU32(ctx, 31) == kRefusedReturn && getRegU32(ctx, 5) == kRefusedSound &&
        g_enabled.load(std::memory_order_relaxed))
    {
        rg::battlehints::say("You can't place the trap here. Try open ground.", true);
    }
    g_soundPlay(rdram, ctx, runtime);
}


// Where to set a trap: the game's own choice, as CageRecRollCatchesMaybe (0x3E8510) makes it.
// The party's area (+4) has circle zones (+0x3C of them, PartyLookupRadiusZoneMaybe 0x3CB060)
// and keyed ones (+0x3A, 0x3CB0B0); the spawn list ([[[gamedata+8]+0x98]+0x10]+0x88, walked
// with IterInit/IterReset/IterNext) gives the first entry of this area (+2) for a zone the
// party stands in (+4), circles first, else one for the whole area (zone below 0). Its groups
// (+0xA of them at +0x14; each +2 Insectors at +4, 4 bytes: id, -, weight index) say who
// comes. An Insector's data (ItemDefGetInsectData 0x40E0B0) has its chance per trap type
// (+0x20, the trap's +3), its favourite food (+0x2A, a sure catch) and two liked ones (+0x26,
// +0x28); any other food takes 30 off. Insector 0x424A comes only to food 0x410D.
constexpr uint32_t kRadiusZone = 0x003CB060u, kKeyedZone = 0x003CB0B0u;
constexpr uint32_t kIterInit = 0x00370170u, kIterReset = 0x003700F0u, kIterNext = 0x00370040u;
constexpr uint32_t kInsectData = 0x0040E0B0u;
constexpr uint32_t kItemLookup = 0x70u;
constexpr uint16_t kPickyInsect = 0x424Au, kPickyFood = 0x410Du;

int16_t readHalf(const uint8_t *rdram, uint32_t address)
{
    int16_t value = 0;
    address &= 0x1FFFFFFFu;
    if (address != 0u && address + 2u <= PS2_RAM_SIZE)
        std::memcpy(&value, rdram + address, sizeof(value));
    return value;
}

uint32_t itemDef(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint16_t id)
{
    const uint32_t table = readWord(rdram, readWord(rdram, readWord(rdram, kGameData + 8u) + 0x40u) + 8u);
    const uint32_t method = table ? readWord(rdram, readWord(rdram, table) + kItemLookup) : 0u;
    return method ? callGame(rdram, ctx, runtime, method, {table, id}) & 0x1FFFFFFFu : 0u;
}

std::string defName(const uint8_t *rdram, uint32_t def)
{
    const uint32_t text = def ? readWord(rdram, def + 0xCu) & 0x1FFFFFFFu : 0u;
    if (!text || text + 48u >= PS2_RAM_SIZE)
        return std::string();
    return std::string(reinterpret_cast<const char *>(rdram + text), strnlen(reinterpret_cast<const char *>(rdram + text), 40u));
}

} // namespace

// The Insectors that can come to a trap set here; false when none can.
bool visitorsHere(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t trapDef, uint16_t food,
                  std::vector<Visitor> &out, bool *listed)
{
    if (listed)
        *listed = false;
    const uint32_t party = readWord(rdram, kGameData + kGameDataParty) & 0x1FFFFFFFu;
    if (!party)
        return false;
    const int16_t area = readHalf(rdram, party + 4u);
    std::vector<int16_t> circles, keyed;
    for (int i = 0; i < readHalf(rdram, party + 0x3Cu) && i < 64; ++i)
        if (const uint32_t zone = callGame(rdram, ctx, runtime, kRadiusZone, {party, static_cast<uint32_t>(i)}))
            circles.push_back(readHalf(rdram, zone));
    for (int i = 0; i < readHalf(rdram, party + 0x3Au) && i < 64; ++i)
        if (const uint32_t zone = callGame(rdram, ctx, runtime, kKeyedZone, {party, static_cast<uint32_t>(i)}))
            keyed.push_back(readHalf(rdram, zone));
    const uint32_t catalog = readWord(rdram, readWord(rdram, readWord(rdram, kGameData + 8u) + 0x98u) + 0x10u) & 0x1FFFFFFFu;
    if (!catalog)
        return false;
    const uint32_t iterator = callScratch(ctx);
    callGame(rdram, ctx, runtime, kIterInit, {iterator, catalog + 0x88u});
    callGame(rdram, ctx, runtime, kIterReset, {iterator});
    uint32_t inCircle = 0u, inKeyed = 0u, anywhere = 0u;
    const auto has = [](const std::vector<int16_t> &zones, int16_t z) {
        for (const int16_t zone : zones)
            if (zone == z)
                return true;
        return false;
    };
    for (int n = 0; n < 4096; ++n)
    {
        const uint32_t entry = callGame(rdram, ctx, runtime, kIterNext, {iterator}) & 0x1FFFFFFFu;
        if (!entry)
            break;
        if (listed)
            *listed = true;
        if (readHalf(rdram, entry + 2u) != area)
            continue;
        const int16_t zone = readHalf(rdram, entry + 4u);
        if (zone < 0)
        {
            if (!anywhere)
                anywhere = entry;
        }
        else if (!inCircle && has(circles, zone))
            inCircle = entry;
        else if (!inKeyed && has(keyed, zone))
            inKeyed = entry;
    }
    const uint32_t entry = inCircle ? inCircle : inKeyed ? inKeyed : anywhere;
    if (!entry)
        return false;
    const int8_t trapType = trapDef ? static_cast<int8_t>(rdram[trapDef + 3u]) : 0;
    const int16_t groups = readHalf(rdram, entry + 0xAu);
    const uint32_t list = readWord(rdram, entry + 0x14u);
    for (int g = 0; g < groups && g < 32; ++g)
    {
        const uint32_t group = readWord(rdram, list + static_cast<uint32_t>(g) * 4u) & 0x1FFFFFFFu;
        const int16_t count = group ? readHalf(rdram, group + 2u) : 0;
        const uint32_t members = group ? readWord(rdram, group + 4u) & 0x1FFFFFFFu : 0u;
        for (int k = 0; k < count && k < 64 && members; ++k)
        {
            const uint16_t id = static_cast<uint16_t>(readHalf(rdram, members + static_cast<uint32_t>(k) * 4u));
            if (id == kPickyInsect && food != kPickyFood)
                continue;
            bool seen = false;
            for (const Visitor &v : out)
                seen = seen || v.id == id;
            if (seen)
                continue;
            const uint32_t def = itemDef(rdram, ctx, runtime, id);
            const uint32_t data = def ? callGame(rdram, ctx, runtime, kInsectData, {def}) & 0x1FFFFFFFu : 0u;
            if (!data)
                continue;
            Visitor v;
            v.id = id;
            v.chance = readHalf(rdram, data + 0x20u + static_cast<uint32_t>(trapType) * 2u);
            v.foods[0] = static_cast<uint16_t>(readHalf(rdram, data + 0x2Au));
            v.foods[1] = static_cast<uint16_t>(readHalf(rdram, data + 0x26u));
            v.foods[2] = static_cast<uint16_t>(readHalf(rdram, data + 0x28u));
            out.push_back(v);
        }
    }
    return !out.empty();
}

namespace
{
// One line for the trap-set message: how many kinds of Insector can come to this spot and how
// many this trap can catch; "Nothing seems to live here." when the area has no spawn list.
std::string catchLine(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t record)
{
    record &= 0x1FFFFFFFu;
    if (!record || record + 0x1Cu > PS2_RAM_SIZE)
        return std::string();
    const uint32_t trapDef = itemDef(rdram, ctx, runtime, static_cast<uint16_t>(readHalf(rdram, readWord(rdram, record + 0x10u))));
    const uint32_t foodAt = readWord(rdram, record + 0x18u) & 0x1FFFFFFFu;
    const uint16_t food = foodAt ? static_cast<uint16_t>(readHalf(rdram, foodAt + 2u)) : 0u;
    std::vector<Visitor> visitors;
    bool listed = false;
    if (!visitorsHere(rdram, ctx, runtime, trapDef, food, visitors, &listed))
    {
        return listed ? "Nothing lives at this spot." : "Nothing seems to live here.";
    }
    int catchable = 0;
    for (const Visitor &v : visitors)
        catchable += v.chance > 0;
    char line[80];
    std::snprintf(line, sizeof(line), "%d kind%s here, this trap holds %d.", static_cast<int>(visitors.size()),
                  visitors.size() == 1u ? "" : "s", catchable);
    return line;
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (const char *value = std::getenv("RG_INSECT_CARE"))
    {
        g_enabled.store(*value != '0', std::memory_order_relaxed);
    }
    if (!rg::timing::hookFunction(runtime, kSatietyUnderCap, &satietyUnderCap, g_satietyUnderCap) ||
        !rg::timing::hookFunction(runtime, kAddLife, &addLife, g_addLife) ||
        !rg::timing::hookFunction(runtime, kTrapTick, &trapTick, g_trapTick) ||
        !rg::timing::hookFunction(runtime, kSoundPlay, &soundPlay, g_soundPlay) ||
        !rg::timing::hookFunction(runtime, kSetPlacement, &setPlacement, g_setPlacement))
    {
        std::fprintf(stderr, "[rg] Insectors are raised the game's way\n");
    }
}


std::string trapHint(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t record, bool foodPage)
{
    record &= 0x1FFFFFFFu;
    if (!record || record + 0x1Cu > PS2_RAM_SIZE)
        return std::string();
    const uint32_t trapDef = itemDef(rdram, ctx, runtime, static_cast<uint16_t>(readHalf(rdram, readWord(rdram, record + 0x10u))));
    const uint32_t foodAt = readWord(rdram, record + 0x18u) & 0x1FFFFFFFu;
    const uint16_t food = foodAt ? static_cast<uint16_t>(readHalf(rdram, foodAt + 2u)) : 0u;
    std::vector<Visitor> visitors;
    bool listed = false;
    if (!visitorsHere(rdram, ctx, runtime, trapDef, food, visitors, &listed))
    {
        // An empty spawn list says nothing (the game loads it with an area that has
        // Insectors): the command's plain explanation then.
        return listed ? "No Insectors live around here.\nTry setting a trap somewhere else." : std::string();
    }
    int catchable = 0, favourite = 0, liked = 0;
    std::vector<uint16_t> foods;
    for (const Visitor &v : visitors)
    {
        if (v.chance <= 0)
            continue;
        ++catchable;
        favourite += food != 0u && food == v.foods[0];
        liked += food != 0u && food != v.foods[0] && (food == v.foods[1] || food == v.foods[2]);
        for (const uint16_t f : v.foods)
        {
            bool seen = f == 0u;
            for (const uint16_t g : foods)
                seen = seen || g == f;
            if (!seen)
                foods.push_back(f);
        }
    }
    if (catchable == 0)
        return "This trap can't catch what lives here:\ntry another kind of trap.";
    if (foodPage)
    {
        std::string text = "Foods they like here:";
        size_t width = text.size();
        int lines = 0;
        for (const uint16_t f : foods)
        {
            const std::string name = defName(rdram, itemDef(rdram, ctx, runtime, f));
            if (name.empty())
                continue;
            if (width + name.size() + 2u > 44u)
            {
                if (++lines == 2)
                    break;
                text += ",\n";
                width = 0u;
            }
            else if (width)
            {
                text += text.back() == ':' ? " " : ", ";
            }
            text += name;
            width += name.size() + 2u;
        }
        return text;
    }
    char line[96];
    std::snprintf(line, sizeof(line), "Here: %d kind%s of Insector, %d this trap\ncan catch.", static_cast<int>(visitors.size()),
                  visitors.size() == 1u ? "" : "s", catchable);
    std::string text = line;
    text += food == 0u ? " Place food in it first." : favourite ? " Its food is a favourite!" : liked ? " Its food suits them." : " Its food suits none.";
    return text;
}


void logVisitors(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    std::vector<Visitor> visitors;
    const uint32_t party = readWord(rdram, kGameData + kGameDataParty) & 0x1FFFFFFFu;
    std::fprintf(stderr, "[traphint] area %d circles %d keyed %d\n", readHalf(rdram, party + 4u), readHalf(rdram, party + 0x3Cu),
                 readHalf(rdram, party + 0x3Au));
    {
        const uint32_t catalog = readWord(rdram, readWord(rdram, readWord(rdram, kGameData + 8u) + 0x98u) + 0x10u) & 0x1FFFFFFFu;
        int entries = 0;
        std::map<int, int> areas;
        if (catalog)
        {
            const uint32_t iterator = callScratch(ctx);
            callGame(rdram, ctx, runtime, kIterInit, {iterator, catalog + 0x88u});
            callGame(rdram, ctx, runtime, kIterReset, {iterator});
            for (int n = 0; n < 4096; ++n)
            {
                const uint32_t entry = callGame(rdram, ctx, runtime, kIterNext, {iterator}) & 0x1FFFFFFFu;
                if (!entry)
                    break;
                ++entries;
                ++areas[readHalf(rdram, entry + 2u)];
            }
        }
        std::string list;
        for (const auto &[area, count] : areas)
            list += " " + std::to_string(area) + "x" + std::to_string(count);
        std::fprintf(stderr, "[traphint] catalog %08X entries %d areas:%s\n", catalog, entries, list.c_str());
    }
    std::fflush(stderr);
    if (!visitorsHere(rdram, ctx, runtime, 0u, 0u, visitors))
    {
        std::fprintf(stderr, "[traphint] none here\n");
        return;
    }
    for (const Visitor &v : visitors)
    {
        std::fprintf(stderr, "[traphint] %04x %s chance(type0) %d foods %s / %s / %s\n", v.id,
                     defName(rdram, itemDef(rdram, ctx, runtime, v.id)).c_str(), v.chance,
                     defName(rdram, itemDef(rdram, ctx, runtime, v.foods[0])).c_str(),
                     defName(rdram, itemDef(rdram, ctx, runtime, v.foods[1])).c_str(),
                     defName(rdram, itemDef(rdram, ctx, runtime, v.foods[2])).c_str());
    }
    std::fflush(stderr);
}

void rememberPlace(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    g_menuPlace = currentPlace(rdram, ctx, runtime);
}

std::string trapPlace(const uint8_t *rdram, uint32_t record)
{
    return placeOf(rdram, record);
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::insectcare
