#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace rg::placescan::logic
{

// The map's objects the camera has not seen yet, shown to the renderer once each, a few at a time
// and the nearest to the leader first: a room's ceiling is known before anyone looks up at it, and
// what casts a shadow from behind the camera too. Objects are known by their address.
class Scan
{
public:
    static constexpr float kNear = 1600.0f;  // 80 m: further off nothing reaches the leader
    static constexpr float kAround = 200.0f; // over and about the leader: the roof's nine places
    static constexpr size_t kAtOnce = 16u;
    static constexpr size_t kArriving = 64u; // behind a black picture there is time for more
    static constexpr int kAgain = 45;
    static constexpr int kFrames = 20; // the renderer takes what stood still 4 looks, one in 4 frames

    void reset()
    {
        m_things.clear();
        m_shown.clear();
        m_passed.clear();
        m_pieces.clear();
        m_parts.clear();
        m_open = 0u;
        m_partsWait = false;
        m_begun = false;
    }

    void hurry(bool arriving) { m_atOnce = arriving ? kArriving : kAtOnce; }

    // The game leaves `object` out of this frame.
    void passed(uint32_t object) { m_passed.push_back(object); }
    // Whether it is to be drawn all the same.
    bool shows(uint32_t object) const { return m_shown.count(object) != 0u; }

    // Not shown yet, or being shown now: its piece of the map is wanted.
    bool wants(uint32_t object) const
    {
        const auto it = m_things.find(object);
        return it == m_things.end() || (it->second.solid && it->second.near && !it->second.done) || shows(object);
    }

    // The game leaves out a whole piece of the map (Salgin's cloths over the plaza are such a one)
    // before it asks of anything in it. Opened as long as something in it is wanted, and looked into
    // again every `kAgain` frames, as the leader moves.
    bool opens(uint32_t piece)
    {
        Piece &p = m_pieces[piece];
        return p.wanted || --p.rest <= 0;
    }
    void looked(uint32_t piece, bool wanted)
    {
        Piece &p = m_pieces[piece];
        p.wanted = wanted;
        p.rest = kAgain;
    }

    // An object of the map is being drawn: whether all its parts are to be, those outside the
    // picture too. So for kFrames frames when it is first drawn, kAtOnce objects at a time, and
    // again once the leader is far from where it was.
    bool opensParts(uint32_t object)
    {
        Parts &p = m_parts[object];
        if (shows(object) || p.left > 0)
        {
            if (p.left == 0)
                std::copy_n(m_leader, 3, p.at), p.known = true;
            return true;
        }
        if (p.known && std::hypot(p.at[0] - m_leader[0], p.at[2] - m_leader[2]) < kNear * 0.5f)
            return false;
        if (m_open >= m_atOnce)
        {
            m_partsWait = m_partsWait || !p.known;
            return false;
        }
        ++m_open;
        p.left = kFrames;
        p.known = true;
        std::copy_n(m_leader, 3, p.at);
        return true;
    }

    // Once a frame. `sphere(object, out)`: its middle and radius, false for none.
    template <typename Sphere> void plan(const float leader[3], Sphere sphere)
    {
        std::copy_n(leader, 3, m_leader);
        m_partsWaited = m_partsWait;
        m_partsWait = false;
        m_open = 0u;
        for (auto &[object, p] : m_parts)
            if (p.left > 0 && --p.left > 0)
                ++m_open;
        for (auto it = m_shown.begin(); it != m_shown.end();)
            it = --it->second <= 0 ? m_shown.erase(it) : std::next(it);
        m_waiting.clear();
        m_aroundWaits = false;
        for (auto &[object, p] : m_parts)
        {
            if (m_begun)
                break;
            float ball[4];
            if (!p.placed && sphere(object, ball))
                m_begun = std::hypot(ball[0] - leader[0], ball[2] - leader[2]) - ball[3] < kAround;
            p.placed = true;
        }
        for (const uint32_t object : m_passed)
        {
            const auto [it, fresh] = m_things.try_emplace(object);
            Thing &t = it->second;
            if (fresh)
                t.solid = sphere(object, t.ball);
            if (t.done || !t.solid)
                continue;
            const float off = std::max(0.0f, std::hypot(t.ball[0] - leader[0], t.ball[2] - leader[2]) - t.ball[3]);
            t.near = off <= kNear;
            if (!t.near)
                continue;
            m_begun = m_begun || off < kAround;
            m_waiting.emplace_back(off, object);
            m_aroundWaits = m_aroundWaits || off < kAround;
        }
        m_passed.clear();
        std::sort(m_waiting.begin(), m_waiting.end());
        for (const auto &[off, object] : m_waiting)
        {
            if (m_shown.size() >= m_atOnce)
                break;
            m_shown[object] = kFrames;
            m_things[object].done = true;
            m_around = off < kAround ? kFrames : m_around;
        }
        m_around = std::max(0, m_around - 1);
    }

    // Nothing over or about the leader is still to be shown, nor being shown.
    bool aroundKnown() const { return !m_aroundWaits && m_around == 0 && m_open == 0u && !m_partsWaited; }
    // Something about the leader is there since the last reset. Before that the place is loading,
    // and what is drawn is the one left behind.
    bool begun() const { return m_begun; }
    size_t waiting() const { return m_waiting.size(); }

private:
    struct Thing
    {
        float ball[4] = {};
        bool solid = false, done = false, near = false;
    };
    struct Piece
    {
        bool wanted = false;
        int rest = 0;
    };
    std::unordered_map<uint32_t, Piece> m_pieces;
    struct Parts
    {
        float at[3] = {};
        int left = 0;
        bool known = false, placed = false;
    };
    std::unordered_map<uint32_t, Parts> m_parts;
    float m_leader[3] = {};
    size_t m_open = 0u, m_atOnce = kAtOnce;
    bool m_partsWait = false, m_partsWaited = false, m_begun = false;
    std::unordered_map<uint32_t, Thing> m_things;
    std::unordered_map<uint32_t, int> m_shown; // and for how many frames more
    std::vector<uint32_t> m_passed;
    std::vector<std::pair<float, uint32_t>> m_waiting;
    int m_around = 0;
    bool m_aroundWaits = false;
};

// Arriving somewhere: the sun waits until what is around the leader is known, at least `kLeast`
// frames (as many as the renderer needs to remember a thing) and never longer than `kMost`.
struct Arrival
{
    static constexpr int kLeast = 20, kMost = 150, kLoading = 600;
    int left = 0, since = 0, loading = 0;
    void begin()
    {
        left = kMost;
        since = 0;
        loading = kLoading;
    }
    bool waits() const { return left > 0; }
    // True on the frame the wait ends. `begun`: the place is drawn; what it loads behind a black
    // picture does not count, for ten seconds at most.
    bool step(bool known, bool begun = true)
    {
        if (left == 0)
            return false;
        if (!begun && loading > 0)
        {
            --loading;
            return false;
        }
        --left;
        if (++since >= kLeast && known)
            left = 0;
        return left == 0;
    }
};

// The place's own ground was drawn under the leader: what is left of the place before may reach near
// them too. Where no ground is ever found (a grid, glass) `kMost` frames are enough.
struct Ground
{
    static constexpr int kMost = 150;
    int without = 0;
    void reset() { without = 0; }
    bool step(bool begun, bool known) { return begun && (known || ++without > kMost); }
};

// A transporter's whole trip: its leaving, the black loading, its arriving. No story scene, though
// one of the game's scenes plays all along: the leader stands there, and the place is looked at
// behind the black picture.
struct Trip
{
    bool on = false;
    // `transporter`: its own scene plays; `other`: another of an area's scripts; `scene`: any at all.
    bool step(bool transporter, bool other, bool scene) { return on = transporter || (on && scene && !other); }
};

} // namespace rg::placescan::logic
