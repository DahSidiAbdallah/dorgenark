#pragma once
// The rules of the stutter catcher (stutter_watch.cpp): which frame is a
// stutter, what held it, and whether they come at a steady beat. No game in
// here, so tests/test_stutter.cpp checks them.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <deque>
#include <string>
#include <vector>

namespace rg::stutter::logic
{

// A frame well past the usual: a 33 ms one at 60 FPS, a 67 ms one at 30. Nothing under 25 ms is
// seen as one: while loading, frames of 2 ms come between ordinary ones.
inline bool isStutter(double ms, double usual)
{
    return usual > 0.0 && ms >= 25.0 && ms > usual * 1.6 && ms > usual + 8.0;
}

// The usual frame: the middle one of the last 31.
class Usual
{
public:
    double value() const
    {
        if (m_last.size() < 15u)
        {
            return 0.0;
        }
        std::vector<double> sorted(m_last.begin(), m_last.end());
        std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2u), sorted.end());
        return sorted[sorted.size() / 2u];
    }
    void push(double ms)
    {
        m_last.push_back(ms);
        if (m_last.size() > 31u)
        {
            m_last.pop_front();
        }
    }

private:
    std::deque<double> m_last;
};

// The part that held the frame, by its number in `ms`; the first one is the time no part names.
// `away`: the longest the loop was gone in no part at all, which is not the game being late but
// the PC giving the game no time. Returns -1 for that.
inline int cause(const std::vector<double> &ms, double away, double extra)
{
    if (ms.empty())
    {
        return 0;
    }
    if (away > extra * 0.6)
    {
        return -1;
    }
    size_t most = 0u;
    for (size_t i = 1u; i < ms.size(); ++i)
    {
        if (ms[i] > ms[most] || (most == 0u && ms[i] > extra * 0.5))
        {
            most = i;
        }
    }
    return static_cast<int>(most);
}

// Stutters at a steady beat: the times between the last ones alike, within a tenth.
class Rhythm
{
public:
    void push(double at)
    {
        if (m_any && at - m_last < 0.2)
        {
            return; // the same one's second frame
        }
        if (m_any)
        {
            const double gap = at - m_last;
            if (m_row > 0 && gap > m_beat * 0.9 && gap < m_beat * 1.1)
            {
                m_beat += (gap - m_beat) / static_cast<double>(++m_row);
            }
            else
            {
                m_beat = gap;
                m_row = 1;
            }
        }
        m_last = at;
        m_any = true;
    }
    // Four gaps alike make a beat.
    bool steady() const { return m_row >= 4; }
    double beat() const { return m_beat; }
    int row() const { return m_row; }

private:
    bool m_any = false;
    double m_last = 0.0, m_beat = 0.0;
    int m_row = 0;
};

inline std::string msText(double ms)
{
    char text[24];
    std::snprintf(text, sizeof(text), "%.1f ms", ms);
    return text;
}

inline std::string secondsText(double seconds)
{
    char text[24];
    std::snprintf(text, sizeof(text), "%.2f s", seconds);
    return text;
}

} // namespace rg::stutter::logic
