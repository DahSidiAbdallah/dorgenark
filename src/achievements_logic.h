#pragma once

#include <cstdint>
#include <limits>

// The part of the RetroAchievements pacing that needs no game.
namespace rg::achievements::logic
{

// The vsync count before the first frame: any real count is new.
constexpr uint64_t kNoFrameYet = std::numeric_limits<uint64_t>::max();

// Whether the game has reached a new vsync since `last`, the count seen last
// time, keeping the new one. The window is redrawn far more often than the game
// moves on (about every millisecond while it waits), and an achievement's
// checks count frames, so they run once per vsync, as on a PlayStation 2, and
// not at all while the game is paused.
inline bool takeNewFrame(uint64_t &last, uint64_t now)
{
    if (now == last)
    {
        return false;
    }
    last = now;
    return true;
}

} // namespace rg::achievements::logic
