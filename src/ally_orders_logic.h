#pragma once

// The allies' orders from the battlefield and the first battles' tips, on plain values so
// tests/ runs them.

#include <cstdint>

namespace rg::allyorders::logic
{

// The game's four tactics, in the Tactics menu's order.
constexpr int kOrders = 4;

constexpr int nextOrder(int order)
{
    return order < 0 || order >= kOrders ? 0 : (order + 1) % kOrders;
}

// Down pressed while Guard is held gives the next order. That Down is kept from the game (it
// would let go of the lock-on) until it is released, even if Guard is let go first; a Down
// that began without Guard stays the game's.
struct Chord
{
    bool downBefore = false;
    bool ours = false;
};
struct Answer
{
    bool order = false;
    bool hideDown = false;
};
inline Answer press(Chord &chord, bool active, bool guard, bool down)
{
    Answer answer;
    if (!down)
    {
        chord.ours = false;
    }
    else if (!chord.downBefore && active && guard)
    {
        chord.ours = true;
        answer.order = true;
    }
    chord.downBefore = down;
    answer.hideDown = chord.ours;
    return answer;
}

// The first battles' tips, one a battle, in order, each once ever: the combos', then the
// orders'. `seen` has a bit for each shown. -1 when there is none to show.
constexpr int kTips = 5;
constexpr int kOrderTip = 4;
constexpr int nextTip(uint32_t seen, bool combos, bool allies)
{
    for (int tip = 0; tip < kTips; ++tip)
    {
        if ((seen >> tip) & 1u)
        {
            continue;
        }
        if (tip == kOrderTip ? allies : combos)
        {
            return tip;
        }
    }
    return -1;
}

} // namespace rg::allyorders::logic
