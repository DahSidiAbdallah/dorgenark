#pragma once

class PS2Runtime;

// Battle lock-on improvements (src/lock_on.cpp).
namespace rg::lockon
{
// After loadELF().
void install(PS2Runtime &runtime);
// When the locked enemy falls, lock onto the next one (on by default).
void setAutoRelock(bool on);
// While locked, a clearly nearer enemy takes the lock (on by default).
void setCloserSwitch(bool on);
} // namespace rg::lockon
