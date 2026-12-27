#include "transporter_save.h"

#include "pc_saves.h"

#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

#include <smmintrin.h>

#include "companion_talk.h"
#include "loading_screen.h"
#include "return_hook.h"
#include "landing_marker.h"
#include "game_call.h"
#include "ps2_runtime.h"
#include "scene_surfaces.h"
#include "scene_timing.h"

namespace rg::transportersave
{
namespace
{

constexpr uint32_t kFieldUpdate = 0x002833A0u;
constexpr uint32_t kFuncPointActive = 0x00481B2Cu;
constexpr uint32_t kMemStackCtor = 0x0014E030u;
constexpr uint32_t kMemStackInit = 0x0014D810u;
constexpr uint32_t kSaveMgrInit = 0x0037BC60u;
constexpr uint32_t kIconFilesSetAll = 0x00375B10u;
constexpr uint32_t kIconSysBuild = 0x00375D10u;
constexpr uint32_t kSaveMgrSetMode = 0x0037B9E0u;
constexpr uint32_t kSaveMgrSetSlot = 0x0037B9C0u;
constexpr uint32_t kSaveStep = 0x0037BAC0u;
constexpr uint32_t kSaveModeChanged = 0x0037BAA0u;
constexpr uint32_t kSaveResult = 0x0037B970u;
constexpr uint32_t kSaveMgrRelease = 0x0037BB70u;
constexpr uint32_t kCurrentScene = 0x001F5BE0u;
constexpr uint32_t kScenePlaySe = 0x001D05B0u;
// GameReqQueuePushWarp from the transporter menu's Teleport (TransporterMenuModeUpdate's
// two calls, 0x27D06C and 0x27D090): arriving on the far transporter saves too.
constexpr uint32_t kPushWarp = 0x001F5AF0u;
constexpr uint32_t kTeleportReturns[] = {0x0027D074u, 0x0027D098u};

constexpr uint32_t kGameData = 0x004B8B30u;
constexpr uint32_t kGameDataOptions = 0xCu;
constexpr uint32_t kGameDataParty = 0x18u;

constexpr int32_t kModeCardInfo = 0;
constexpr int32_t kModeScan = 3;
constexpr int32_t kModeCreate = 2;
constexpr int32_t kModeWrite = 4;
// The last of the card's files, out of the way of the player's.
constexpr const char *kSlotFolder = "BASCUS-97490LV5RG_49";
// Back in the field after a menu, a warp or a load, standing on a transporter isn't
// stepping onto it; and stepping off and on again doesn't save again at once.
constexpr auto kFieldGap = std::chrono::milliseconds(500);
constexpr auto kFieldSettle = std::chrono::seconds(1);
constexpr auto kCooldown = std::chrono::seconds(20);
constexpr uint32_t kSound = 2u;
// The manager and its heap, as the transporter's menu keeps them for a save.
constexpr uint32_t kManagerBytes = 0x2000u;
constexpr uint32_t kStackObjectBytes = 0x100u;
constexpr uint32_t kHeapBytes = 0x50000u;
// The heap's place: EE kernel space below the runtime's heap (main.cpp's layout), which
// nothing here uses. The runtime's own heap, 316 KB since its pools moved in beside it
// (2026-12-11), has no room for this one: transporters silently stopped saving.
constexpr uint32_t kHeapPlace = 0x00020000u;
constexpr uint32_t kIconInfoBytes = 0x80u;
constexpr int kMaxSteps = 200000;
constexpr float kShowSeconds = 2.5f;

enum class Step
{
    Idle,
    StackCtor,
    StackInit,
    ManagerInit,
    Icons,
    IconSys,
    Mode,
    Stepped,
    Changed,
    Slot,
    Result,
    Released,
    Scene,
    Done,
    // The galaxy map's gate, as the helm's (FieldExploreModeUpdate's case 9).
    GalaxyScene,
    GalaxyReset,
    GalaxyInit,
    GalaxyFire,
};

PS2Runtime::RecompiledFunction g_field = nullptr;
PS2Runtime::RecompiledFunction g_pushWarp = nullptr;
// A teleport asked for and not yet landed: the first settled field frame after it saves,
// whatever the cooldown.
std::atomic<bool> g_teleported{false};
// The galaxy map from a transporter: R1 (without Triangle, which with R1 saves anywhere)
// while standing on one that allows it asks for the game's own space menu (request 0x13,
// SpaceMenuModeUpdate), as the ship's helm does. Allowed on the ship (location group 1)
// and on the transporters listed by planet and function point (kGalaxyPoints);
// RG_GALAXY_ANYWHERE=1 allows every transporter, RG_FUNCPOINT_LOG=1 prints each one
// stepped on.
constexpr uint32_t kPushBack = 0x001F5B50u;
constexpr uint32_t kRequestSpaceMenu = 0x13u;
constexpr uint32_t kPadButtons = 0x004B2574u;
constexpr uint32_t kPadR1 = 0x8u, kPadTriangle = 0x10u;
constexpr uint32_t kPartyPlanet = 0x4u, kPartyLocation = 0x24u, kLocationGroup = 0x10u;
constexpr int kShipGroup = 1;
constexpr uint32_t kPartyLocks = 0x42D0u; // bit 0: leader change locked; bit 1: teleport locked
constexpr uint8_t kTeleportLocked = 0x02u;
struct GalaxyPoint
{
    int planet, point;
};
constexpr GalaxyPoint kGalaxyPoints[] = {{-1, -1}};
// The helm asks the story first: with flag 0xA3 set and 0xA4 not it does something else
// (a story flight), and otherwise it fires the space menu's event triggers
// (ActionPacketInitSpaceMenu, EventFireTriggers) and opens the map only if none took it.
constexpr uint32_t kPacketReset = 0x003E3D00u;
constexpr uint32_t kPacketInitSpaceMenu = 0x003E39F0u;
constexpr uint32_t kFireTriggers = 0x003E2660u;
// The story scripts' "set a state flag" command (EvCmdStateFlagSet, by number or by name).
constexpr uint32_t kEvFlagSet = 0x0026A370u;
constexpr uint32_t kStateFlagBytes = 0x800u / 8u;
constexpr uint32_t kGameDataStateWord = 0x10u;
constexpr uint32_t kStateFlagBits = 0x28u;
constexpr uint32_t kPacketBytes = 0x400u;
uint32_t g_packet = 0u;
uint32_t g_galaxyScene = 0u;
std::atomic<bool> g_galaxyHere{false};
// The story's own flight is pending: the button is there, and says so.
bool g_galaxyBlocked = false;
// Standing aboard the ship (location group 1): nobody says "back to the ship".
bool g_aboard = false;
int g_planet = rg::traveltalk::planet::kUnknown; // the party's planet, the game's number
// The game's own transporters may not teleport now: a story script set the party's bit
// (+0x42D0, bit 1; TransMenuCanWarp greys out Teleport while it is set).
bool g_teleportLocked = false;
// Travel from a transporter must not skip the story (Dah 2026-11-21: with the three Key
// Pieces he flew straight to Rosa and the bridge scene where Zegram takes them never
// played). The story moves through the progress setters (ProgressSetByCode, ProgressValueSet,
// ProgressSlotSet, ProgressSetChapter); after any of them, or after loading a save, Travel
// waits for a visit to the ship's helm (its own space menu, request 0x13 not from us), so
// whatever the bridge has to show plays first.
constexpr uint32_t kProgressSetters[] = {0x003CCF10u, 0x003CD020u, 0x003CD130u, 0x003CD480u};
PS2Runtime::RecompiledFunction g_progressSetters[std::size(kProgressSetters)] = {};
PS2Runtime::RecompiledFunction g_pushBackHook = nullptr;
std::atomic<bool> g_storyMoved{true};
bool g_ourGalaxy = false;
// Why Travel waits, to be told apart (rg::traveltalk): the helm asked since the story moved
// and its own story kept the map closed. Asked: ActionPacketInitSpaceMenu with (1, 1), the
// helm's (FieldExploreModeUpdate's case 9; ours uses g_packet), then EventFireTriggers on that
// packet; more than 0 rows run means the story took the ask (none: the map, request 0x13).
// Every story step clears it, and is counted, so a step set while the helm's scene starts
// never leaves it set. A game started or loaded (its loading screen) starts over: the helm
// first, as when the program starts.
PS2Runtime::RecompiledFunction g_initSpaceMenu = nullptr, g_fireTriggers = nullptr;
std::atomic<bool> g_helmHeld{false};
std::atomic<uint32_t> g_storySteps{0};
uint32_t g_helmPacket = 0u;
unsigned g_sessionsSeen = 0u;
template <size_t Index>
void progressSet(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_storySteps.fetch_add(1u, std::memory_order_relaxed);
    g_helmHeld.store(false, std::memory_order_relaxed);
    if (!g_storyMoved.exchange(true, std::memory_order_relaxed))
    {
        std::fprintf(stderr, "[story] progress set (%zu: %d, %d): Travel waits for the helm\n", Index,
                     static_cast<int32_t>(getRegU32(ctx, 4)), static_cast<int32_t>(getRegU32(ctx, 5)));
    }
    g_progressSetters[Index](rdram, ctx, runtime);
}
void pushBack(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (getRegU32(ctx, 4) == 0x13u && !g_ourGalaxy)
    {
        g_helmHeld.store(false, std::memory_order_relaxed);
        if (g_storyMoved.exchange(false, std::memory_order_relaxed))
            std::fprintf(stderr, "[story] the helm's space menu: Travel allowed again\n");
    }
    g_ourGalaxy = false;
    g_pushBackHook(rdram, ctx, runtime);
}
void initSpaceMenu(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t packet = getRegU32(ctx, 4);
    if (getRegU32(ctx, 6) == 1u && getRegU32(ctx, 7) == 1u && packet != g_packet)
        g_helmPacket = packet;
    g_initSpaceMenu(rdram, ctx, runtime);
}
// A story script set or cleared a state flag (Dah, 2026-12-13: Travel waits on story flags
// too). Only a flag that changed counts, so a script setting one again changes nothing. Not
// a story step: the helm's own scene setting a flag still lets its answer say "stay".
PS2Runtime::RecompiledFunction g_evFlagSet = nullptr;
std::array<uint8_t, kStateFlagBytes> g_flagsBefore{};
uint32_t stateFlagsAt(const uint8_t *rdram)
{
    uint32_t state = 0u;
    std::memcpy(&state, rdram + ((kGameData + kGameDataStateWord) & 0x1FFFFFFFu), sizeof(state));
    const uint32_t at = (state + kStateFlagBits) & 0x1FFFFFFFu;
    return state != 0u && at + kStateFlagBytes <= PS2_RAM_SIZE ? at : 0u;
}
void flagSetDone(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t at)
{
    if (at == 0u || at != stateFlagsAt(rdram))
        return;
    for (uint32_t i = 0u; i < kStateFlagBytes; ++i)
    {
        const uint8_t changed = static_cast<uint8_t>(rdram[at + i] ^ g_flagsBefore[i]);
        if (changed == 0u)
            continue;
        const int bit = std::countr_zero(changed);
        const uint32_t index = i * 8u + static_cast<uint32_t>(bit);
        g_helmHeld.store(false, std::memory_order_relaxed);
        if (!g_storyMoved.exchange(true, std::memory_order_relaxed))
            std::fprintf(stderr, "[story] story flag %u %s: Travel waits for the helm\n", index,
                         ((rdram[at + i] >> bit) & 1u) != 0u ? "set" : "cleared");
        return;
    }
}
// TaskStepEvent: every frame of a script's scene, and of no other time.
PS2Runtime::RecompiledFunction g_stepEvent = nullptr;
void stepEvent(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    rg::surfaces::sceneStep();
    g_stepEvent(rdram, ctx, runtime);
}
void evFlagSet(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t at = stateFlagsAt(rdram);
    if (at != 0u)
        std::memcpy(g_flagsBefore.data(), rdram + at, kStateFlagBytes);
    rg::hooks::callThen(g_evFlagSet, rdram, ctx, runtime, &flagSetDone, at);
}
void helmAnswered(uint8_t *, R5900Context *ctx, PS2Runtime *, uint32_t steps)
{
    const int32_t taken = static_cast<int32_t>(getRegU32(ctx, 2));
    const bool sameStep = steps == g_storySteps.load(std::memory_order_relaxed);
    if (taken > 0 && sameStep && g_storyMoved.load(std::memory_order_relaxed) &&
        !g_helmHeld.exchange(true, std::memory_order_relaxed))
    {
        std::fprintf(stderr, "[story] the helm's own story kept the map closed: Travel says to stay\n");
    }
    else if (taken > 0)
    {
        std::fprintf(stderr, "[story] the helm's own story took the ask (%s)\n",
                     sameStep ? "nothing waits" : "a story step came with it");
    }
}
void fireTriggers(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_helmPacket != 0u && getRegU32(ctx, 4) == g_helmPacket)
    {
        g_helmPacket = 0u;
        rg::hooks::callThen(g_fireTriggers, rdram, ctx, runtime, &helmAnswered,
                            g_storySteps.load(std::memory_order_relaxed));
        return;
    }
    g_fireTriggers(rdram, ctx, runtime);
}
uint32_t g_lastPad = 0u;

uint32_t readU32(const uint8_t *rdram, uint32_t address);

bool galaxyAllowed(const uint8_t *rdram, int point)
{
    // Every transporter (Dah, 2026-11-13); RG_GALAXY_LISTED=1 for the ship's and the listed only.
    static const bool anywhere = std::getenv("RG_GALAXY_LISTED") == nullptr;
    static const bool log = std::getenv("RG_FUNCPOINT_LOG") != nullptr;
    const uint32_t party = readU32(rdram, kGameData + kGameDataParty);
    if (party == 0u)
    {
        return false;
    }
    int16_t planet = 0, group = -1;
    std::memcpy(&planet, rdram + ((party + kPartyPlanet) & 0x1FFFFFFFu), sizeof(planet));
    const uint32_t location = readU32(rdram, party + kPartyLocation);
    const uint32_t record = location != 0u ? readU32(rdram, location + kLocationGroup) : 0u;
    if (record != 0u && (record & 0x1FFFFFFFu) + 2u <= PS2_RAM_SIZE)
    {
        std::memcpy(&group, rdram + (record & 0x1FFFFFFFu), sizeof(group));
    }
    g_aboard = group == kShipGroup;
    g_planet = planet;
    const uint32_t locks = (party + kPartyLocks) & 0x1FFFFFFFu;
    g_teleportLocked = locks < PS2_RAM_SIZE && (rdram[locks] & kTeleportLocked) != 0u;
    if (log)
    {
        static int lastPoint = -2;
        if (point != lastPoint)
        {
            lastPoint = point;
            std::fprintf(stderr, "[rg] transporter: planet %d, location group %d, function point %d\n", planet, group,
                         point);
        }
    }
    // The story's own flight pending: not now.
    const uint32_t state = readU32(rdram, kGameData + kGameDataStateWord);
    const auto flag = [&](uint32_t index) {
        uint64_t word = 0u;
        const uint32_t at = (state + kStateFlagBits + (index >> 6) * 8u) & 0x1FFFFFFFu;
        if (state != 0u && at + 8u <= PS2_RAM_SIZE)
        {
            std::memcpy(&word, rdram + at, sizeof(word));
        }
        return ((word >> (index & 0x3Fu)) & 1u) != 0u;
    };
    g_galaxyBlocked = flag(0xA3u) && !flag(0xA4u);
    if (g_packet == 0u)
    {
        return false;
    }
    if (anywhere || group == kShipGroup)
    {
        return true;
    }
    for (const GalaxyPoint &allowed : kGalaxyPoints)
    {
        if (allowed.planet == planet && allowed.point == point)
        {
            return true;
        }
    }
    return false;
}
// When it was asked for: the field must have come back after it (the far map), not be
// the near one fading out.
std::atomic<int64_t> g_teleportAt{0};
std::atomic<bool> g_enabled{true};

Step g_step = Step::Idle;
bool g_wasOn = true;
bool g_testNow = false;
bool g_creating = false;
std::chrono::steady_clock::time_point g_lastFieldFrame;
std::chrono::steady_clock::time_point g_fieldSince;
std::chrono::steady_clock::time_point g_lastSave;
bool g_savedOnce = false;
int g_stage = 0;
int g_steps = 0;
uint32_t g_status = 0u;
uint32_t g_manager = 0u;
uint32_t g_stack = 0u;
uint32_t g_heap = 0u;
uint32_t g_iconInfo = 0u;
uint32_t g_returnTo = 0u;
__m128i g_arguments[4] = {};

void setReg(R5900Context *ctx, int reg, uint32_t value)
{
    ctx->r[reg] = _mm_set_epi64x(0, value);
}

uint32_t readU32(const uint8_t *rdram, uint32_t address)
{
    uint32_t value = 0u;
    address &= 0x1FFFFFFFu;
    if (address != 0u && address + sizeof(value) <= PS2_RAM_SIZE)
    {
        std::memcpy(&value, rdram + address, sizeof(value));
    }
    return value;
}

void call(R5900Context *ctx, Step next, uint32_t function)
{
    g_step = next;
    setReg(ctx, 31, kFieldUpdate);
    ctx->pc = function;
}

void setMode(R5900Context *ctx, int32_t mode)
{
    setReg(ctx, 4, static_cast<uint32_t>(mode));
    call(ctx, Step::Mode, kSaveMgrSetMode);
}

void release(R5900Context *ctx)
{
    call(ctx, Step::Released, kSaveMgrRelease);
}

// The transporter's Save stamps the party with the time saved, once written.
void stamp(uint8_t *rdram)
{
    const uint32_t party = readU32(rdram, kGameData + kGameDataParty) & 0x1FFFFFFFu;
    const uint32_t options = readU32(rdram, kGameData + kGameDataOptions) & 0x1FFFFFFFu;
    if (party != 0u && options != 0u)
    {
        std::memcpy(rdram + party + 0x1B4u, rdram + party + 0xF8u, 2u);
        std::memcpy(rdram + party + 0x1B8u, rdram + options + 8u, 8u);
    }
}

bool loadIcon(PS2Runtime &runtime);

// a0 and on as the field's update is called. Our calls return here too.
void fieldUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t v0 = getRegU32(ctx, 2);
    switch (g_step)
    {
    case Step::Idle:
    {
        // Test: RG_TEST_SPACE=seconds opens the galaxy map (request 19) that long into the field.
        static const float testSpace = [] {
            const char *value = std::getenv("RG_TEST_SPACE");
            return value ? static_cast<float>(std::atof(value)) : 0.0f;
        }();
        static bool testDone = false;
        static const auto testStart = std::chrono::steady_clock::now();
        if (testSpace > 0.0f && !testDone &&
            std::chrono::duration<float>(std::chrono::steady_clock::now() - testStart).count() > testSpace)
        {
            testDone = true;
            std::fprintf(stderr, "[rg] test: opening the space menu\n");
            setReg(ctx, 4, 0x13u);
            setReg(ctx, 5, 0xFFFFFFFFu);
            ctx->pc = 0x001F5B50u;
            return;
        }
        // Test: RG_TEST_WARP names a file. A transporter's number in it goes there, as the
        // transporter menu's Teleport does (TransporterMenuModeUpdate); a planet, a block and a
        // place (x y z) go there, also to another planet; 0 lists this planet's transporters.
        static const char *testWarp = std::getenv("RG_TEST_WARP");
        static unsigned warpPolls = 0;
        if (testWarp && ++warpPolls % 15u == 0u)
            if (std::FILE *file = std::fopen(testWarp, "r"))
            {
                int first = -1, block = 0;
                float place[4] = {};
                // "scene N": part N of the area's script, which is how the story starts its scenes
                // (request 11, TransporterWarpModeUpdate -> MapAreaScriptRun). The areas loaded
                // here must hold it: test-shots/scene_index.txt says which do.
                int part = -1;
                const bool scene = std::fscanf(file, "scene %d", &part) == 1;
                // "request N": the game's own request N, as its scripts make one (15 an
                // Insectron match).
                int request = -1;
                if (!scene)
                    std::rewind(file);
                if (!scene && std::fscanf(file, "request %d", &request) == 1)
                {
                    std::fclose(file);
                    if (std::remove(testWarp) == 0)
                    {
                        std::fprintf(stderr, "[tour] request %d\n", request);
                        setReg(ctx, 4, static_cast<uint32_t>(request));
                        setReg(ctx, 5, 0xFFFFFFFFu);
                        ctx->pc = 0x001F5B50u;
                    }
                    return;
                }
                // "hour N": the time of day (SceneSetTimeOfDay's own field).
                float hour = -1.0f;
                if (!scene)
                    std::rewind(file);
                if (!scene && std::fscanf(file, "hour %f", &hour) == 1)
                {
                    std::fclose(file);
                    if (std::remove(testWarp) == 0)
                    {
                        const uint32_t at = callGame(rdram, ctx, runtime, 0x001F5BE0u, {}) + 0x4388u;
                        float was = 0.0f;
                        std::memcpy(&was, rdram + (at & 0x1FFFFFFFu), 4u);
                        std::memcpy(rdram + (at & 0x1FFFFFFFu), &hour, 4u);
                        std::fprintf(stderr, "[tour] hour %.2f, was %.2f\n", hour, was);
                    }
                    return;
                }
                if (!scene)
                    std::rewind(file);
                const int read = scene ? 0 : std::fscanf(file, "%d %d %f %f %f", &first, &block, &place[0], &place[1], &place[2]);
                std::fclose(file);
                if (scene && std::remove(testWarp) == 0)
                {
                    uint32_t holds = 0xFFFFFFFFu;
                    for (uint32_t slot = 0x004B8C70u + 0x1928u, i = 0; i < 4u; ++i, slot += 0x1CCu)
                    {
                        const uint32_t id = callGame(rdram, ctx, runtime, 0x001E7BD0u, {slot});
                        const uint32_t script = static_cast<int32_t>(id) >= 0 ? callGame(rdram, ctx, runtime, 0x001DCED0u, {slot}) : 0u;
                        const uint32_t at = script & 0x1FFFFFFFu;
                        if (script == 0u || at + 0x14u > PS2_RAM_SIZE)
                            continue;
                        const uint32_t table = readU32(rdram, script + 12u), count = readU32(rdram, script + 16u);
                        bool has = false;
                        for (uint32_t k = 0; k < std::min(count, 4096u) && at + table + k * 8u + 8u <= PS2_RAM_SIZE; ++k)
                            has |= readU32(rdram, script + table + k * 8u) == static_cast<uint32_t>(part);
                        std::fprintf(stderr, "[tour] area %u has a script of %u parts%s\n", id, count, has ? ", this one too" : "");
                        if (has)
                            holds = id;
                    }
                    std::fprintf(stderr, "[tour] scene: part %d %s\n", part, holds != 0xFFFFFFFFu ? "starts" : "is not here");
                    if (holds != 0xFFFFFFFFu)
                    {
                        callGame(rdram, ctx, runtime, 0x001F5880u, {}); // ClearGameReqHold, as its menu does
                        setReg(ctx, 4, holds);
                        setReg(ctx, 5, static_cast<uint32_t>(part));
                        setReg(ctx, 6, 0u);
                        setReg(ctx, 7, 0xFFFFFFFFu);
                        ctx->pc = 0x001F5AF0u; // GameReqQueuePushWarp
                        return;
                    }
                }
                const auto half = [&](uint32_t address) {
                    int16_t v = 0;
                    if ((address &= 0x1FFFFFFFu) + 2u <= PS2_RAM_SIZE)
                        std::memcpy(&v, rdram + address, 2);
                    return static_cast<int32_t>(v);
                };
                const uint32_t party = readU32(rdram, kGameData + kGameDataParty);
                const uint32_t table = readU32(rdram, readU32(rdram, kGameData + 8u) + 0x74u);
                int planet = half(party + kPartyPlanet);
                bool go = std::remove(testWarp) == 0 && read == 5 && party != 0u;
                if (go)
                    planet = first;
                else if (table != 0u && read == 1)
                    for (int id = first > 0 ? first : 1; id <= (first > 0 ? first : 999); ++id)
                    {
                        const uint32_t record = callGame(rdram, ctx, runtime, 0x00425590u, {table, uint32_t(id)});
                        if (record == 0u || (record & 0x1FFFFFFFu) + 0x44u > PS2_RAM_SIZE ||
                            (readU32(rdram, record + 0x40u) & 1u) == 0u)
                            continue;
                        block = half(record + 0x18u);
                        if (first <= 0)
                            std::fprintf(stderr, "[tour] spot %d block %d planet %d\n", id, block, planet);
                        else
                        {
                            std::memcpy(place, rdram + ((record + 0x20u) & 0x1FFFFFFFu), sizeof(place));
                            go = true;
                        }
                    }
                if (go)
                {
                    std::fprintf(stderr, "[tour] warp: planet %d block %d at %.0f %.0f %.0f\n", planet, block, place[0],
                                 place[1], place[2]);
                    const uint32_t to = 0x004D7E00u;
                    std::memset(rdram + to, 0, 0x50u);
                    rdram[to] = 1u;
                    const int16_t ids[5] = {int16_t(planet), int16_t(half(party + 6u)), int16_t(block),
                                            int16_t(half(party + 0xCu)), int16_t(half(party + 0x10u))};
                    std::memcpy(rdram + to + 2u, ids, sizeof(ids));
                    std::memcpy(rdram + to + 0xCu, place, sizeof(place));
                    const float ahead[4] = {28.0f, -28.0f, -28.0f, -28.0f};
                    std::memcpy(rdram + to + 0x1Cu, ahead, sizeof(ahead));
                    setReg(ctx, 4, 5u);
                    setReg(ctx, 5, 0xFFFFFFFFu);
                    ctx->pc = kPushBack;
                    return;
                }
                std::fprintf(stderr, "[tour] listed\n");
            }
        rg::companiontalk::frame(rdram, ctx, runtime);
        if (const unsigned sessions = rg::loading::sessions(); sessions != g_sessionsSeen)
        {
            g_sessionsSeen = sessions;
            g_helmHeld.store(false, std::memory_order_relaxed);
            if (!g_storyMoved.exchange(true, std::memory_order_relaxed))
                std::fprintf(stderr, "[story] a game was loaded: Travel waits for the helm\n");
        }
        const bool on = static_cast<int32_t>(readU32(rdram, kFuncPointActive)) >= 0;
        const auto now = std::chrono::steady_clock::now();
        {
            const bool here = on && galaxyAllowed(rdram, static_cast<int32_t>(readU32(rdram, kFuncPointActive)));
            g_galaxyHere.store(here, std::memory_order_relaxed);
            const uint32_t pad = readU32(rdram, kPadButtons);
            const bool pressed = (pad & kPadR1) != 0u && (g_lastPad & kPadR1) == 0u && (pad & kPadTriangle) == 0u;
            g_lastPad = pad;
            rg::traveltalk::Facts facts;
            facts.courseSet = g_galaxyBlocked;
            facts.storyMoved = g_storyMoved.load(std::memory_order_relaxed);
            facts.helmHeld = g_helmHeld.load(std::memory_order_relaxed);
            facts.teleportLocked = g_teleportLocked;
            rg::traveltalk::Hold hold = rg::traveltalk::holdFor(facts);
            // The moment only on a press at a transporter: it asks the game. It says which
            // words, and holds Travel by itself only on the very planet of the story's goal.
            rg::traveltalk::Moment moment;
            if (here && pressed)
            {
                moment = rg::companiontalk::moment(rdram, ctx, runtime);
                facts.storyHere = rg::traveltalk::staysHere(moment, g_aboard, g_planet);
                facts.goalPlanet = rg::traveltalk::onGoalPlanet(moment, g_aboard, g_planet);
                facts.otherPlanet = rg::traveltalk::awayFromGoal(moment, g_aboard, g_planet);
                facts.storyAhead = rg::traveltalk::storyAhead(moment, g_aboard);
                hold = rg::traveltalk::holdFor(facts);
            }
            if (here && pressed && hold != rg::traveltalk::Hold::None)
            {
                const rg::traveltalk::Goal goal = rg::traveltalk::goalFrom(moment, g_planet);
                std::fprintf(stderr, "[story] Travel waits: %s (chapter %d step %d, planet %d%s%s%s%s%s%s%s)\n",
                             rg::traveltalk::nameOf(hold), moment.chapter, moment.step, g_planet,
                             facts.teleportLocked ? ", the game's teleport is locked" : "",
                             facts.helmHeld ? ", the helm kept the map closed" : "",
                             facts.storyHere ? ", a step that stays on this planet" : "",
                             facts.goalPlanet && !facts.storyMoved ? ", the story's goal is on this planet" : "",
                             goal == rg::traveltalk::Goal::Unknown ? ", where to next is not known" : "",
                             goal == rg::traveltalk::Goal::Elsewhere ? ", the story's goal is on another planet"
                                                                       : "",
                             g_aboard ? ", aboard" : "");
                rg::companiontalk::start(rdram, ctx, runtime, hold, g_aboard, g_planet);
            }
            else if (here && pressed && now - g_fieldSince > kFieldSettle)
            {
                g_wasOn = on;
                g_lastFieldFrame = now;
                g_returnTo = getRegU32(ctx, 31);
                std::memcpy(g_arguments, &ctx->r[4], sizeof(g_arguments));
                call(ctx, Step::GalaxyScene, kCurrentScene);
                return;
            }
        }
        if (now - g_lastFieldFrame > kFieldGap)
        {
            g_fieldSince = now;
        }
        g_lastFieldFrame = now;
        const bool settled = now - g_fieldSince > kFieldSettle;
        bool entered = on && !g_wasOn && settled && (!g_savedOnce || now - g_lastSave > kCooldown);
        // A teleport that never brought the field back (none landed): forgotten.
        if (now.time_since_epoch().count() - g_teleportAt.load(std::memory_order_relaxed) >
            std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::seconds(60)).count())
        {
            g_teleported.store(false, std::memory_order_relaxed);
        }
        const bool afterWarp = g_fieldSince.time_since_epoch().count() > g_teleportAt.load(std::memory_order_relaxed);
        if (settled && afterWarp && g_teleported.exchange(false, std::memory_order_relaxed))
        {
            // Landed: the far transporter isn't marked as stood on until the leader steps
            // off and on again, so the teleport itself says where we are.
            entered = true;
        }
        g_wasOn = on;
        // No save on the card when the game started: its icon is looked for again, so the
        // first manual save is enough (no restart needed).
        if ((entered || g_testNow) && g_iconInfo == 0u && g_heap != 0u && runtime != nullptr && loadIcon(*runtime))
        {
            std::fprintf(stderr, "[rg] autosave: save icon found, transporters save\n");
        }
        if (!(entered || g_testNow) || !g_enabled.load(std::memory_order_relaxed) || g_iconInfo == 0u || g_heap == 0u)
        {
            g_field(rdram, ctx, runtime);
            return;
        }
        g_testNow = false;
        // Not saved until the result says so: a stage that never finishes isn't a save.
        g_status = 1u;
        g_lastSave = now;
        g_savedOnce = true;
        g_creating = false;
        g_returnTo = getRegU32(ctx, 31);
        std::memcpy(g_arguments, &ctx->r[4], sizeof(g_arguments));
        g_stage = 0;
        setReg(ctx, 4, g_stack);
        call(ctx, Step::StackCtor, kMemStackCtor);
        return;
    }
    case Step::StackCtor:
        setReg(ctx, 4, g_stack);
        setReg(ctx, 5, g_heap);
        setReg(ctx, 6, kHeapBytes / 16u);
        call(ctx, Step::StackInit, kMemStackInit);
        return;
    case Step::StackInit:
        setReg(ctx, 4, g_manager);
        setReg(ctx, 5, g_stack);
        call(ctx, Step::ManagerInit, kSaveMgrInit);
        return;
    case Step::ManagerInit:
        setReg(ctx, 4, g_manager);
        setReg(ctx, 5, g_iconInfo);
        call(ctx, Step::Icons, kIconFilesSetAll);
        return;
    case Step::Icons:
        setReg(ctx, 4, g_manager);
        call(ctx, Step::IconSys, kIconSysBuild);
        return;
    case Step::IconSys:
        setMode(ctx, kModeCardInfo);
        return;
    case Step::Mode:
        g_steps = 0;
        setReg(ctx, 4, 0u);
        call(ctx, Step::Stepped, kSaveStep);
        return;
    case Step::Stepped:
        call(ctx, Step::Changed, kSaveModeChanged);
        return;
    case Step::Changed:
        if (v0 == 0u)
        {
            if (++g_steps >= kMaxSteps)
            {
                std::fprintf(stderr, "[rg] autosave: stage %d never finished\n", g_stage);
                release(ctx);
                return;
            }
            setReg(ctx, 4, 0u);
            call(ctx, Step::Stepped, kSaveStep);
            return;
        }
        ++g_stage;
        if (g_stage == 1)
        {
            setMode(ctx, kModeScan);
        }
        else if (g_stage == 2)
        {
            setReg(ctx, 4, static_cast<uint32_t>(rg::pcsaves::autosaveSlot()));
            call(ctx, Step::Slot, kSaveMgrSetSlot);
        }
        else if (g_creating)
        {
            // The folder made: now the save.
            g_creating = false;
            g_stage = 2;
            setMode(ctx, kModeWrite);
        }
        else
        {
            call(ctx, Step::Result, kSaveResult);
        }
        return;
    case Step::Slot:
    {
        // A new file's folder comes first, as the transporter's Save does.
        std::error_code error;
        g_creating = !std::filesystem::exists(PS2Runtime::getIoPaths().mcRoot / kSlotFolder, error);
        setMode(ctx, g_creating ? kModeCreate : kModeWrite);
        return;
    }
    case Step::Result:
        g_status = v0;
        std::fprintf(stderr, "[rg] autosave: result %u\n", g_status);
        if (g_status == 0u)
        {
            stamp(rdram);
            rg::landingmarker::showSaving(kShowSeconds);
        }
        release(ctx);
        return;
    case Step::Released:
        if (g_status != 0u)
        {
            break;
        }
        call(ctx, Step::Scene, kCurrentScene);
        return;
    case Step::Scene:
        setReg(ctx, 4, v0);
        setReg(ctx, 5, kSound);
        call(ctx, Step::Done, kScenePlaySe);
        return;
    case Step::Done:
        break;
    case Step::GalaxyScene:
        g_galaxyScene = v0;
        setReg(ctx, 4, g_packet);
        call(ctx, Step::GalaxyReset, kPacketReset);
        return;
    case Step::GalaxyReset:
        setReg(ctx, 4, g_packet);
        setReg(ctx, 5, g_galaxyScene);
        setReg(ctx, 6, 1u);
        setReg(ctx, 7, 1u);
        call(ctx, Step::GalaxyInit, kPacketInitSpaceMenu);
        return;
    case Step::GalaxyInit:
        setReg(ctx, 4, g_packet);
        setReg(ctx, 5, 0u);
        call(ctx, Step::GalaxyFire, kFireTriggers);
        return;
    case Step::GalaxyFire:
        if (v0 == 0u)
        {
            // No event took it: the map, and back to the field's caller.
            std::fprintf(stderr, "[rg] galaxy map from a transporter\n");
            g_step = Step::Idle;
            setReg(ctx, 4, kRequestSpaceMenu);
            setReg(ctx, 5, 0xFFFFFFFFu);
            setReg(ctx, 31, g_returnTo);
            g_ourGalaxy = true;
            ctx->pc = kPushBack;
            return;
        }
        std::fprintf(stderr, "[rg] galaxy map: the story has something to say first\n");
        break;
    }
    // All done: the field's update as it was entered.
    g_step = Step::Idle;
    std::memcpy(&ctx->r[4], g_arguments, sizeof(g_arguments));
    setReg(ctx, 31, g_returnTo);
    g_field(rdram, ctx, runtime);
}

void pushWarp(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    static const bool log = std::getenv("RG_WARP_LOG") != nullptr;
    if (log)
    {
        std::fprintf(stderr, "[rg] warp request from %08X: a0 %d a1 %X a2 %d a3 %d\n", ra,
                     static_cast<int32_t>(getRegU32(ctx, 4)), getRegU32(ctx, 5),
                     static_cast<int32_t>(getRegU32(ctx, 6)), static_cast<int32_t>(getRegU32(ctx, 7)));
    }
    for (const uint32_t teleport : kTeleportReturns)
    {
        if (ra == teleport)
        {
            g_teleportAt.store(std::chrono::steady_clock::now().time_since_epoch().count(), std::memory_order_relaxed);
            g_teleported.store(true, std::memory_order_relaxed);
            std::fprintf(stderr, "[rg] autosave: teleporting, saves on arrival\n");
        }
    }
    g_pushWarp(rdram, ctx, runtime);
}

// The icon a save's folder holds, from any save already on the card; the game keeps
// its own in the transporter menu's files, not loaded here.
bool loadIcon(PS2Runtime &runtime)
{
    std::error_code error;
    std::vector<char> bytes;
    const std::filesystem::path root = PS2Runtime::getIoPaths().mcRoot;
    for (const auto &entry : std::filesystem::directory_iterator(root, error))
    {
        std::ifstream file(entry.path() / "RG.ICO", std::ios::binary);
        if (file)
        {
            bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
            break;
        }
    }
    if (bytes.empty())
    {
        return false;
    }
    const uint32_t icon = runtime.guestCalloc(1, static_cast<uint32_t>(bytes.size()), 64u);
    const uint32_t info = runtime.guestCalloc(1, kIconInfoBytes, 64u);
    if (icon == 0u || info == 0u)
    {
        return false;
    }
    uint8_t *const rdram = runtime.memory().getRDRAM();
    std::memcpy(rdram + (icon & 0x1FFFFFFFu), bytes.data(), bytes.size());
    std::memcpy(rdram + (info & 0x1FFFFFFFu), "RG.ICO", 7u);
    const uint32_t size = static_cast<uint32_t>(bytes.size());
    std::memcpy(rdram + ((info + 0x60u) & 0x1FFFFFFFu), &icon, sizeof(icon));
    std::memcpy(rdram + ((info + 0x6Cu) & 0x1FFFFFFFu), &size, sizeof(size));
    g_iconInfo = info;
    return true;
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_manager = runtime.guestCalloc(1, kManagerBytes, 64u);
    g_stack = runtime.guestCalloc(1, kStackObjectBytes, 64u);
    g_heap = kHeapPlace;
    if (g_manager == 0u || g_stack == 0u || g_heap == 0u)
    {
        g_heap = 0u;
        std::fprintf(stderr, "[rg] autosave: no room, transporters don't save\n");
    }
    else if (!loadIcon(runtime))
    {
        std::fprintf(stderr, "[rg] autosave: no save on the card yet, transporters save after the first one\n");
    }
    g_packet = runtime.guestCalloc(1, kPacketBytes, 64u);
    if (const char *value = std::getenv("RG_AUTOSAVE_NOW"))
    {
        g_testNow = *value != '0';
    }
    {
        const auto hookSetters = [&]<size_t... I>(std::index_sequence<I...>) {
            return (rg::timing::hookFunction(runtime, kProgressSetters[I], &progressSet<I>, g_progressSetters[I]) && ...);
        };
        const bool following = hookSetters(std::make_index_sequence<std::size(kProgressSetters)>{}) &&
                               rg::timing::hookFunction(runtime, kPushBack, &pushBack, g_pushBackHook);
        if (!following)
        {
            std::fprintf(stderr, "[rg] Travel can't follow the story: it stays as it was\n");
            g_storyMoved.store(false);
        }
        // Without these the helm's answer isn't seen: Travel still waits as before, and the
        // line says the helm first (never "stay").
        else if (!rg::timing::hookFunction(runtime, kPacketInitSpaceMenu, &initSpaceMenu, g_initSpaceMenu) ||
                 !rg::timing::hookFunction(runtime, kFireTriggers, &fireTriggers, g_fireTriggers))
        {
            std::fprintf(stderr, "[rg] Travel can't hear the helm's answer: its line says the helm first\n");
        }
        if (!rg::timing::hookFunction(runtime, 0x0027ABC0u, &stepEvent, g_stepEvent))
            std::fprintf(stderr, "[rg] scenes are not told from play: their rooms may get a sun\n");
        // Only while the helm's space menu is seen (pushBack): it is what lets Travel go again.
        if (following && !rg::timing::hookFunction(runtime, kEvFlagSet, &evFlagSet, g_evFlagSet))
        {
            std::fprintf(stderr, "[rg] Travel can't see story flags: it waits on story steps only\n");
        }
    }
    if (!rg::timing::hookFunction(runtime, kPushWarp, &pushWarp, g_pushWarp))
    {
        std::fprintf(stderr, "[rg] autosave: teleports don't save\n");
    }
    if (!rg::timing::hookFunction(runtime, kFieldUpdate, &fieldUpdate, g_field))
    {
        std::fprintf(stderr, "[rg] transporters don't save\n");
    }
}

bool galaxyMapHere()
{
    return g_galaxyHere.load(std::memory_order_relaxed);
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::transportersave
