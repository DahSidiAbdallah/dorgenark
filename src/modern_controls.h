#pragma once

class PS2Runtime;

// The modern layout while exploring: Start opens the main menu and Select pauses, as
// on today's pads (Menu and View). The game has Triangle for the menu and Start for the
// pause there; the pad report (scePadRead's, port 0) is changed before the game reads it,
// in the field alone (game mode 6): battle keeps Start for the pause and Triangle for its
// own menu. A button moved stays moved until it is let go, so a press that opens the menu
// doesn't reach the menu as Start. Triangle still opens the menu too.
//
// The game's text shows the field's menu button as Start (button_glyphs.h's Menu, or the
// keyboard's key), through fieldMenuOnStart().
namespace rg::moderncontrols
{

// After loadELF().
void install(PS2Runtime &runtime);

// Exploring now: the game's Triangle in text is Start's button.
// Triangle while exploring opens and closes the whole map (the game's Select).
bool fieldMenuOnStart();

// Off: the game's own layout (Triangle the menu, Start the pause, Select the map).
void setEnabled(bool on);
bool enabled();

} // namespace rg::moderncontrols
