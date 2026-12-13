#pragma once

class PS2Runtime;

// Items that never run out.
//
// Every change to how many of an item the party holds goes through
// ItemStackSetCount (0x3D3870, the stack's virtual setter at +0x58: a0 the
// item, a1 the new count, kept as a halfword at +0x14 and clamped to the
// item's limit): ItemStackAddCount (0x3D3830) passes the count plus what is
// added, or minus what is used. `keep_items` lets a count rise but never
// fall, wherever it is spent: in battle, in the menus, on the Revelation
// Flow and in the Factory. Selling an item keeps it as well. Throwing one
// away, moving a stack to another place and the story taking one are not
// spending it: there the count falls as the game asks (keep_items_logic.h).
namespace rg::keepitems
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);

} // namespace rg::keepitems
