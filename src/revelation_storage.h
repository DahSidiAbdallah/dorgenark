#pragma once

class PS2Runtime;

// Revelation Flow items from the Item Storage: the Revelation Flow's screens look for a
// spot's item in the bag only (kind 0 of the inventory's range table). Asked by them, the
// inventory looks in the bag and then the storage (kind 10, the game's own), so a spot whose
// item waits in the storage lights up and can be filled; the item picker shows the bag's
// pages, so when the picker opens on an item only in the storage, that stack is first moved
// to a free place in the bag (InvMoveItem, 0x3C5B10), and the picker and the placing run as
// the game has them.
namespace rg::revelationstorage
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);

} // namespace rg::revelationstorage
