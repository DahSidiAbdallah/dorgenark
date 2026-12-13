// The voice lines' mouths (src/lip_sync_logic.h).

#include "check.h"
#include "fake_ram.h"
#include "lip_sync_logic.h"

#include <cstring>
#include <string>

namespace
{
namespace logic = rg::lipsync::logic;

constexpr uint32_t kModel = 0x00100000u, kNode1 = 0x00100400u, kNode2 = 0x00100500u, kSeq1 = 0x00101000u,
                   kSeq2 = 0x00102000u, kNames = 0x00103000u;

void putText(FakeRam &ram, uint32_t address, const char *text)
{
    std::memcpy(ram.data() + address, text, std::strlen(text) + 1u);
}

// A model with two sequences: the first has "eye", the second "eye" and "mouth" (its
// second animation), whose current key is `current` and first key 0x00104000.
void model(FakeRam &ram, uint32_t current)
{
    putText(ram, kNames, "eye");
    putText(ram, kNames + 0x10u, "mouth");
    ram.put<uint32_t>(kModel + logic::kObjTexAnims, kNode1);
    ram.put<uint32_t>(kNode1, kNode2);
    ram.put<uint32_t>(kNode1 + logic::kNodeSequence, kSeq1);
    ram.put<uint32_t>(kNode2 + logic::kNodeSequence, kSeq2);
    ram.put<uint32_t>(kSeq1 + logic::kSeqCount, 1u);
    ram.put<uint32_t>(kSeq1 + logic::kSeqNames, kNames);
    ram.put<uint32_t>(kSeq2 + logic::kSeqCount, 2u);
    ram.put<uint32_t>(kSeq2 + logic::kSeqNames, kNames);
    ram.put<uint32_t>(kSeq2 + logic::kSeqNames + 4u, kNames + 0x10u);
    ram.put<uint32_t>(kSeq2 + logic::kSeqHead + 4u, 0x00104000u);
    ram.put<uint32_t>(kSeq2 + logic::kSeqCurrent + 4u, current);
}
} // namespace

TEST(lip_sync_mouth_found)
{
    FakeRam ram;
    model(ram, 0x00104000u);
    const logic::Mouth closed = logic::mouthOf(ram.data(), kModel, "mouth");
    CHECK(closed.found);
    CHECK(!closed.pastFirst);

    model(ram, 0x00104040u);
    const logic::Mouth open = logic::mouthOf(ram.data(), kModel, "mouth");
    CHECK(open.found);
    CHECK(open.pastFirst);
}

TEST(lip_sync_mouth_missing)
{
    FakeRam ram;
    model(ram, 0x00104000u);
    CHECK(!logic::mouthOf(ram.data(), kModel, "lips").found);
    CHECK(!logic::mouthOf(ram.data(), kModel, "").found);
    CHECK(!logic::mouthOf(ram.data(), 0u, "mouth").found);
    // A model with no texture animations at all.
    CHECK(!logic::mouthOf(ram.data(), 0x00200000u, "mouth").found);
    // A loop in the list ends at the bound.
    ram.put<uint32_t>(kNode2, kNode1);
    CHECK(!logic::mouthOf(ram.data(), kModel, "lips").found);
}

TEST(lip_sync_line_counts)
{
    logic::Line line;
    line.frame(400);
    line.frame(1000);
    line.frame(1001);
    line.frame(5000);
    CHECK_EQ(line.frames, 4);
    CHECK_EQ(line.loud, 2);
    CHECK_EQ(line.loudest, int32_t(5000));
}

TEST(lip_sync_summary)
{
    logic::Line line;
    line.file = "wav/ev/v0001.wav";
    line.speaker = 3;
    line.frames = 10;
    CHECK(logic::summary(1, line).find("NOT IN THE SCENE") != std::string::npos);

    line.model = 0x00123450u;
    line.mouth = "mouth";
    CHECK(logic::summary(1, line).find("NO MOUTH ANIMATION 'mouth'") != std::string::npos);

    line.found = true;
    line.loud = 4;
    line.loudest = 2500;
    line.moved = 3;
    const std::string text = logic::summary(2, line);
    CHECK(text.rfind("[lips] channel 2 wav/ev/v0001.wav: speaker 3, model 00123450, mouth 'mouth'", 0) == 0);
    CHECK(text.find("loud on 4 (loudest 2500") != std::string::npos);
    CHECK(text.find("mouth open on 3") != std::string::npos);
    CHECK(text.find("missing") == std::string::npos);
}

TEST(lip_sync_mouth_names)
{
    FakeRam ram;
    // "kuchi pak" in Shift-JIS, and an expression's in front of it.
    const uint8_t pak[] = {0x8Cu, 0xFBu, 0x83u, 0x70u, 0x83u, 0x4Eu, 0x00u};
    const uint8_t smile[] = {0x8Fu, 0xCEu, 0x8Cu, 0xFBu, 0x83u, 0x70u, 0x83u, 0x4Eu, 0x00u};
    std::memcpy(ram.data() + 0x1000u, pak, sizeof pak);
    std::memcpy(ram.data() + 0x1100u, smile, sizeof smile);
    putText(ram, 0x1200u, "eye");
    // Only the pak bytes, and "pak" in the middle.
    std::memcpy(ram.data() + 0x1300u, pak + 2, 5u);
    const uint8_t middle[] = {0x83u, 0x70u, 0x83u, 0x4Eu, 0x41u, 0x00u};
    std::memcpy(ram.data() + 0x1400u, middle, sizeof middle);
    CHECK(logic::isMouthName(ram.data(), 0x1000u));
    CHECK(logic::isMouthName(ram.data(), 0x1100u));
    CHECK(logic::isMouthName(ram.data(), 0x1300u));
    CHECK(!logic::isMouthName(ram.data(), 0x1200u));
    CHECK(!logic::isMouthName(ram.data(), 0x1400u));
    CHECK(!logic::isMouthName(ram.data(), 0u));
    CHECK(!logic::isMouthName(ram.data(), 0x1FFFFFFCu));
    // Seen through the kernel segment, as a guest pointer.
    CHECK(logic::isMouthName(ram.data(), 0x80001000u));
}

TEST(lip_sync_talks_end_after_quiet)
{
    logic::Talks talks;
    logic::Mouth open;
    open.found = true;
    open.pastFirst = true;
    logic::Mouth closed;
    closed.found = true;
    std::string ended;
    talks.note(0x00321300u, 0x01313540u, "mouth", closed, true, 10.0, ended);
    talks.note(0x00321300u, 0x01313540u, "mouth", open, true, 10.1, ended);
    talks.note(0x00321300u, 0x01313540u, "mouth", closed, false, 10.2, ended);
    CHECK(ended.empty());
    CHECK_EQ(talks.size(), size_t(1));
    // Another speaker in the same talk.
    talks.note(0x00321300u, 0x01200540u, "mouth", open, true, 10.5, ended);
    CHECK_EQ(talks.size(), size_t(2));
    talks.due(11.1, ended);
    CHECK(ended.empty());
    talks.due(11.2, ended);
    CHECK_EQ(ended, std::string("[lips] talk mouth (from 00321300): model 01313540, mouth 'mouth'; started 2 times, "
                                "reset 1 times, mouth open on 1\n"));
    CHECK_EQ(talks.size(), size_t(1));
    ended.clear();
    talks.due(-1.0, ended);
    CHECK_EQ(ended, std::string("[lips] talk mouth (from 00321300): model 01200540, mouth 'mouth'; started 1 times, "
                                "reset 0 times, mouth open on 1\n"));
    CHECK_EQ(talks.size(), size_t(0));
}

TEST(lip_sync_talks_no_mouth_and_room)
{
    logic::Talks talks;
    logic::Mouth none;
    std::string ended;
    for (uint32_t i = 0u; i < logic::kMaxTalks; ++i)
    {
        talks.note(0x00321300u, 0x01000000u + i, "lips", none, i % 2u == 0u, 1.0, ended);
    }
    CHECK(ended.empty());
    // One more pushes the oldest out, told at once.
    talks.note(0x00321300u, 0x02000000u, "lips", none, true, 1.1, ended);
    CHECK_EQ(ended, std::string("[lips] talk mouth (from 00321300): model 01000000 has NO MOUTH ANIMATION 'lips'; "
                                "started 1 times, reset 0 times\n"));
    CHECK_EQ(talks.size(), logic::kMaxTalks);
}
