#pragma once

#include <cstdint>

class PS2Runtime;

// Saving and loading without the console's memory card rituals ("Seamless Saving").
//
// The game moves a save in small pieces, one each frame (SaveModeDispatch, 0x375DF0,
// from SaveStepAndGetStatus); here the card answers at once, so each frame runs up
// to kRepeat steps. Its save messages (cmd_save, found by the table's pointer at
// 0x4831E0) are worded for a PC. The "checking" messages aren't shown, and the choice
// of memory card slot is answered with slot 1, on the title screen and at a
// transporter; backing out of the file list leaves that screen too, and a card error
// brings the choice back.
namespace rg::pcsaves
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);

// The list's rows are numbered apart from the card's folders: row 0 is the Autosave,
// kept in the card's last folder, and row n is File n, in folder n - 1. So every save
// stays in the folder it was in, and the game only ever sees the rows.
// The row a game's autosave goes to.
int autosaveSlot();

// A black wait, to be run through as fast as the host can: from boot to the title
// screen, into the file list, and from a loaded save to the field (game mode 6).
bool hurrying(uint32_t mode);

} // namespace rg::pcsaves
