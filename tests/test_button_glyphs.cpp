// The button prompts' bookkeeping (src/button_glyphs_logic.h).

#include "check.h"
#include "button_glyphs_logic.h"

#include <cmath>
#include <set>
#include <vector>
#include <string>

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

// CSM2 pictures keep their CLUT in order; the TIM2 header's CLUT type says which.
TEST(buttons_clut_order_csm2_is_in_order)
{
    for (int i = 0; i < 256; ++i)
        CHECK_EQ(logic::clutEntry(i, false), i);
    CHECK_EQ(logic::clutEntry(8, true), 16);
    CHECK(logic::clutIsCsm1(0x00));
    CHECK(logic::clutIsCsm1(0x03));
    CHECK(!logic::clutIsCsm1(0x80));
    CHECK(!logic::clutIsCsm1(0x83));
}

// A button of the other shape (LB bound to Cross's circle, A to L1's plate) shows as a key
// with its name, not as the PlayStation's.
TEST(buttons_other_shape_drawn_as_named_key)
{
    CHECK(logic::cellLook(Glyph::A, true) == logic::CellLook::Glyph);
    CHECK(logic::cellLook(Glyph::LB, false) == logic::CellLook::Glyph);
    CHECK(logic::cellLook(Glyph::LB, true) == logic::CellLook::Key);
    CHECK(logic::cellLook(Glyph::RT, true) == logic::CellLook::Key);
    CHECK(logic::cellLook(Glyph::A, false) == logic::CellLook::Key);
    CHECK(logic::cellLook(Glyph::Y, false) == logic::CellLook::Key);
    CHECK(logic::cellLook(Glyph::Key, true) == logic::CellLook::Key);
    CHECK(logic::cellLook(Glyph::Key, false) == logic::CellLook::Key);
    CHECK(logic::cellLook(Glyph::PlayStation, true) == logic::CellLook::Leave);
    CHECK(logic::cellLook(Glyph::PlayStation, false) == logic::CellLook::Leave);
    CHECK(logic::cellLook(Glyph::Menu, true) == logic::CellLook::Glyph);
    CHECK(logic::cellLook(Glyph::Menu, false) == logic::CellLook::Leave);
    CHECK(std::string(logic::glyphName(Glyph::LB).data()) == "LB");
    CHECK(std::string(logic::glyphName(Glyph::A).data()) == "A");
    CHECK(logic::glyphName(Glyph::Menu)[0] == 0);
    // Every label fits a key's three letters and ends in a zero.
    for (Glyph g : kAll)
        CHECK(logic::glyphName(g)[3] == 0);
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

namespace
{
// A picture with the PlayStation's cross drawn at (cx, cy): 0 the background (dark blue), 1
// the circle's grey, 2 the X's blue, stored in the order asked for.
std::vector<uint8_t> pictureWithCross(int width, int height, int cx, int cy, bool linear)
{
    std::vector<uint8_t> pixels(size_t(width) * height, 0u);
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 20; ++x)
        {
            const double dx = x - 9.5, dy = y - 9.5;
            uint8_t value = 0u;
            if (dx * dx + dy * dy <= 9.6 * 9.6)
                value = 1u;
            if ((std::abs(dx - dy) < 1.6 || std::abs(dx + dy) < 1.6) && dx * dx + dy * dy <= 7.5 * 7.5)
                value = 2u;
            if (x == 0 || x == 19 || y == 0 || y == 19)
                value = value == 2u ? 1u : value;
            pixels[logic::pixelIndex(cx + x, cy + y, width, linear)] = value;
        }
    return pixels;
}
logic::Rgb8 colourOf(uint8_t value)
{
    switch (value)
    {
    case 1: return {72, 72, 72};
    case 2: return {121, 162, 251};
    default: return {20, 30, 49};
    }
}
} // namespace

TEST(buttons_cross_found_wherever_it_is)
{
    for (const bool linear : {false, true})
    {
        const std::vector<uint8_t> pixels = pictureWithCross(256, 64, 117, 23, linear);
        const logic::CrossFound found = logic::findCross(256, 64, [&](uint32_t i) { return colourOf(pixels[i]); });
        CHECK_EQ(found.x, 117);
        CHECK_EQ(found.y, 23);
        CHECK(found.linear == linear);
        CHECK(found.likeness > 0);
    }
}

TEST(buttons_cross_not_found_where_there_is_none)
{
    std::vector<uint8_t> pixels(size_t(256) * 64, 1u); // all grey
    for (size_t i = 0; i < pixels.size(); i += 7)
        pixels[i] = 2u; // and blue speckles
    const logic::CrossFound found = logic::findCross(256, 64, [&](uint32_t i) { return colourOf(pixels[i]); });
    CHECK_EQ(found.likeness, 0);
    CHECK_EQ(found.x, -1);
}

// Exchange Points kept the PlayStation's cross: its pictures were looked for by names the disc
// does not have. A picture of the same name and another size (the Japanese circle's) is not one.
TEST(buttons_cross_pictures_by_the_disc_s_names)
{
    const logic::CrossPicture *line = logic::crossPicture("Sys_03", 256, 64);
    CHECK(line && line->crossX == 104 && line->crossY == 6);
    const logic::CrossPicture *sheet = logic::crossPicture("BR_01a", 256, 256);
    CHECK(sheet && sheet->crossX == 1 && sheet->crossY == 85);
    CHECK(!logic::crossPicture("BR_01a", 256, 128));
    CHECK(!logic::crossPicture("tp_rslt_1", 256, 64));
}

TEST(buttons_cross_colours)
{
    CHECK(logic::crossBlue({121, 162, 251}));
    CHECK(!logic::crossBlue({72, 72, 72}));
    CHECK(logic::crossGrey({72, 72, 72}));
    CHECK(!logic::crossGrey({20, 30, 49}));
    CHECK(!logic::crossGrey({206, 206, 206}));
}
