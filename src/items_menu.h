#pragma once

class PS2Runtime;

// The Items menu, made clearer in the game's own style (the menu redesign Dah approved
// 2026-11-12): the description box's name line also says how many the bag and the Item
// Storage hold ("Medi-Kit  x42  +60 stored"), and Arrange lays the bag out by category,
// after the game's own merge: Recovery, Battle, Weapons, Sub-weapons, Clothes, Shields,
// Materials, Relics, Foods and bait, Insectron (or the equipment first, as picked).
namespace rg::itemsmenu
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);

} // namespace rg::itemsmenu
