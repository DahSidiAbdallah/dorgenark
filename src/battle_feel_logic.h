#pragma once

// The rules of battle_feel.cpp, apart from the game so that they can be tested.
namespace rg::battlefeel::logic
{
// Whether the gun may cut into the running action, by its name in act.cfg. Each character's own
// attacks have plain names; what all share (guarding, lifting, carrying, throwing, being hit)
// starts with '#'. Only a swing is cut short: the gun used to go off right after a lift, and
// what was lifted fell down instead of being thrown.
inline bool gunCutsInto(char first)
{
    return first != '\0' && first != '#';
}
} // namespace rg::battlefeel::logic
