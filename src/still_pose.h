#pragma once
// Whether a model's bones have stood still for a few lists. The sun's memory of a place keeps the
// shadow of what stands still (native_meshes.cpp keepStanding), from its corners where the bones
// put them: a sign or a closed door is moved by the processor then, as before, and the GPU moves
// what is alive (vif1_thread.cpp drawKept).

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace rg::pieces
{
class StillPoses
{
public:
    // Lists it holds one pose for before it stands still. A figure's own steps are 30 a second,
    // so two lists may well show the same one.
    static constexpr uint32_t kStill = 5u;

    // `pose` seen in list number `list`: the same answer all through a list. A model drawn in
    // several places at once has a pose for each.
    bool still(uint64_t pose, uint64_t list)
    {
        Seen *oldest = m_seen;
        for (Seen &s : m_seen)
        {
            if (s.times != 0u && s.pose == pose)
            {
                if (s.list != list)
                {
                    s.times = list - s.list <= 8u ? s.times + (s.times < kStill) : 1u; // a frame may take several lists
                    s.list = list;
                }
                return s.times >= kStill;
            }
            if (s.times == 0u ? oldest->times != 0u : oldest->times != 0u && s.list < oldest->list)
                oldest = &s;
        }
        *oldest = {pose, list, 1u};
        return false;
    }

    static uint64_t mix(uint64_t pose, const uint8_t *data, size_t bytes)
    {
        for (size_t at = 0; at + 8u <= bytes; at += 8u)
        {
            uint64_t word;
            std::memcpy(&word, data + at, 8u);
            pose = (pose ^ word) * 0x9E3779B97F4A7C15ull;
            pose ^= pose >> 32;
        }
        return pose;
    }

private:
    struct Seen
    {
        uint64_t pose = 0, list = 0;
        uint32_t times = 0;
    };
    Seen m_seen[6];
};
} // namespace rg::pieces
