#pragma once

#include <cstdint>

class PS2Runtime;

// Battle lock-on improvements (src/lock_on.cpp).
namespace rg::lockon
{
// After loadELF().
void install(PS2Runtime &runtime);
// When the locked enemy falls, lock onto the next one (on by default).
void setAutoRelock(bool on);
// While locked, a clearly nearer enemy takes the lock (on by default), but never from a
// target the player went to themselves.
void setCloserSwitch(bool on);
// The new reticle in place of the game's spinning lock-on marker (on by default).
void setReticle(bool on);
// Whether the reticle is drawn now, and where the locked enemy is (game thread).
bool reticleShown();
bool reticle(float position[3]);
// Which enemy it is on, -1 for none.
int32_t reticleId();
} // namespace rg::lockon
