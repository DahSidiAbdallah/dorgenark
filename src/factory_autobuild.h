#pragma once

class PS2Runtime;

// One-press production in the Factory (the menu's "Factory Autobuild").
//
// With a production plan picked and its materials in the bag, Run succeeds: no
// parts, routes, power or timing. Everything after that is the game's own: a
// production ends with FactoryProduceRun leaving a result in the Factory's request
// (the word at +4, 1 for success), and FactoryProducePollResult then consumes the
// materials, gives the item, unlocks what it unlocks, clears the plan and shows
// the result. Here FactoryProduceRun's first step leaves that result itself, so
// nothing runs, and the materials to consume, which the game reads off the source
// tables, are the plan's.
//
// FactoryProduceCheck, which would ask for the machines to be ready, instead
// asks for the materials and for room in the bag. Plans stay as the game gives
// them, a material short names itself only if the plan names it, and with this
// off the Factory is the game's.
//
// Picking a plan also puts its factory on the floor, in place of what stood there and of
// the game's offer of a layout template: the layouts are worked out beforehand by the
// game's own rules (tools/factory/make_layouts.py, factory_layouts.inc), one for each way
// the plans' materials meet, and laid as the game lays a saved one, so each would also
// succeed run by hand. A material the bag lacks leaves its table bare; one the plan does not
// name says nothing. Opening the Factory, or ending a production, fills the tables again,
// but only over a layout of ours: one changed by hand is left alone.
//
// It speaks in the Factory's own notice window (FactoryMenuShowNotice, 0x4EA590,
// closed with Cross or Circle, the button tags drawn as the controller's
// buttons), in the words of the game's own (cmd_factory_EN.txt: plan, Run): what
// Square does the first time the menu opens in a run; On or Off when Square turns
// it over on the main menu, whose rows are pictures with no room for another; and
// whether a plan just picked can be built. The notice is handed a message number
// of ours, which MsgTableLookup answers with our text.
namespace rg::factoryautobuild
{

// After loadELF().
void install(PS2Runtime &runtime);

void setEnabled(bool on);

} // namespace rg::factoryautobuild
