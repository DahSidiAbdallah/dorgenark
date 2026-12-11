#pragma once

#include <cstdint>

class PS2Runtime;

// What finding every transporter of a planet gives, beside the game's own (its chests on
// the map, which "Chests on Map" already shows from the start).
//
// SavePointAreaCompleteCheck (0x3EC7E0, from TaskStepFuncPoint as a transporter is stepped
// on) answers yes once, the step that completes the planet, and sets its flag (460 to 466
// by planet, SavePointAreaCompleteFlagId). On that yes the party is paid kReward zehn
// (its money, a 64-bit count at party+0x160, held to the game's limit at 0x4659E0), and a
// line says so; the maps show the area's people and orb people too
// (planetComplete). With `calm_completed` (RG_CALM_COMPLETED=0 for off) a planet whose flag is
// set has no random battles (rg::battlerates asks complete()).
namespace rg::transporterreward
{

// After loadELF().
void install(PS2Runtime &runtime);

void setCalm(bool on);

// The planet the party is on has every transporter found (RG_PLANET_COMPLETE_FORCE=1
// answers yes, for tests). Its maps then show every person and orb person of the area,
// seen or not (square_minimap.cpp).
bool planetComplete(const uint8_t *rdram);

// The planet the party is on has every transporter found, and the calm is wanted.
bool calmHere(const uint8_t *rdram);

} // namespace rg::transporterreward
