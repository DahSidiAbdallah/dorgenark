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
std::string currentPlace(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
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
void setPlacement(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_enabled.load(std::memory_order_relaxed))
    {
        loadPlaces();
        const std::string place = currentPlace(rdram, ctx, runtime);
        const uint32_t key = placeKey(static_cast<uint16_t>(getRegU32(ctx, 5)), static_cast<uint16_t>(getRegU32(ctx, 6)));
        if (!place.empty())
        {
            g_places[key] = place;
            savePlaces();
        }
        // The trap counts as out once the game has placed it: one more than now.
        const size_t out = trapsOut(rdram, ctx, runtime).size() + 1u;
        std::string text = place.empty() ? "Trap set." : "Trap set at " + place + ".";
        text += "\nThe food inside draws Insectors in a few minutes;\nthe Info Edge alarm tells you when one is caught.";
        text += "\nTraps out: " + std::to_string(out) + ".";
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
            const std::string text = place.empty() ? "An Insector is in your trap!\nCollect it from Items."
                                                   : "An Insector is in your trap at\n" + place +
                                                         "! Collect it from Items.";
            rg::battlehints::say(text.c_str());
        }
        g_trapCaught[record] = caught > 0;
    }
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

std::string trapPlace(const uint8_t *rdram, uint32_t record)
{
    return placeOf(rdram, record);
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::insectcare
