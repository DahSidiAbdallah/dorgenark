#pragma once

// Items Never Run Out's rule on plain numbers, so tests/ runs it. keep_items.cpp is the
// game's side.

#include <cstdint>

namespace rg::keepitems::logic
{

// Whether ItemStackSetCount's new count stands. A count may always rise. It may fall only
// while one of the game's steps that moves or gives up an item runs (`moving`, how many of
// them are running): throwing one away, moving a stack between places, or the story taking
// one. Spending one (using it, selling it, building with it) keeps the count.
inline bool countStands(int16_t held, int16_t wanted, int moving)
{
    return wanted >= held || moving > 0;
}

} // namespace rg::keepitems::logic
