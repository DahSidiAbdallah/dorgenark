#pragma once

// The allies' orders from the battlefield, on plain values so tests/ runs them.

#include <cstdint>

namespace rg::allyorders::logic
{

// With Guard held: the four directions give the game's four tactics, in the Tactics menu's
// numbers, and Sprint's button asks for healing.
constexpr uint32_t kUp = 1u, kRight = 2u, kDown = 4u, kLeft = 8u, kHeal = 16u;
constexpr int kSeparately = 0, kSameTarget = 1, kAllOut = 2, kStepBack = 3, kHealUp = 4;

constexpr int orderFor(uint32_t button)
{
    switch (button)
    {
    case kLeft: return kSeparately;
    case kRight: return kSameTarget;
    case kUp: return kAllOut;
    case kDown: return kStepBack;
    case kHeal: return kHealUp;
    default: return -1;
    }
}

// A button pressed while Guard is held is an order, and is kept from the game until it is
// released, even if Guard is let go first; one that was down before Guard stays the game's.
struct Chord
{
    uint32_t before = 0u;
    uint32_t ours = 0u;
};
struct Answer
{
    int order = -1;
    uint32_t hide = 0u;
};
inline Answer press(Chord &chord, bool active, bool guard, uint32_t held)
{
    Answer answer;
    chord.ours &= held;
    const uint32_t fresh = held & ~chord.before;
    if (active && guard && fresh != 0u)
    {
        chord.ours |= fresh;
        answer.order = orderFor(fresh & (~fresh + 1u));
    }
    chord.before = held;
    answer.hide = chord.ours;
    return answer;
}

// The HP an ally's script is told when it decides about healing: a quarter lower as a rule,
// so it heals at about 60%. Told to heal up, anyone who has lost over a tenth looks badly
// hurt, and whoever is nearly full looks whole, so nothing is wasted on them.
constexpr int toldHp(int hp, int most, bool healUp)
{
    if (hp <= 1)
    {
        return hp;
    }
    const bool whole = most > 0 && hp * 10 >= most * 9;
    const int told = !healUp ? hp * 3 / 4 : whole ? hp : hp * 45 / 100;
    return told > 1 ? told : 1;
}

} // namespace rg::allyorders::logic
