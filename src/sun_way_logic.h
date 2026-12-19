#pragma once

#include <cmath>

namespace rg::surfaces::logic
{

// The game's sun stands 5000 from the party's leader (SceneGetSunPos). The way to it, from the
// leader, is the game's own and the same wherever the camera is: true and `way` set when the sun
// is that far from the leader (within 50), false otherwise (no leader, or another sun).
inline bool sunWayFromLeader(const float sun[3], const float leader[3], float way[3])
{
    const float d[3] = {sun[0] - leader[0], sun[1] - leader[1], sun[2] - leader[2]};
    const float apart = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (!(std::fabs(apart - 5000.0f) < 50.0f))
        return false;
    for (int i = 0; i < 3; ++i)
        way[i] = d[i] / apart;
    return true;
}

} // namespace rg::surfaces::logic
