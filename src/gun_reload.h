#pragma once

class PS2Runtime;

// Guns and the Action Gauge.
//
// "Gun Auto-Reload": a gun that runs out reloads three times as fast, with no limit
// on reloads in a battle (ItemSpecialWeaponUseBlockedMaybe, 0x3D2AB0, says whether
// the limit applies).
//
// "Separate Gun Gauge": CharaActionGaugeSpend (0x3ABCA0) takes kind 0 for the main
// weapon and 1 for the sub weapon. With this on, kind 1 spends nothing: the Action
// Gauge is the sword's and the ammunition the gun's, so each runs out on its own.
//
// A gun (ItemSpecialWeapon) keeps its ammunition as a float at +0x20, its state
// at +0x24 (0x1 ready, 0x4 and 0x8 reloading, 0x10 emptied, 0x20 full) and a timer
// at +0x26. Each shot takes a cost (ItemSpecialWeaponConsumeCharge, 0x3D2C20);
// emptied, it waits on a timer (ItemSpecialWeaponChargeUpdate, 0x3D27D0) and uses
// up one of the reloads the battle allows. With this on, a shot that would empty
// the gun fills it first, and a gun found not ready is filled at once, as
// ItemSpecialWeaponGaugeFill does.
namespace rg::gunreload
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);
void setSeparateGauge(bool on);
// Whether the gun spends its ammo alone (the separate gauges).
bool separateGauge();

} // namespace rg::gunreload
