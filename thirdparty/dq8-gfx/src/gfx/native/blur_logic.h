#pragma once

// Motion Blur (Rogue Galaxy: added; "motion_blur"): from where the camera looked a frame ago to
// where it looks now. A cut is no motion; and a view drawn twice (the game's step taking longer
// than a picture) keeps the motion it had, or the smear would come and go with every other frame.

#include <algorithm>
#include <cmath>

namespace dq8::gfx::native::logic
{

struct Seen
{
    float axes[9]; // right, down and ahead in the world
    float eye[3];
};

inline bool sameView(const Seen &a, const Seen &b)
{
    float off = 0.0f;
    for (int i = 0; i < 9; ++i)
        off = std::max(off, std::fabs(a.axes[i] - b.axes[i]));
    return off < 2.0e-5f && std::hypot(a.eye[0] - b.eye[0], a.eye[1] - b.eye[1], a.eye[2] - b.eye[2]) < 2.0e-3f;
}
inline bool cutBetween(const Seen &a, const Seen &b)
{
    const float ahead = a.axes[6] * b.axes[6] + a.axes[7] * b.axes[7] + a.axes[8] * b.axes[8];
    return ahead < 0.94f || std::hypot(a.eye[0] - b.eye[0], a.eye[1] - b.eye[1], a.eye[2] - b.eye[2]) > 60.0f;
}
// About how many pixels what is 10 m off goes, `focal` in pixels.
inline float sweep(const Seen &a, const Seen &b, float focal)
{
    const float turned = std::max({std::fabs(a.axes[6] - b.axes[6]), std::fabs(a.axes[7] - b.axes[7]), std::fabs(a.axes[8] - b.axes[8]), std::fabs(a.axes[0] - b.axes[0])});
    return focal * (turned + std::hypot(a.eye[0] - b.eye[0], a.eye[1] - b.eye[1], a.eye[2] - b.eye[2]) / 200.0f);
}

class BlurWay
{
public:
    // The view before this one, or none. `seconds` since the last call.
    const Seen *step(const Seen &now, float seconds)
    {
        const bool known = m_known;
        if (known && sameView(now, m_now))
        {
            m_waited += seconds;
            return m_moving && ++m_same <= 1 ? &m_before : (m_moving = false, nullptr);
        }
        const float since = seconds + m_waited;
        m_waited = 0.0f;
        m_same = 0;
        const Seen last = m_now;
        m_now = now;
        m_known = true;
        m_moving = known && since < 0.12f && !cutBetween(now, last);
        if (!m_moving)
            return nullptr;
        m_before = last;
        // As far as in a sixtieth of a second, however long the frame took; its length evened out.
        m_frame = m_frame <= 0.0f ? since : m_frame + (since - m_frame) * 0.1f;
        return &m_before;
    }
    float share() const { return std::clamp((1.0f / 60.0f) / std::max(m_frame, 1.0f / 240.0f), 0.25f, 1.5f); }

private:
    Seen m_now{}, m_before{};
    bool m_known = false, m_moving = false;
    int m_same = 0;
    float m_waited = 0.0f, m_frame = 0.0f;
};

} // namespace dq8::gfx::native::logic
