#pragma once

// The voice lines' mouths, on the game's memory alone: tests/ runs them. lip_sync.cpp is
// the game's side (the hooks, the log).
//
// How the game moves a mouth (EventVoiceTick, 0x24F720, every event frame): for each
// voice channel playing, it reads the channel's peak level (the loudest sample of the
// last piece of the voice sent to the sound chip, 0 to 32767, worked out on the EE by
// SoundStreamSlotSendToIopMaybe, 0x1BD760), finds the speaker's model by the line's cast
// id (ObjRecGetLiveObject, 0x1C4A90), and, above 1000, starts the model's texture
// animation named in the line (ModelObjTexAnimStartByName, 0x1AC590); at 1000 or below
// it resets it to its first picture (ModelObjTexAnimResetByName, 0x1AC510). A mouth that
// never moves is one of: the speaker's model not in the scene, no animation of that name
// on the model, or a voice too quiet to pass 1000.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

namespace rg::lipsync::logic
{

// The PS2's main memory, as the framework's PS2_RAM_SIZE (lip_sync.cpp checks).
constexpr uint32_t kRamSize = 32u * 1024u * 1024u;

// EventVoiceTick's line between a closed and a moving mouth.
constexpr int32_t kLoud = 1000;

// A model object's texture animations: a list (+0x220) of nodes, the next at +0, the
// sequence at +0x14 (ModelObjTexAnimStartByName).
constexpr uint32_t kObjTexAnims = 0x220u;
constexpr uint32_t kNodeSequence = 0x14u;
// A sequence (TexAnimSeqFindByName, TexAnimSeqReset): its count at +0, then 48 words
// each of active flags (+0x4), first keys (+0xC4), current keys (+0x184) and names
// (+0x244).
constexpr uint32_t kSeqCount = 0x0u;
constexpr uint32_t kSeqHead = 0xC4u;
constexpr uint32_t kSeqCurrent = 0x184u;
constexpr uint32_t kSeqNames = 0x244u;
constexpr uint32_t kSeqMax = 48u;
// A bound on the list, against garbage.
constexpr int kMaxNodes = 64;

inline bool readWord(const uint8_t *rdram, uint32_t address, uint32_t &out)
{
    address &= 0x1FFFFFFFu;
    if (address > kRamSize - 4u || (address & 3u) != 0u)
    {
        return false;
    }
    std::memcpy(&out, rdram + address, sizeof(out));
    return true;
}

// A guest string, at most `limit` letters, empty when the address is not in RAM.
inline std::string readText(const uint8_t *rdram, uint32_t address, size_t limit = 31u)
{
    std::string text;
    address &= 0x1FFFFFFFu;
    if (address == 0u || address >= kRamSize)
    {
        return text;
    }
    for (size_t i = 0; i < limit && address + i < kRamSize; ++i)
    {
        const char c = static_cast<char>(rdram[address + i]);
        if (c == '\0')
        {
            break;
        }
        text.push_back(c >= 32 && c < 127 ? c : '?');
    }
    return text;
}

struct Mouth
{
    // The model has an animation of that name (the game's search: the first sequence that
    // has it).
    bool found = false;
    // It is past its first picture: the mouth has moved since its last reset.
    bool pastFirst = false;
};

inline Mouth mouthOf(const uint8_t *rdram, uint32_t object, const std::string &name)
{
    Mouth mouth;
    uint32_t node = 0u;
    if (object == 0u || name.empty() || !readWord(rdram, object + kObjTexAnims, node))
    {
        return mouth;
    }
    for (int n = 0; node != 0u && n < kMaxNodes; ++n)
    {
        uint32_t sequence = 0u, count = 0u;
        if (readWord(rdram, node + kNodeSequence, sequence) && sequence != 0u &&
            readWord(rdram, sequence + kSeqCount, count))
        {
            count = std::min(count, kSeqMax);
            for (uint32_t i = 0u; i < count; ++i)
            {
                uint32_t text = 0u;
                if (!readWord(rdram, sequence + kSeqNames + 4u * i, text) || text == 0u ||
                    readText(rdram, text, 63u) != name)
                {
                    continue;
                }
                uint32_t head = 0u, current = 0u;
                mouth.found = true;
                mouth.pastFirst = readWord(rdram, sequence + kSeqHead + 4u * i, head) &&
                                  readWord(rdram, sequence + kSeqCurrent + 4u * i, current) && current != head;
                return mouth;
            }
        }
        if (!readWord(rdram, node, node))
        {
            break;
        }
    }
    return mouth;
}

// One voice line as EventVoiceTick saw it, frame by frame.
struct Line
{
    std::string file;       // the voice's file, when its start was seen
    int32_t speaker = -1;   // the line's cast id
    uint32_t model = 0u;    // the speaker's model, 0 when not in the scene
    std::string mouth;      // the animation's name
    bool found = false;     // that animation on the model
    int frames = 0;         // event frames it played
    int missing = 0;        // frames the speaker's model was not in the scene
    int loud = 0;           // frames above kLoud
    int moved = 0;          // frames the mouth was past its first picture
    int32_t loudest = 0;    // the loudest peak

    // A frame: the peak read, then the model looked up.
    void frame(int32_t peak)
    {
        ++frames;
        loudest = std::max(loudest, peak);
        if (peak > kLoud)
        {
            ++loud;
        }
    }
};

// The log's line for a voice line that ended.
inline std::string summary(int channel, const Line &line)
{
    char speaker[160];
    if (line.model == 0u)
    {
        std::snprintf(speaker, sizeof speaker, "speaker %d NOT IN THE SCENE (no mouth to move)", line.speaker);
    }
    else if (!line.found)
    {
        std::snprintf(speaker, sizeof speaker, "speaker %d, model %08X has NO MOUTH ANIMATION '%s'", line.speaker,
                      line.model, line.mouth.c_str());
    }
    else
    {
        std::snprintf(speaker, sizeof speaker, "speaker %d, model %08X, mouth '%s'", line.speaker, line.model,
                      line.mouth.c_str());
    }
    std::string missing;
    if (line.missing > 0 && line.model != 0u)
    {
        missing = ", speaker missing on " + std::to_string(line.missing);
    }
    char text[512];
    std::snprintf(text, sizeof text,
                  "[lips] channel %d %s: %s; %d frames, loud on %d (loudest %d, the mouth moves above %d), mouth "
                  "open on %d%s",
                  channel, line.file.empty() ? "(file not seen)" : line.file.c_str(), speaker, line.frames, line.loud,
                  line.loudest, kLoud, line.moved, missing.c_str());
    return text;
}

// --- Mouths moved outside the event voices --------------------------------------------
// The party's talk on the field and in dungeons (LiveTalkStep, 0x321240, among others)
// starts and resets mouths by name too, outside EventVoiceTick. Every mouth animation's
// name ends in "pak" (Shift-JIS "\x83\x70\x83\x4E", the sound of a moving mouth); the
// eyes' and the rest don't, and are left out.
inline bool isMouthName(const uint8_t *rdram, uint32_t address)
{
    static const uint8_t kPak[4] = {0x83u, 0x70u, 0x83u, 0x4Eu};
    address &= 0x1FFFFFFFu;
    if (address == 0u || address >= kRamSize)
    {
        return false;
    }
    size_t length = 0u;
    while (length < 64u && address + length < kRamSize && rdram[address + length] != 0u)
    {
        ++length;
    }
    return length >= 4u && address + length < kRamSize && rdram[address + length] == 0u &&
           std::memcmp(rdram + address + length - 4u, kPak, 4u) == 0;
}

// One mouth moved by one caller, from its first start or reset to a second of quiet.
struct Talk
{
    uint32_t from = 0u;   // the caller's return address
    uint32_t model = 0u;  // the model
    std::string mouth;    // the animation's name, as readText gives it
    bool found = false;   // that animation on the model
    int starts = 0;       // calls that start it (the voice loud)
    int resets = 0;       // calls that reset it (the voice quiet)
    int moved = 0;        // calls with the mouth past its first picture
    double last = 0.0;    // when it was last called, in seconds
};

// After this long with no call, a talk has ended.
constexpr double kTalkQuiet = 1.0;
// More talks at once than this are not kept (the oldest is told first).
constexpr size_t kMaxTalks = 8u;

inline std::string talkSummary(const Talk &talk)
{
    char text[400];
    if (!talk.found)
    {
        std::snprintf(text, sizeof text,
                      "[lips] talk mouth (from %08X): model %08X has NO MOUTH ANIMATION '%s'; started %d times, "
                      "reset %d times",
                      talk.from, talk.model, talk.mouth.c_str(), talk.starts, talk.resets);
    }
    else
    {
        std::snprintf(text, sizeof text,
                      "[lips] talk mouth (from %08X): model %08X, mouth '%s'; started %d times, reset %d times, "
                      "mouth open on %d",
                      talk.from, talk.model, talk.mouth.c_str(), talk.starts, talk.resets, talk.moved);
    }
    return text;
}

// The talks going on; each call is noted, and the ones that went quiet are told.
class Talks
{
  public:
    // A start (or reset) of `mouth` on `model` by `from` at `now` seconds; the talks that
    // ended (quiet for kTalkQuiet, or pushed out) come back in `ended`.
    void note(uint32_t from, uint32_t model, const std::string &name, const Mouth &mouth, bool start, double now,
              std::string &ended)
    {
        due(now, ended);
        Talk *talk = nullptr;
        for (Talk &t : talks_)
        {
            if (t.from == from && t.model == model && t.mouth == name)
            {
                talk = &t;
                break;
            }
        }
        if (!talk)
        {
            if (talks_.size() >= kMaxTalks)
            {
                ended += talkSummary(talks_.front()) + "\n";
                talks_.erase(talks_.begin());
            }
            talks_.push_back(Talk{});
            talk = &talks_.back();
            talk->from = from;
            talk->model = model;
            talk->mouth = name;
        }
        talk->found = talk->found || mouth.found;
        if (start)
        {
            ++talk->starts;
        }
        else
        {
            ++talk->resets;
        }
        if (mouth.pastFirst)
        {
            ++talk->moved;
        }
        talk->last = now;
    }

    // The talks quiet since kTalkQuiet before `now` (all of them when `now` is negative,
    // at the end), one log line each.
    void due(double now, std::string &ended)
    {
        for (size_t i = 0u; i < talks_.size();)
        {
            if (now < 0.0 || now - talks_[i].last >= kTalkQuiet)
            {
                ended += talkSummary(talks_[i]) + "\n";
                talks_.erase(talks_.begin() + static_cast<std::ptrdiff_t>(i));
            }
            else
            {
                ++i;
            }
        }
    }

    size_t size() const { return talks_.size(); }

  private:
    std::vector<Talk> talks_;
};

} // namespace rg::lipsync::logic
