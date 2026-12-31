#pragma once

#include <cstdint>

class PS2Runtime;

// The play-time watchdog: while the game is played as usual, it checks rules of the game's
// own data in the background and writes what breaks them to build\watchdog-report.txt (the
// run before is kept as watchdog-report.prev.txt), one plain entry each: what was checked,
// what was wrong, and where the party was. A line for each also goes to the game's log as
// [watch]. It only reads: nothing it does changes the game.
//
// What it checks (watchdog_logic.h has the rules):
//   - the bag and the storage: two items at one place; a recovery item, battle item,
//     material or food in the bag with a count below 1 or over its limit
//   - the party's Zehn below 0 or over the game's limit
//   - Revelation Flow from storage: an item brought from the storage still out of it once
//     the party is back in the field or in a battle
//   - the corner map: one person drawn with two marks or more (a doubled shop letter, a
//     mark left behind while the person walks)
//   - stutters: one long frame (100 ms or more) in otherwise calm play, not next to a change
//     of scene, with where the party was
//   - frame-rate dips: the frame rate staying below 80% of what the game aims at for 2
//     seconds or more, with what was on screen (a movie, an ability in battle, a story
//     scene with voices, the field, a battle, a menu), where, and the average and slowest
//     frame; listed again in the performance section at the end
//   - F5: a mark the player drops where they saw a graphics glitch (time, place, what was
//     on screen, the frame rate), with a screenshot as F12 takes
//   - the game's log (build\last-run.log, from Dorgenark.exe or debug\Dorgenark.bat): lines
//     that say something failed, a freeze ([stall]) or a crash; and a crash in the run
//     before (last-run.prev.log)
// A problem is told once it has lasted a few seconds, so a moment in the middle of a change
// is not told; each is told once a session.
//
// Game option `watchdog` (RG_WATCHDOG=0 turns it off for a run), on by default.
namespace rg::watchdog
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);

// After each of the game's frames, on the game's thread (flip_pacing.cpp).
void onFrame(uint8_t *rdram, PS2Runtime *runtime);

// The corner map's people pass (square_minimap.cpp), on the game's thread: each mark it draws
// for a person's record (copy: one of map-marks.txt's remembered copies), then the pass's end.
// Only reads; nothing is kept while the watchdog is off.
void noteMapPerson(const uint8_t *rdram, uint32_t record, bool copy);
void endMapPass();

// AbilityModeRun ran (skip_ability_scene.cpp): an ability or special attack in battle.
// EventVoiceTick heard a voice line playing (lip_sync.cpp): a story scene. Game's thread.
void noteAbility();
void noteVoiceLine();

// F5 was pressed (graphics.cpp, the window's thread): a glitch mark at the next frame.
// False while the watchdog is off (nothing is marked then).
bool markGlitch(bool screenshot);
// Whether it is running and turned on.
bool on();
// A spot of the picture that keeps changing for one frame and back (gfx/blink_finder.h): which
// of the 8 x 5 places from the top left, how often within two seconds, the largest change of 255.
void noteFlicker(int across, int down, int times, int change, bool whole);

// After PS2Runtime::run() returns: the summary at the end of the report.
void shutdown();

} // namespace rg::watchdog
