#pragma once

// The button prompts' bookkeeping on plain numbers alone: the buttons' looks packed in one
// word, where a pixel of the special characters' picture is as the GS stores it, and the
// CLUT's order. No game calls and no framework, so tests/ runs them. button_glyphs.cpp is
// the game's side.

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
