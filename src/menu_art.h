#pragma once

#include <cstdint>
#include <string>
#include <vector>

// The launcher's look, taken from the player's own disc at run time: the pictures the
// game's main menu is made of (its star map, wood, gold edges, buttons and cursor) and its
// letters. Nothing of the game's is in this program or beside it.
namespace rg::menurowart
{
struct Image;
}

namespace rg::menuart
{
// Toady's item picture (menu_row_art_logic.h's kFace square), read once; null without a disc.
const rg::menurowart::Image *toady();


struct Picture
{
    std::string name;
    // The picture's own size, and how many times larger `rgba` is.
    int width = 0, height = 0, scale = 1;
    std::vector<uint8_t> rgba;
};

// The message font's letters as a TrueType font, traced into outlines (font_trace.h) so
// they are sharp at any size; empty without the disc. A line is the font's 22 texels tall, and
// the letters are as wide as a television showed them.
std::vector<uint8_t> font();

// The pictures, smoothly enlarged on a thread of its own from the first call on: false until
// they are ready, then true, once with them.
bool pictures(std::vector<Picture> &out);

} // namespace rg::menuart
