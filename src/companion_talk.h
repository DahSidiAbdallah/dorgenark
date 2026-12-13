#pragma once

#include <cstdint>

#include "ps2_runtime.h"
#include "travel_talk.h"

// Someone walking with the leader has something to say, as talking to a person in the field:
// the game's own two-people camera (CameraPushTwoTarget, the one its NPC talks use) on the
// two, each turned to the other, the speaker in their own talking motion, the words in the
// game's message box with their name, until A or B (or a while). Who speaks and what they
// say go by why Travel waits (rg::traveltalk::Hold), the story's chapter and step (the keys
// of the game's loading recaps) and whether the party is aboard the ship, so the one it
// concerns speaks first; asked again, the other companion has a word.
namespace rg::companiontalk
{

// After loadELF().
void install(PS2Runtime &runtime);

// The story's chapter and step now (RG_TALK_AT=chapter,step plays another moment's).
rg::traveltalk::Moment moment(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime);

// From the field's update. False when nobody could say it (or nothing holds Travel).
bool start(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, rg::traveltalk::Hold hold, bool aboard,
           int planet);

// Once a field frame: keeps the talk going, and ends it.
void frame(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime);

// A talk is on screen: the corner map, the button guide and the compass step aside.
bool talking();

// The first pad's report as the game is about to read it: held back during a talk, and
// after it until the button that ended it is let go.
void holdPad(uint8_t *report);

// The motion a character is about to play (a guest string): the speaker's is their talk.
uint32_t motion(uint32_t chara, uint32_t name);

// The speaker is in their talk already: the game, which checks every frame that one standing
// still is in the standing motion and starts it again if not, is not to start the talk over.
bool motionHeld(const uint8_t *rdram, uint32_t chara);

} // namespace rg::companiontalk
