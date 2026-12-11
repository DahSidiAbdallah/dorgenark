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
// How fast the leader's clock runs at `at` (0 to 1) of this motion: quicker through an
// attack's wind-up and recovery, 1 for the blow and for any other motion.
float attackPace(const char *motion, float at);

} // namespace rg::comboroutes
