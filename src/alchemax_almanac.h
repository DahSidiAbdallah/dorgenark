#pragma once

class PS2Runtime;

// The Alchemax Almanac, on Toady's combine screen: Triangle turns the item grid into every
// result the game's fusion table knows (40 a page, L1 / R1), each the game's own icon, dimmed
// as Toady dims what can't be picked until you hold both weapons of its recipe. Square
// filters (All, Ready now, Missing one); the message line names the result and its recipe
// ("???" until you can make it), the description box describes it. Cross on one you can make
// picks its two weapons from the bag for you, up to Toady's own Feed choice. Triangle or Circle
// goes back to the bag. The recipes come
// from the game's own lookup (WeaponCombineLookup over every pair of a character's weapons)
// and are kept beside the memory card, as the table loads only with some areas' data.
namespace rg::alchemaxalmanac
{

// After loadELF().
void install(PS2Runtime &runtime);

// Whether the Almanac is up (game thread): the preview keeps off the message line then.
bool isOpen();

} // namespace rg::alchemaxalmanac
