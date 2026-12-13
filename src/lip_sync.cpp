#include "lip_sync.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

#include "lip_sync_logic.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "scene_timing.h"

namespace rg::lipsync
{
namespace
{

static_assert(logic::kRamSize == PS2_RAM_SIZE, "lip_sync_logic.h's memory size is the framework's");

// EventVoiceTick and what it calls for each voice channel playing, in this order: the
// channel's peak level (a1 the channel), the speaker's model (a1 the cast id; 0 when not
// in the scene), then, when there is a model, the mouth's start (above 1000) or reset (a0
// the model, a1 the animation's name). Each hook acts only on calls from EventVoiceTick.
constexpr uint32_t kEventVoiceTick = 0x0024F720u;
constexpr uint32_t kEventVoiceTickEnd = 0x0024FAD4u;
constexpr uint32_t kStreamGetChanPeakLevel = 0x001CD900u;
constexpr uint32_t kObjRecGetLiveObject = 0x001C4A90u;
constexpr uint32_t kTexAnimStartByName = 0x001AC590u;
constexpr uint32_t kTexAnimResetByName = 0x001AC510u;
constexpr int kChannels = 4; // StreamMgrChanGetPeakLevel's

PS2Runtime::RecompiledFunction g_tick = nullptr;
PS2Runtime::RecompiledFunction g_peak = nullptr;
PS2Runtime::RecompiledFunction g_object = nullptr;
PS2Runtime::RecompiledFunction g_start = nullptr;
PS2Runtime::RecompiledFunction g_reset = nullptr;

struct Channel
{
    logic::Line line;
    bool playing = false; // seen since the last summary
    bool seen = false;    // seen in the event frame now running
    unsigned voice = 0u;  // the voice it started with (g_voices)
};

std::mutex g_mutex; // the voices' files come from another guest thread
std::array<Channel, kChannels> g_channels;
std::array<std::string, kChannels> g_files;
std::array<unsigned, kChannels> g_voices{}; // voices started on each channel
int g_current = -1; // the channel EventVoiceTick is on
logic::Talks g_talks; // the mouths moved outside EventVoiceTick
const std::chrono::steady_clock::time_point g_start_time = std::chrono::steady_clock::now();

double secondsNow()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - g_start_time).count();
}

// The talks that ended, to the log; under g_mutex.
void tellTalks(double now)
{
    std::string ended;
    g_talks.due(now, ended);
    if (!ended.empty())
    {
        std::fputs(ended.c_str(), stderr);
    }
}

// At exit, the talks still open. A guest thread holding the lock then is left alone.
void tellAllTalks()
{
    std::unique_lock<std::mutex> lock(g_mutex, std::try_to_lock);
    if (lock.owns_lock())
    {
        tellTalks(-1.0);
        std::fflush(stderr);
    }
}

bool fromTick(const R5900Context *ctx)
{
    const uint32_t from = getRegU32(ctx, 31);
    return from > kEventVoiceTick && from <= kEventVoiceTickEnd;
}

Channel *current()
{
    return g_current >= 0 && g_current < kChannels ? &g_channels[static_cast<size_t>(g_current)] : nullptr;
}

// The lines that played and were not seen in the last event frame have ended.
void eventVoiceTick(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (int i = 0; i < kChannels; ++i)
        {
            Channel &channel = g_channels[static_cast<size_t>(i)];
            if (channel.playing && !channel.seen)
            {
                std::fprintf(stderr, "%s\n", logic::summary(i, channel.line).c_str());
                channel = Channel{};
            }
            channel.seen = false;
        }
        g_current = -1;
        tellTalks(secondsNow());
    }
    g_tick(rdram, ctx, runtime);
}

void afterPeak(uint8_t *, R5900Context *ctx, PS2Runtime *, uint32_t channelIndex)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    const int index = static_cast<int>(channelIndex);
    if (index < 0 || index >= kChannels)
    {
        g_current = -1;
        return;
    }
    Channel &channel = g_channels[channelIndex];
    if (channel.playing && channel.voice != g_voices[channelIndex])
    {
        // The next voice on the channel with no frame between.
        std::fprintf(stderr, "%s\n", logic::summary(index, channel.line).c_str());
        channel = Channel{};
    }
    if (!channel.playing)
    {
        channel.playing = true;
        channel.voice = g_voices[channelIndex];
        channel.line.file = g_files[channelIndex];
    }
    channel.seen = true;
    channel.line.frame(static_cast<int32_t>(getRegU32(ctx, 2)));
    g_current = index;
}

void streamGetChanPeakLevel(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!fromTick(ctx))
    {
        g_peak(rdram, ctx, runtime);
        return;
    }
    rg::hooks::callThen(g_peak, rdram, ctx, runtime, &afterPeak, getRegU32(ctx, 5));
}

void afterObject(uint8_t *, R5900Context *ctx, PS2Runtime *, uint32_t speaker)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    Channel *channel = current();
    if (!channel)
    {
        return;
    }
    channel->line.speaker = static_cast<int32_t>(speaker);
    const uint32_t model = getRegU32(ctx, 2);
    if (model == 0u)
    {
        ++channel->line.missing;
    }
    else
    {
        channel->line.model = model;
    }
}

void objRecGetLiveObject(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!fromTick(ctx))
    {
        g_object(rdram, ctx, runtime);
        return;
    }
    rg::hooks::callThen(g_object, rdram, ctx, runtime, &afterObject, getRegU32(ctx, 5));
}

// Before the start or reset: whether the model has the animation, and whether the mouth
// is past its first picture from the frames before.
void noteMouth(const uint8_t *rdram, const R5900Context *ctx)
{
    const uint32_t model = getRegU32(ctx, 4);
    const std::string name = logic::readText(rdram, getRegU32(ctx, 5), 63u);
    const logic::Mouth mouth = logic::mouthOf(rdram, model, name);
    std::lock_guard<std::mutex> lock(g_mutex);
    Channel *channel = current();
    if (!channel)
    {
        return;
    }
    channel->line.model = model;
    channel->line.mouth = name;
    channel->line.found = channel->line.found || mouth.found;
    if (mouth.pastFirst)
    {
        ++channel->line.moved;
    }
}

// A mouth started or reset by anyone else (the party's talk on the field and in
// dungeons): noted per caller, model and name, told after a second of quiet.
void noteTalk(const uint8_t *rdram, const R5900Context *ctx, bool start)
{
    const uint32_t name = getRegU32(ctx, 5);
    if (!logic::isMouthName(rdram, name))
    {
        return;
    }
    const uint32_t model = getRegU32(ctx, 4);
    const std::string text = logic::readText(rdram, name, 63u);
    const logic::Mouth mouth = logic::mouthOf(rdram, model, text);
    std::string ended;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_talks.note(getRegU32(ctx, 31), model, text, mouth, start, secondsNow(), ended);
    if (!ended.empty())
    {
        std::fputs(ended.c_str(), stderr);
    }
}

void texAnimStartByName(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (fromTick(ctx))
    {
        noteMouth(rdram, ctx);
    }
    else
    {
        noteTalk(rdram, ctx, true);
    }
    g_start(rdram, ctx, runtime);
}

void texAnimResetByName(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (fromTick(ctx))
    {
        noteMouth(rdram, ctx);
    }
    else
    {
        noteTalk(rdram, ctx, false);
    }
    g_reset(rdram, ctx, runtime);
}

} // namespace

void noteVoiceFile(int channel, const char *path)
{
    if (channel < 0 || channel >= kChannels || !path)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    tellTalks(secondsNow());
    g_files[static_cast<size_t>(channel)].assign(path, std::min<size_t>(std::strlen(path), 96u));
    ++g_voices[static_cast<size_t>(channel)];
    std::fprintf(stderr, "[lips] voice on channel %d: %s\n", channel, g_files[static_cast<size_t>(channel)].c_str());
}

void install(PS2Runtime &runtime)
{
    const char *wanted = std::getenv("RG_LIP_LOG");
    if (wanted && *wanted == '0')
    {
        return;
    }
    if (!rg::timing::hookFunction(runtime, kEventVoiceTick, &eventVoiceTick, g_tick) ||
        !rg::timing::hookFunction(runtime, kStreamGetChanPeakLevel, &streamGetChanPeakLevel, g_peak) ||
        !rg::timing::hookFunction(runtime, kObjRecGetLiveObject, &objRecGetLiveObject, g_object) ||
        !rg::timing::hookFunction(runtime, kTexAnimStartByName, &texAnimStartByName, g_start) ||
        !rg::timing::hookFunction(runtime, kTexAnimResetByName, &texAnimResetByName, g_reset))
    {
        std::fprintf(stderr, "[lips] the voice lines' mouths are not logged\n");
        return;
    }
    std::atexit(&tellAllTalks);
    std::fprintf(stderr, "[lips] each voice line's mouth is logged when the line ends, other talk's mouths "
                         "after a second of quiet\n");
}

} // namespace rg::lipsync
