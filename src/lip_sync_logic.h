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
#include <cstring>
#include <string>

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
// A sequence (TexAnimSeqFindByName, TexAnimSeqReset, TexAnimSeqUpdate): its count at +0,
// then 48 words each of active flags (+0x4), first keys (+0xC4), current keys (+0x184),
// names (+0x244) and clocks (+0x304, a float: the time on the current key, which
// TexAnimSeqUpdate moves on by its step while the animation is active).
constexpr uint32_t kSeqCount = 0x0u;
constexpr uint32_t kSeqActive = 0x4u;
constexpr uint32_t kSeqHead = 0xC4u;
constexpr uint32_t kSeqCurrent = 0x184u;
constexpr uint32_t kSeqNames = 0x244u;
constexpr uint32_t kSeqClock = 0x304u;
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

// Every mouth animation's name ends in "pak" (Shift-JIS "\x83\x70\x83\x4E", the sound of a
// moving mouth): an expression's mouth has the expression's name in front ('???p?N' is the
// plain one as readText shows it).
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

struct Mouth
{
    // The model has an animation of that name (the game's search: the first sequence that
    // has it).
    bool found = false;
    // It is past its first picture: the mouth has moved since its last reset.
    bool pastFirst = false;
    // Its current key and its clock, when found.
    uint32_t current = 0u;
    float clock = 0.0f;
    // Another mouth animation of the model running (active) at the same time, by name: a
    // face that moves one mouth while another is shown.
    std::string other;
};

inline Mouth mouthOf(const uint8_t *rdram, uint32_t object, const std::string &name)
{
    Mouth mouth;
    uint32_t node = 0u;
    if (object == 0u || name.empty() || !readWord(rdram, object + kObjTexAnims, node))
    {
        return mouth;
    }
    // The game's search stops at the first sequence that has the name; the look for another
    // mouth goes through them all.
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
                if (!readWord(rdram, sequence + kSeqNames + 4u * i, text) || text == 0u)
                {
                    continue;
                }
                const std::string here = readText(rdram, text, 63u);
                if (here == name)
                {
                    if (mouth.found)
                    {
                        continue;
                    }
                    uint32_t head = 0u, current = 0u, clock = 0u;
                    mouth.found = true;
                    if (readWord(rdram, sequence + kSeqHead + 4u * i, head) &&
                        readWord(rdram, sequence + kSeqCurrent + 4u * i, current))
                    {
                        mouth.current = current;
                        mouth.pastFirst = current != head;
                    }
                    if (readWord(rdram, sequence + kSeqClock + 4u * i, clock))
                    {
                        std::memcpy(&mouth.clock, &clock, sizeof clock);
                    }
                    continue;
                }
                uint32_t active = 0u;
                if (mouth.other.empty() && readWord(rdram, sequence + kSeqActive + 4u * i, active) &&
                    active != 0u && isMouthName(rdram, text))
                {
                    mouth.other = here;
                }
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
    // A still mouth inside a line: the loud frames in a row on its first picture, the most
    // of them, and the loud frames its clock stood still on (an animation that runs moves
    // its clock on every frame, or moves to its next picture; a picture the data holds for
    // good, or the game's pause, also stops it).
    int stillRun = 0;
    int longestStill = 0;
    int clockStopped = 0;
    std::string other;      // another mouth running on the model while this one moved

    // A frame: the peak read, then the model looked up, then the mouth (mouthSeen).
    void frame(int32_t peak)
    {
        ++frames;
        loudest = std::max(loudest, peak);
        loudNow_ = peak > kLoud;
        if (loudNow_)
        {
            ++loud;
        }
    }

    // The mouth as the frame's start (loud) or reset (quiet) found it.
    void mouthSeen(const Mouth &seen)
    {
        if (!seen.found)
        {
            stillRun = 0;
            before_ = false;
            return;
        }
        if (seen.pastFirst)
        {
            ++moved;
        }
        if (loudNow_ && !seen.pastFirst)
        {
            longestStill = std::max(longestStill, ++stillRun);
        }
        else
        {
            stillRun = 0;
        }
        // Started on the frame before too: it was running since, and its clock moved.
        if (loudNow_ && before_ && seen.current == currentBefore_ && !(seen.clock > clockBefore_))
        {
            ++clockStopped;
        }
        before_ = loudNow_;
        currentBefore_ = seen.current;
        clockBefore_ = seen.clock;
        if (other.empty() && loudNow_)
        {
            other = seen.other;
        }
    }

  private:
    bool loudNow_ = false;
    bool before_ = false; // the frame before started the mouth
    uint32_t currentBefore_ = 0u;
    float clockBefore_ = 0.0f;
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
    std::string extra;
    if (line.missing > 0 && line.model != 0u)
    {
        extra = ", speaker missing on " + std::to_string(line.missing);
    }
    if (line.found)
    {
        extra += ", longest still while loud " + std::to_string(line.longestStill) + " frames";
        if (line.clockStopped > 0)
        {
            extra += ", ITS CLOCK STOOD STILL on " + std::to_string(line.clockStopped);
        }
        if (!line.other.empty())
        {
            extra += ", ANOTHER MOUTH '" + line.other + "' RAN TOO";
        }
    }
    char text[640];
    std::snprintf(text, sizeof text,
                  "[lips] channel %d %s: %s; %d frames, loud on %d (loudest %d, the mouth moves above %d), mouth "
                  "open on %d%s",
                  channel, line.file.empty() ? "(file not seen)" : line.file.c_str(), speaker, line.frames, line.loud,
                  line.loudest, kLoud, line.moved, extra.c_str());
    return text;
}

} // namespace rg::lipsync::logic
