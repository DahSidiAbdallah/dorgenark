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

// CSM1 keeps a CLUT's entries 8-15 and 16-23 of every 32 swapped.
inline int clutEntry(int index)
{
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

} // namespace rg::buttons::logic
