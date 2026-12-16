#pragma once

#include <cstdint>

// "Nearer Lock-On" and the player's own choice. Pure: tests/test_save_marks.cpp.
namespace rg::lockon::logic
{

// The target the player went to with the buttons that go through the enemies
// (TargetMngCycleAndSetTarget): theirs until the lock leaves it.
class Chosen
{
public:
    void picked(int32_t id)
    {
        m_id = id;
    }

    // Asked each step with the id locked (-1: none): may the lock move to a nearer enemy?
    bool mayMove(int32_t locked)
    {
        if (locked != m_id)
            m_id = -1;
        return locked >= 0 && m_id < 0;
    }

private:
    int32_t m_id = -1;
};

} // namespace rg::lockon::logic
