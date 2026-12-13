// The button prompts' bookkeeping (src/button_glyphs_logic.h).

#include "check.h"
#include "button_glyphs_logic.h"

#include <set>

namespace
{
namespace logic = rg::buttons::logic;
using rg::buttons::Glyph;
using rg::buttons::Glyphs;
using rg::buttons::kButtons;

const Glyph kAll[] = {Glyph::PlayStation, Glyph::A,  Glyph::B,  Glyph::X,   Glyph::Y,   Glyph::LB,
                      Glyph::RB,          Glyph::LT, Glyph::RT, Glyph::Key, Glyph::Menu};
} // namespace

TEST(buttons_every_look_fits_four_bits)
{
    for (Glyph g : kAll)
        CHECK(static_cast<unsigned>(g) < 16u);
    CHECK(kButtons * 4u <= 32u); // all eight in one word
}

TEST(buttons_pack_round_trip)
{
    const Glyphs xbox = {Glyph::A, Glyph::B, Glyph::X, Glyph::Y, Glyph::LB, Glyph::RB, Glyph::LT, Glyph::RT};
    const uint32_t packed = logic::pack(xbox);
    for (size_t i = 0; i < kButtons; ++i)
        CHECK(logic::glyphAt(packed, i) == xbox[i]);

    Glyphs playStation{};
    playStation.fill(Glyph::PlayStation);
    CHECK_EQ(logic::pack(playStation), 0u);

    Glyphs mixed = playStation;
    mixed[7] = Glyph::Menu;
    mixed[0] = Glyph::Key;
    const uint32_t m = logic::pack(mixed);
    CHECK(logic::glyphAt(m, 0) == Glyph::Key);
    CHECK(logic::glyphAt(m, 7) == Glyph::Menu);
    CHECK(logic::glyphAt(m, 3) == Glyph::PlayStation);
}

// Every pixel of the 256x256 picture lands on its own byte, inside the picture.
TEST(buttons_swizzle_is_one_to_one)
{
    constexpr int kSide = 256;
    std::vector<bool> used(kSide * kSide, false);
    bool inside = true, once = true;
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x)
        {
            const uint32_t at = logic::swizzled(x, y);
            if (at >= used.size())
            {
                inside = false;
                continue;
            }
            if (used[at])
                once = false;
            used[at] = true;
        }
    CHECK(inside);
    CHECK(once);
}

TEST(buttons_swizzle_known_places)
{
    CHECK_EQ(logic::swizzled(0, 0), 0u);
    // A 16x16 block takes 256 bytes; the next block across starts 32 bytes on in the row
    // of blocks (two blocks a 32-byte column pair), the next row of blocks 16 rows down.
    CHECK_EQ(logic::swizzled(16, 0), 32u);
    CHECK_EQ(logic::swizzled(0, 16), 16u * 256u);
}

TEST(buttons_clut_order_swaps_back)
{
    std::set<int> seen;
    for (int i = 0; i < 256; ++i)
    {
        const int e = logic::clutEntry(i);
        CHECK(e >= 0 && e < 256);
        CHECK_EQ(logic::clutEntry(e), i); // swapping twice is no swap
        seen.insert(e);
    }
    CHECK_EQ(seen.size(), size_t(256));
    CHECK_EQ(logic::clutEntry(7), 7);
    CHECK_EQ(logic::clutEntry(8), 16);
    CHECK_EQ(logic::clutEntry(16), 8);
    CHECK_EQ(logic::clutEntry(24), 24);
    CHECK_EQ(logic::clutEntry(40), 48);
}

TEST(buttons_circle_or_plate)
{
    for (Glyph g : kAll)
        CHECK(!(logic::faceGlyph(g) && logic::plateGlyph(g)));
    CHECK(logic::faceGlyph(Glyph::A));
    CHECK(logic::faceGlyph(Glyph::Menu));
    CHECK(logic::faceGlyph(Glyph::Key));
    CHECK(logic::plateGlyph(Glyph::LT));
    CHECK(!logic::faceGlyph(Glyph::PlayStation));
    CHECK(!logic::plateGlyph(Glyph::PlayStation));
}
