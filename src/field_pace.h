#pragma once

#include <cstdint>

class PS2Runtime;

// Walking in the field, for the party's leader.
//
// The game walks when the stick is tilted a little and runs past that;
// PlayerControlUpdate (0x1FC4A0) reads the stick with PadGetAnalogLXNorm and
// LYNorm (the calls returning to 0x1FC85C and 0x1FC868, X kept in f21). In
// the field any tilt is taken as a full push, so a light tilt runs too, and
// L2 walks: the stick scaled down to a light tilt, the keyboard's too, while
// L2 is held or from one press of it to the next (`walk_mode`, Hold or
// Toggle). Nothing changes in battle (the flag at 0x4821B8, IsInBattle).
namespace rg::fieldpace
{

// After loadELF().
void install(PS2Runtime &runtime);

// L2 walks from one press to the next instead of while held.
void setWalkToggles(bool on);

// R2 held while running sprints, in the field and in battle: the leader's speed eased up to 1.8 times and back
// down when let go, the legs quickened less than that (longer strides) and the body
// leaned into the run (RG_SPRINT_BOOST, RG_SPRINT_STRIDE, RG_SPRINT_LEAN to try others).
// Off, L2 does not walk either and the stick walks or runs by its tilt, as in the game.
void setSprintEnabled(bool on);
// Whether R2 is the sprint's, and so not the game's "camera behind the leader".
bool sprintEnabled();

// The character the player controls, as PlayerControlUpdate last set its speed; 0 before.
uint32_t leader();

// A party member's character in the field by their id, 0 when the game has none.
uint32_t member(const uint8_t *rdram, int id);

// The enemy locked on in battle, where it stands: false with none.
bool lockedTarget(const uint8_t *rdram, float &x, float &z);

} // namespace rg::fieldpace
