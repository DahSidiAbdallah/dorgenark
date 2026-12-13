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
