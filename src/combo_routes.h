#pragma once

class PS2Runtime;

// More melee combos from each character's own moves (src/combo_routes.cpp).
namespace rg::comboroutes
{
// After loadELF().
void install(PS2Runtime &runtime);
// On by default; takes effect when a character's actions are next loaded.
void setEnabled(bool on);
bool enabled();
} // namespace rg::comboroutes
