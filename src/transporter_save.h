#pragma once

class PS2Runtime;

// Saving by stepping on a transporter ("Transporter Autosave").
//
// FieldExploreModeUpdate (0x2833A0) opens the transporter's menu from a function
// point (FuncPointGetActiveId, 0x201A00, the word at 0x481B2C, -1 for none); stepping
// onto one saves to a file of its own, the last on the card, never one the player
// chose. It runs the save the transporter's Save does (SaveMgrInit, modes 0, 3 and 4
// of the save manager, SaveMgrRelease) in the field's own frame, with its memory set
// aside at startup, and the card answering at once, so the field doesn't move while
// it runs. Then the transporter's sound, and rg::landingmarker shows "Saving".
//
// A teleport from a transporter's menu saves again on arrival, once the field has
// settled on the far transporter (GameReqQueuePushWarp from the menu marks it).
//
// RG_AUTOSAVE_NOW=1 saves on the first field frame, standing anywhere, for tests.
namespace rg::transportersave
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);

// Standing on a transporter that opens the galaxy map (R1): for the button guide's line.
bool galaxyMapHere();

} // namespace rg::transportersave
