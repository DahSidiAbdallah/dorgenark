#pragma once

// What the game draws as it draws the place, stiff and with its light painted on, but that moves:
// a sword on a back, a gun in a hand, a robot's plates (Rogue Galaxy: added). They are part of
// whoever carries them, and get none of the grain and bumps of walls. Nothing of the game says
// which is which, so it is told by the same shape turning up a little beside where it just was,
// again and again: even someone standing still breathes. Once told it stays told.

#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace dq8::gfx::native::logic
{

class Carried
{
public:
    static constexpr uint32_t kMoves = 6u;      // steps one after another, before it is told
    static constexpr uint64_t kBetween = 8u;    // frames between two steps, at most
    static constexpr size_t kMostPoses = 24u;   // a shape in more places at once is a fence or a brick

    // `shape` drawn at `model` (row vectors) in this frame: whether it is carried.
    bool see(uint64_t shape, const float model[16], uint64_t frame)
    {
        if (model[0] == 1.0f && model[5] == 1.0f && model[10] == 1.0f) // as the place itself lies
            return false;
        Shape &s = m_shapes[shape];
        s.last = frame;
        if (s.moves >= kMoves)
            return true;
        if (s.many)
            return false;
        for (Pose &p : s.poses)
            if (std::memcmp(p.model, model, sizeof(p.model)) == 0)
            {
                p.frame = frame;
                return false;
            }
        for (Pose &p : s.poses)
            if (p.frame < frame && p.frame + kBetween >= frame && beside(p.model, model))
            {
                std::memcpy(p.model, model, sizeof(p.model));
                p.frame = frame;
                s.moves = s.moved + kBetween >= frame ? s.moves + 1u : 1u;
                s.moved = frame;
                return s.moves >= kMoves;
            }
        for (Pose &p : s.poses)
            if (p.frame + 600u < frame)
            {
                std::memcpy(p.model, model, sizeof(p.model));
                p.frame = frame;
                return false;
            }
        s.many = s.poses.size() >= kMostPoses;
        if (!s.many)
        {
            s.poses.emplace_back();
            std::memcpy(s.poses.back().model, model, sizeof(Pose::model));
            s.poses.back().frame = frame;
        }
        return false;
    }

    void sweep(uint64_t frame)
    {
        for (auto it = m_shapes.begin(); it != m_shapes.end();)
            it = it->second.last + 1800u < frame ? m_shapes.erase(it) : std::next(it);
    }
    void clear() { m_shapes.clear(); }

private:
    struct Pose
    {
        float model[16];
        uint64_t frame;
    };
    struct Shape
    {
        std::vector<Pose> poses;
        uint64_t last = 0u, moved = 0u;
        uint32_t moves = 0u;
        bool many = false;
    };
    // One step away: 2 m, and turned by less than half a right angle.
    static bool beside(const float a[16], const float b[16])
    {
        if (!(std::hypot(a[12] - b[12], a[13] - b[13], a[14] - b[14]) < 40.0f))
            return false;
        for (int r = 0; r < 3; ++r)
        {
            const float *p = a + r * 4, *q = b + r * 4;
            const float by = std::hypot(p[0] - q[0], p[1] - q[1], p[2] - q[2]);
            if (!(by < 0.7f * std::hypot(p[0], p[1], p[2]) + 1.0e-6f))
                return false;
        }
        return true;
    }
    std::unordered_map<uint64_t, Shape> m_shapes;
};

} // namespace dq8::gfx::native::logic
