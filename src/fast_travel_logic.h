#pragma once

#include <cstdint>

// The full map's choices that need no game: whether the transporter picker opens, and
// whether the map is shortened for the window under it.
namespace rg::fasttravel::logic
{

// The picker opens on the full map only with fast travel on and the party on a transporter
// (`activePoint` the one it stands on, -1 for none). Otherwise the map is the game's own,
// with the quarries' line under it.
inline bool pickerOpens(bool fastTravel, int32_t activePoint)
{
    return fastTravel && activePoint >= 0;
}

// The full map is shortened for the window under it: the picker's, with fast travel on, or
// the quarries' line, when the area has quarries to hunt. Otherwise the game's own height.
inline bool shortenFullMap(bool fastTravel, bool quarriesHere)
{
    return fastTravel || quarriesHere;
}

} // namespace rg::fasttravel::logic
