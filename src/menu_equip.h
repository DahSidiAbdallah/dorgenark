#pragma once

#include <string>

class PS2Runtime;

// The main menu's equipment screens, quicker to use.
//
// "Quick Equipment":
// - A slot with only one thing to do goes straight to its list. The "Change
//   Equipment / Unequip" popup (states 0x5A to 0x5C) still runs, unseen, with its
//   answer given for it: Change on the way in, Back on the way out. The game dims
//   Unequip when it can't be used, which says whether the popup has a choice; the
//   fourth slot, holding something, keeps it.
// - On the Allies screen each of the four commands has a button: Cross Equipment,
//   Square Abilities, Triangle Swap Allies, R2 Switch Characters. Each goes through
//   the commands (states 0x4E, 0x4F) unseen in the same way; a command the game has
//   dimmed shows them after all. L1 and R1 on the slots change character, by the
//   character grid's own callback (MenuPartyCursorInputCbMaybe, 0x2BA060).
// - The list (MenuEquipCandidatesFill, 0x29E290) has the strongest first, and what
//   the character's level doesn't allow last, so the cursor starts on the best.
// - Square on the slots (MenuEquipSlotSelectState, 0x2B7610) puts on the strongest
//   of each of the first three slots, by the same calls the game's own swap makes
//   (MenuEquipSwapApplyState, 0x2B50B0). The fourth slot has nothing to compare.
//
// "Item Selection": on the Items screen, Square marks items across the pages, Cross
// puts the marked ones where the cursor is, and R2 sends them, or with none marked on
// the overflow's page all of it, to the transporter's storage. The transporter's Item
// Storage has the same, with Triangle to send them to its other side.
//
// "Faster Menus": in the main menu, fades and slides run at twice the speed.
namespace rg::menuequip
{

// After loadELF().
void install(PS2Runtime &runtime);

// While one is held, the menu's fades and slides asked for go at the game's own speed.
struct PlainSpeed
{
    PlainSpeed();
    ~PlainSpeed();
    PlainSpeed(const PlainSpeed &) = delete;
    PlainSpeed &operator=(const PlainSpeed &) = delete;
};

void setQuickEquip(bool on);
void setFastMenus(bool on);
void setQuickItems(bool on);
// The buttons these screens show; hidden, they still work.
void setHints(bool on);
// The bubble under the selected item naming the Factory plans it goes into (Items and Item
// Storage), in the game's 512 by 448 units: x its middle, y its top, or its bottom when above.
// False while there is none to show. Any thread.
bool planCaption(std::string &text, float &x, float &y, bool &above);

} // namespace rg::menuequip
