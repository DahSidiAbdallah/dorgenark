#pragma once

#include <cstdint>

class PS2Runtime;
struct R5900Context;

// The game's own ten settings (the first page of System > Settings), read and changed from
// the launcher. They are the save's, not the PC's: what the launcher shows is what the
// game holds now, and a change is kept when the game is saved, as one made there.
namespace rg::gameoptions
{

// Whether this key is one of them ("game_...").
bool known(const char *key);

// Its value: for a switch 1 is On, for one with names the name shown first is 0.
int value(const char *key);

// From any thread; done by the game's at its next look at the pad.
void set(const char *key, int value);

// The game's thread, each time it reads the pad.
void tick(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime);

} // namespace rg::gameoptions
