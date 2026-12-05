#pragma once

class PS2Runtime;

// How often random battles come, and what they pay.
//
// Encounters come by distance: each frame TaskAddEncountDist (0x1F6D90)
// hands the distance the party leader walked to CharaSysEncounterDistTick
// (0x3A5890, f12), which takes it off a countdown (a double at +0x20 of the
// party's system) and queues a battle at 0; the next countdown is drawn from
// the area's encounter record. The menu's game number `encounter_rate`, a
// percentage, scales that distance: 0 for no random battles, 200 for twice
// as many.
//
// BattleCalcResults (0x3A2100) totals the defeated enemies' experience into
// its results block (+0x248 of its argument, +0x0), capped at 9999 (0x465C90),
// then adds each enemy's money, drawn between its minimum and maximum, with
// PartyAddMoney (0x3C8E90, the call returning to 0x3A2944), and last gives
// every member the total (CharaAddExp, from 0x3A2D38), halved in reserve, the
// cap applied again. `battle_experience` scales the total at the first of
// those money calls, before anyone gets it, so the results screen shows what
// was given, and `battle_money` each enemy's money. Shops, chests and the
// story's rewards stay as they are.
//
// Each enemy then drops each of the items its data lists when 100 times a
// RandFloat (0x13C010, the call returning to 0x3A2990) is under the item's
// chance in percent (2 to 10 for the enemies of Salgin's battle bench).
// `item_drops` divides that draw, multiplying every chance (an item at 10%
// drops at 30% with 300%), 0 for none. The results hold three kinds of
// items: past them the game gives no more, as it does.
//
// Last, each weapon of the members fighting grows: its gauge by 1, 15 to
// full, and once full one of its five attributes not at its maximum, drawn
// at random, by 1 (the weapon is complete when all are). `weapon_growth`
// multiplies those 1s, 300 giving 3 (whole steps; what passes a maximum is
// lost, as the setters clamp).
//
// A character's action gauge refills in CharaActionGaugeRegen (0x3B6490, a
// virtual UnitBaseUpdate calls each frame with the time step, f12): a rate
// for what the character is doing times the step. `action_gauge` scales the
// step for the members of the party fighting (in the battle bench, the only
// ones it ran for).
//
// `full_action_gauge` keeps it full: CharaActionGaugeSpend (0x3ABCA0), which
// takes an attack's cost (100, 115 or 35 of the 1000 at +0x1C4) through the
// gauge's setter, has it put back for the members of the party fighting.
//
// `always_drop` makes every item an enemy lists drop (the draw 0), and
// `drop_amount` gives that many of each: InvAddItemCore (0x3C6540, a3 the
// count) from the drop's calls (returning to 0x3A2A7C, or 0x3A2AA4 for the
// storage when the bag is full), and the results' count of the item (+0xFA
// of its entry in the results block, 99 at most) raised to match, so the
// results screen shows what was given.
namespace rg::battlerates
{

// After loadELF().
void install(PS2Runtime &runtime);

// Percentages of the game's.
void setEncounterRate(int percent);
void setExperience(int percent);
void setMoney(int percent);
void setActionGauge(int percent);
void setItemDrops(int percent);
void setWeaponGrowth(int percent);
void setFullActionGauge(bool on);
void setAlwaysDrop(bool on);
// How many of each dropped item, 1 to 10.
void setDropAmount(int amount);
// Challenges (upstream 20fddf7): the chance a random battle comes with one,
// a percentage of the area's; whether the party's level stops them; and
// traps that every insect that comes is caught in.
void setChallengeChance(int percent);
void setChallengesAnyLevel(bool on);
void setInsectsNeverEscape(bool on);

} // namespace rg::battlerates
