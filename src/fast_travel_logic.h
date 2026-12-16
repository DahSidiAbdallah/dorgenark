#pragma once

#include <cstdint>

// The full map's choices that need no game: whether the transporter picker opens.
namespace rg::fasttravel::logic
{

// The picker opens on the full map only with fast travel on and the party on a transporter
// (`activePoint` the one it stands on, -1 for none). Otherwise the map is the game's own,
// with the quarries' line over it.
inline bool pickerOpens(bool fastTravel, int32_t activePoint)
{
    return fastTravel && activePoint >= 0;
}

} // namespace rg::fasttravel::logic
