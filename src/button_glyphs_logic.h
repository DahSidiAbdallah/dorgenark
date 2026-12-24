#pragma once

// The button prompts' bookkeeping on plain numbers alone: the buttons' looks packed in one
// word, where a pixel of the special characters' picture is as the GS stores it, and the
// CLUT's order. No game calls and no framework, so tests/ runs them. button_glyphs.cpp is
// the game's side.

#include <cstring>
#include <cstddef>
#include <cstdint>

#include "button_glyphs.h"

namespace rg::buttons::logic
{

// Every button's look in one word, 4 bits each, Cross first (the game thread reads it
// whole while the settings change it).
inline uint32_t pack(const Glyphs &glyphs)
{
    uint32_t packed = 0u;
    for (size_t i = 0; i < kButtons; ++i)
    {
        packed |= static_cast<uint32_t>(glyphs[i]) << (i * 4u);
    }
    return packed;
}

inline Glyph glyphAt(uint32_t packed, size_t i)
{
    return static_cast<Glyph>((packed >> (i * 4u)) & 0xFu);
}

// Where pixel (x, y) of a PSMT8 picture `width` wide stored in the GS's order is (the
// special characters' picture is 256 wide).
inline uint32_t swizzled(int x, int y, int width = 256)
{
    const int block = (y & ~0xF) * width + (x & ~0xF) * 2;
    const int swap = (((y + 2) >> 2) & 1) * 4;
    const int row = (((y & ~3) >> 1) + (y & 1)) & 7;
    const int column = row * width * 2 + ((x + swap) & 7) * 4;
    const int byte = ((y >> 1) & 1) + ((x >> 2) & 2);
    return static_cast<uint32_t>(block + column + byte);
}

// Where pixel (x, y) of an 8-bit picture `width` wide is: in the GS's PSMT8 order, or row
// by row.
inline uint32_t pixelIndex(int x, int y, int width, bool linear)
{
    return linear ? static_cast<uint32_t>(y * width + x) : swizzled(x, y, width);
}

struct Rgb8
{
    uint8_t r, g, b;
};

// The PlayStation's cross as the game draws it in its pictures: an X of blue in a grey circle.
inline bool crossBlue(Rgb8 c)
{
    return c.b > c.r + 50 && c.b > c.g + 30;
}
inline bool crossGrey(Rgb8 c)
{
    const auto apart = [](int a, int b) { return a > b ? a - b : b - a; };
    return apart(c.r, c.g) < 24 && apart(c.g, c.b) < 24 && c.r > 30 && c.r < 160;
}

// How much a 20x20 cell at (x, y) looks like that cross: its centre blue, the X's four arms
// blue, the circle's face grey between them and at the cell's edge no blue. 0 when it is not
// one; otherwise higher the surer.
template <class Colour> int crossLikeness(Colour colour, int x, int y)
{
    const auto blue = [&](int dx, int dy) { return crossBlue(colour(x + dx, y + dy)) ? 1 : 0; };
    const auto grey = [&](int dx, int dy) { return crossGrey(colour(x + dx, y + dy)) ? 1 : 0; };
    const int centre = blue(9, 9) + blue(10, 9) + blue(9, 10) + blue(10, 10);
    const int arms = blue(5, 5) + blue(14, 5) + blue(5, 14) + blue(14, 14) + blue(6, 6) + blue(13, 6) + blue(6, 13) + blue(13, 13);
    const int face = grey(9, 4) + grey(4, 9) + grey(15, 9) + grey(9, 15) + grey(10, 4) + grey(4, 10) + grey(15, 10) + grey(10, 15);
    const int edge = 4 - (blue(0, 9) + blue(19, 9) + blue(9, 0) + blue(9, 19));
    if (centre < 3 || arms < 6 || face < 6 || edge < 4)
    {
        return 0;
    }
    // Of the cells a step or two apart that pass, the one where it is drawn: its blue and its
    // grey alike mirrored across both middles.
    int mirrored = 0;
    for (int dy = 0; dy < 10; ++dy)
    {
        for (int dx = 0; dx < 10; ++dx)
        {
            const int a = blue(dx, dy) * 2 + grey(dx, dy), b = blue(19 - dx, dy) * 2 + grey(19 - dx, dy);
            const int c = blue(dx, 19 - dy) * 2 + grey(dx, 19 - dy), d = blue(19 - dx, 19 - dy) * 2 + grey(19 - dx, 19 - dy);
            mirrored += (a == b) + (a == c) + (a == d);
        }
    }
    return (centre + arms + face + edge) * 1000 + mirrored;
}

struct CrossFound
{
    int x = -1, y = -1;
    bool linear = false;
    int likeness = 0;
};

// The cross in a picture `width` by `height` wherever it is, in either order of its pixels:
// `colour(index)` gives the colour of the pixel stored at `index`. The surest of them.
template <class Colour> CrossFound findCross(int width, int height, Colour colour)
{
    CrossFound best;
    for (const bool linear : {false, true})
    {
        const auto at = [&](int px, int py) { return colour(pixelIndex(px, py, width, linear)); };
        for (int y = 0; y + 20 <= height; ++y)
        {
            for (int x = 0; x + 20 <= width; ++x)
            {
                const int likeness = crossLikeness(at, x, y);
                if (likeness > best.likeness)
                {
                    best = {x, y, linear, likeness};
                }
            }
        }
    }
    return best;
}

// A picture with the PlayStation's cross in it, as menu\\rc\\transport_menu_rc_en.pac has them
// (tp_menu_rslt_EN.img): its name, its size, the corner of the cross's 20x20 circle and the
// FNV-1a of the circle's indices, row by row.
struct CrossPicture
{
    const char *name;
    int width, height;
    int crossX, crossY;
    uint64_t hash;
};
constexpr CrossPicture kCrossPictures[] = {
    {"Sys_03", 256, 64, 104, 6, 0x61C7E275F7A09A49ull},  // "Press X button"
    {"BR_01a", 256, 256, 1, 85, 0x07BEC99B9EDD0C6Aull}, // the screen's icons (the main menu's bounties have it too)
};

// The one of them a picture may be, by its name and size; null for any other.
inline const CrossPicture *crossPicture(const char *name, int width, int height)
{
    for (const CrossPicture &known : kCrossPictures)
    {
        if (std::strcmp(name, known.name) == 0 && known.width == width && known.height == height)
        {
            return &known;
        }
    }
    return nullptr;
}

// The CLUT position of colour `index`. CSM1 keeps a CLUT's entries 8-15 and 16-23 of every 32
// swapped; CSM2 (the TIM2's CLUT type bit 0x80) keeps them in order.
inline int clutEntry(int index, bool csm1 = true)
{
    if (!csm1)
    {
        return index;
    }
    const int row = index & 31;
    if (row >= 8 && row < 16)
    {
        return index + 8;
    }
    if (row >= 16 && row < 24)
    {
        return index - 8;
    }
    return index;
}

// The TIM2 CLUT type's bit for CSM2 (entries in order); clear for CSM1.
constexpr uint8_t kClutCsm2 = 0x80u;

// Whether a TIM2 picture header's CLUT type (+0x12) says CSM1.
inline bool clutIsCsm1(uint8_t clutType)
{
    return (clutType & kClutCsm2) == 0u;
}

// Drawn in a circle cell (A, B, X, Y, a key's label, Menu) or a plate cell (LB, RB, LT, RT).
inline bool faceGlyph(Glyph glyph)
{
    return glyph == Glyph::A || glyph == Glyph::B || glyph == Glyph::X || glyph == Glyph::Y || glyph == Glyph::Key ||
           glyph == Glyph::Menu;
}

inline bool plateGlyph(Glyph glyph)
{
    return glyph == Glyph::LB || glyph == Glyph::RB || glyph == Glyph::LT || glyph == Glyph::RT;
}

// The button's name as a key's label (A, LB...), for a cell of the other shape: a shoulder
// button bound to a face button's prompt, or the other way round, is drawn as a key with its
// name rather than left as the PlayStation's. Empty for any other glyph.
inline KeyLabel glyphName(Glyph glyph)
{
    switch (glyph)
    {
    case Glyph::A:
        return {'A', 0, 0, 0};
    case Glyph::B:
        return {'B', 0, 0, 0};
    case Glyph::X:
        return {'X', 0, 0, 0};
    case Glyph::Y:
        return {'Y', 0, 0, 0};
    case Glyph::LB:
        return {'L', 'B', 0, 0};
    case Glyph::RB:
        return {'R', 'B', 0, 0};
    case Glyph::LT:
        return {'L', 'T', 0, 0};
    case Glyph::RT:
        return {'R', 'T', 0, 0};
    default:
        return {};
    }
}

// How a button's cell is drawn: as the glyph itself (its shape fits the cell), as a key with
// a label (a key, or a button of the other shape), or left as the PlayStation's.
enum class CellLook : uint8_t
{
    Leave,
    Glyph,
    Key,
};

inline CellLook cellLook(Glyph glyph, bool faceCell)
{
    if (glyph == Glyph::Key)
    {
        return CellLook::Key;
    }
    if (faceCell ? faceGlyph(glyph) : plateGlyph(glyph))
    {
        return CellLook::Glyph;
    }
    return glyphName(glyph)[0] != 0 ? CellLook::Key : CellLook::Leave;
}

} // namespace rg::buttons::logic
