#pragma once

#include <cstdint>

class PS2Runtime;

// A log of each voice line's mouth, to tell why a character speaks with a still mouth
// (src/lip_sync_logic.h has how the game moves mouths). When a line ends, one line in
// the log: "[lips] channel N FILE: speaker ID, model ADDRESS, mouth 'NAME'; F frames, loud
// on L (loudest P, the mouth moves above 1000), mouth open on M". A speaker NOT IN THE
// SCENE, a model with NO MOUTH ANIMATION, or a loudest at or below 1000 is why the mouth
// stayed still; all three are the game's own (nothing here changes what it does).
// The party's talk on the field and in dungeons moves mouths outside the event voices:
// each mouth moved there gets "[lips] talk mouth (from CALLER): model ADDRESS, mouth
// 'NAME'; started S times, reset R times, mouth open on M" after a second of quiet, and
// each voice that starts, "[lips] voice on channel N: FILE".
// RG_LIP_LOG=0 turns the log off.
namespace rg::lipsync
{

// After loadELF().
void install(PS2Runtime &runtime);

// A voice starting on a channel (StreamMgrStartChan, hooked in voice_language.cpp).
void noteVoiceFile(int channel, const char *path);

} // namespace rg::lipsync
