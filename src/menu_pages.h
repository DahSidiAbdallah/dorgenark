#pragma once

#include <cstdint>
#include <memory>

#include "ui/ui_game_page.h"

class PS2Runtime;
struct R5900Context;

// The pages behind the main menu's Insectron and Toady rows (menu_rows.cpp): the game waits in
// its main menu while one is open; here the pad is read and the page kept, and the overlay
// draws it (dq8-gfx's ui_game_page.cpp).
namespace rg::menupages
{

// `which`: 0 Insectron, 1 Toady. Whether the player has a trap, or Toady.
bool unlocked(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, int which);
void show(int which);
bool open();
// The main menu is back from a screen a page sent it to: the row the cursor goes on (-1 none).
int returning(int extra);
// Where a page has asked the main menu to go: Items (Toady's screen is reached from there), or
// back to the field (to place a trap).
enum class Exit
{
    None,
    Items,
    Field
};
Exit takeExit();
// Each frame of the main menu.
void frame(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime);
// For the overlay, on its thread.
std::shared_ptr<const dq8::ui::GamePage> page();
// Toady's screen is up: the page that stayed over the way there goes (alchemax_almanac.cpp).
void endNote();

} // namespace rg::menupages
