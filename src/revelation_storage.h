#pragma once

#include <cstdint>

class PS2Runtime;

// Revelation Flow items from the Item Storage: the Revelation Flow's screens look for a
// spot's item in the bag only (kind 0 of the inventory's range table). Asked by them, the
// inventory looks in the bag and then the storage (kind 10, the game's own), so a spot whose
// item waits in the storage lights up and can be filled; the item picker shows the bag's
// pages, so when the picker opens on an item only in the storage, that stack is first moved
// into the bag (its place set: a free place, or, the bag full, swapped with its last item;
// InvMoveItem won't do it), the picker and the placing run as the game has them, and the two
// go back after.
namespace rg::revelationstorage
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);

// The storage stack a borrow has in the bag now, or 0: the play-time watchdog's check that
// it goes back. On the game's thread.
uint32_t borrowedStack();

} // namespace rg::revelationstorage
