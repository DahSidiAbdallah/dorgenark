#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

class PS2Runtime;

// The controller's own buttons in the game's text.
//
// The game writes its buttons into text as special characters, drawn from
// one 256x256 picture (gaiji2.img, loaded to 0x4C3180 and registered as a
// texture by GaijiRegister): the PlayStation's face buttons, 22x22 circles,
// and L1, R1, L2 and R2, 32x20 plates. With another controller in use they
// are redrawn in the picture, in the game's style, as what that controller
// calls the button each one is bound to (A, B, X and Y in their colours, LB,
// RB, LT and RT), back to the PlayStation's otherwise. The picture is
// 8-bit indexed, stored as the GS keeps it, so the new pixels take the
// nearest of its 256 colours. Above 1x they are drawn larger from their
// shapes instead (button_art.h, through sharp_letters.cpp). The loading
// screen's "Press X" is a picture of its own, its cross redrawn the same way
// as it is registered (its letter's colour in one of the cross's blues,
// which nothing else uses).
//
// RG_GAIJI_DUMP=FILE writes the picture as loaded.
namespace rg::buttons
{

enum class Glyph : uint8_t
{
    PlayStation,
    A,
    B,
    X,
    Y,
    LB,
    RB,
    LT,
    RT,
    // A keyboard key, named by its label (setGlyphs).
    Key,
    // An Xbox pad's Menu button (Start), for the field's menu on Start.
    Menu,
};

// Cross, Circle, Square, Triangle, L1, R1, L2, R2.
constexpr size_t kButtons = 8;
using Glyphs = std::array<Glyph, kButtons>;
// Each button's key, up to three capitals or digits; empty for a controller.
using KeyLabel = std::array<char, 4>;
using KeyLabels = std::array<KeyLabel, kButtons>;

// After loadELF().
void install(PS2Runtime &runtime);

// What each button shows from now on; the game's thread redraws the
// picture before its next special character.
void setGlyphs(const Glyphs &glyphs, const KeyLabels &labels = {});

// The loading screen's picture with "Press X" (Loading_01, 128x64) and its
// cross's 20x20 circle there.
constexpr int kLoadingCrossX = 81;
constexpr int kLoadingCrossY = 42;
constexpr int kLoadingCross = 20;
// A picture of the game's with a cross of its own, redrawn (the loading screen's, and
// Exchange Points' two), by its palette as last redrawn, hashed as the renderer hashes a
// texture's (FNV-1a over CT32, CSM1 and each entry in index order).
struct CrossArt
{
    int x = 0, y = 0;   // the circle's corner in the picture
    bool panel = false; // the picture is opaque behind it
    // The special characters' Cross cell when it was redrawn (22x22 RGBA, alpha as the
    // GS's), the button its cross shows: drawn larger over it.
    std::vector<uint8_t> cell;
};
bool hasCross(uint64_t palette);
bool crossArt(uint64_t palette, CrossArt &out);

} // namespace rg::buttons
