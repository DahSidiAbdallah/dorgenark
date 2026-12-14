#pragma once

class PS2Runtime;

// Where a jump will come down (the menu's "Landing Marker").
//
// While the leader is off the ground, the game's own down arrow (the font's
// [ar-d] symbol) is drawn on the ground below them: the character's +0x70 and
// +0x78 at the ground height it keeps at +0x3EC (flag 0x4 of +0x3D8 says it has
// one, flag 0x1 that it stands on it). The point goes to the screen as
// ProjectToScreenOffset does it (the view's matrix at +0x1C0 of the draw context's
// +0xF20).
//
// Where the story goes next (the menu's "Objective Marker"). The game keeps the
// map markers its scripts set and draws them on its minimap, those of the current
// location (StateBlockCollectMapMarkers, 0x3CC390, called as MinimapDrawEntry does).
// In the field each gets an arrow and its distance, on the spot or, off screen, at
// the edge pointing the way. The markers of another location are not given, so
// there is then no arrow.
//
// Both are drawn from the status task, with the HUD's markers, by the same calls as
// ScreenMarkerDrawAll: before the task runs, each call in turn returns into the
// task's entry, so the task itself still runs in full on the same frame.
namespace rg::landingmarker
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);

// A turning arrow and "Saving" in the corner of the field, for this long.
void showSaving(float seconds);
// The same place, other words (at most 31 letters).
void showNote(const char *text, float seconds);
void setObjectiveEnabled(bool on);

// The button guide (the menu's "Button Guide"): what the buttons do, in a corner of the
// field and of battle, drawn with the HUD's markers in the game's font, its buttons as
// the player's keyboard or controller calls them. Both lists at once (RG_BUTTON_GUIDE), or
// one each: View > Control Guide: Explore and Control Guide: Battle.
void setGuideEnabled(bool on);
void setFieldGuideEnabled(bool on);
void setBattleGuideEnabled(bool on);

} // namespace rg::landingmarker
