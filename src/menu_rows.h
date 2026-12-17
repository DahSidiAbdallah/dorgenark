#pragma once

#include <cstdint>

class PS2Runtime;
struct R5900Context;

// Two rows more in the main menu (the Remaster page's "Insectron and Toady Menus"): Insectron
// and Toady, between the Factory and the System, which open pages of ours (menu_pages.h).
// Until the player has a trap, or Toady, the row reads "? ? ?". With the switch off the menu
// is the game's own eight rows.
namespace rg::menurows
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);
bool enabled();

} // namespace rg::menurows
