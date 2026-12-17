#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <vector>

class PS2Runtime;
struct R5900Context;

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

// For the main menu's Toady page (toady_page.cpp): everything he can make, its best recipe and
// how each weapon stands.
struct PagePart
{
    uint16_t id = 0;
    std::string name;
    int icon = -1, attack = 0, level = 0; // the level it takes to wear it
    bool owned = false, inBag = false;
    int seasoned = 0; // in a hundred, of the one in the bag
    bool tooRich = false;
    bool taken = false; // he eats it as it is
    uint32_t stack = 0; // the one meant, where the player has it
};
struct PageEntry
{
    PagePart a, b, result;
    int owner = -1; // 0 Jaster to 7 Deego
    bool subWeapon = false;
    bool ready = false; // he takes both as they are
};
// Asks the game about every weapon, a few a frame: false until all are done (and while the
// recipes aren't known, the game's fusion data not loaded yet), then `out` is filled.
// pageStarts before the first.
void pageStarts();
bool pageEntries(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, std::vector<PageEntry> &out);
// Once Items stands: to Toady's screen, and these two fed to him (0, 0: nothing fed).
void visitFromMenu(uint16_t a, uint16_t b);
// From there until he is on the screen (game thread).
bool visiting();
// Whether one of these results could be made now, by the weapons' use alone: quick enough for
// the main menu's opening, without the fusion data.
bool anyReady(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, const std::set<uint16_t> &results);

} // namespace rg::alchemaxalmanac
