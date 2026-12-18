#pragma once

#include <cstdint>

class PS2Runtime;
struct R5900Context;

// Two rows more in the main menu (the Remaster page's "Insectron and Toady"): Insectron
// and Toady, between the Factory and the System, which open pages of ours (menu_pages.h).
// Until the player has a trap, or Toady, the row reads "? ? ?". With the switch off the menu
// is the game's own eight rows.
namespace rg::menurows
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);
bool enabled();

// Whether a cursor's input (its list, and where it was asked from) is the main menu's own:
// the transporter's menu and others have the same tag.
bool mainMenuInput(uint32_t list, uint32_t back);
// The mouse over the main menu's rows (mouse_control.cpp): the press that brings the cursor
// nearer the one at height `y` of 448, with the game's own cursor on `row`. False while the
// menu is the game's eight rows, or a page is up.
bool pointerStep(int y, int row, int &step);

} // namespace rg::menurows
