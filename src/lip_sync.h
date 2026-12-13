#pragma once

#include <cstdint>

class PS2Runtime;

// A log of each voice line's mouth, to tell why a character speaks with a still mouth
// (src/lip_sync_logic.h has how the game moves mouths). When a line ends, one line in
// the log: "[lips] channel N FILE: speaker ID, model ADDRESS, mouth 'NAME'; F frames, loud
// on L (loudest P, the mouth moves above 1000), mouth open on M". A speaker NOT IN THE
// SCENE, a model with NO MOUTH ANIMATION, or a loudest at or below 1000 is why the mouth
// stayed still; all three are the game's own (nothing here changes what it does).
// A mouth still for a moment inside a line shows after that: ", longest still while loud
// F frames" (the loud frames in a row on its first picture), ", ITS CLOCK STOOD STILL on
// S" (loud frames its animation did not move on at all) and ", ANOTHER MOUTH 'NAME' RAN
// TOO" (the model ran a second mouth animation, another face's, at the same time).
// RG_LIP_LOG=0 turns the log off.
namespace rg::lipsync
{

// After loadELF().
void install(PS2Runtime &runtime);

// A voice starting on a channel (StreamMgrStartChan, hooked in voice_language.cpp).
void noteVoiceFile(int channel, const char *path);

} // namespace rg::lipsync
