#pragma once

#include <cstdint>
#include <vector>

#include "button_glyphs.h"

// What an Xbox pad's buttons look like in the special-character picture
// (gaiji2.img, 256x256): the letters as the PS2-sized picture has them,
// which src/button_glyphs.cpp draws into it, and the same buttons drawn
// from their shapes at any scale, for the larger versions of the regions
// the game draws them from (src/sharp_letters.cpp hands those to the
// renderer). Nothing here touches the game's memory.
namespace rg::buttons::art
{

// The picture's corner of buttons, in Glyphs' order (Cross, Circle, Square,
// Triangle, L1, R1, L2, R2): 22x22 circles below 32x20 plates.
struct Cell
{
    int x, y;
    bool face;
};
constexpr Cell kCells[kButtons] = {
    {66, 20, true}, {0, 20, true}, {44, 20, true}, {22, 20, true},
    {32, 0, false}, {64, 0, false}, {0, 0, false}, {96, 0, false},
};
constexpr int kFaceSize = 22;
constexpr int kPlateWidth = 32;
constexpr int kPlateHeight = 20;

// A letter as the PS2-sized picture has it: rows of 'X' (on) and '.'.
struct Bitmap
{
    const char *const *rows;
    int count;
    int width() const;
};
// A face button's letter (A, B, X or Y), with its top-left corner in the
// cell; null rows for any other glyph.
Bitmap faceLetter(Glyph glyph);
int faceLetterX(const Bitmap &letter);
constexpr int kFaceLetterY = 7;
// A plate's two letters (LB, RB, LT or RT; `second` for the right one).
Bitmap plateLetter(Glyph glyph, bool second);
int plateLetterX(Glyph glyph, bool second);
constexpr int kPlateLetterY = 5;

// A key's letter or digit (A to Z, 0 to 9, ?): `small` 3x5, else 5x7 (made
// bold when drawn), dark on a keycap; null rows for any other character.
Bitmap keyChar(char c, bool small);
// A key's picture on its cap: the space bar 11x4, an arrow 7x7. Null rows
// for any other (the mouse is drawn whole).
Bitmap keyIcon(KeyIcon icon);
constexpr int kKeyGap = 1;

struct Rgb
{
    int r, g, b;
};
// The face buttons' letters in their colours, as the menu's controller
// pictures have them, each in a dark edge; the plates' white.
Rgb faceColour(Glyph glyph);
constexpr Rgb kLetterEdge{46, 46, 47};
constexpr Rgb kPlateWhite{230, 230, 230};
// The keys: a light cap, its front darker, a dark outline and letters; the
// mouse light, its pressed button blue (the Xbox X's, kBlue in button_art.cpp).
constexpr Rgb kKeyCap{228, 228, 226};
constexpr Rgb kKeyFront{150, 150, 152};
constexpr Rgb kKeyOutline{32, 32, 34};
constexpr Rgb kKeyLetter{36, 36, 40};
constexpr Rgb kMouseBody{232, 232, 230};
constexpr Rgb kMousePressed{84, 148, 244};
constexpr Rgb kPlateEdge{35, 35, 35};
constexpr Rgb kPlateShade{51, 50, 48};
// A keyboard key: a rounded cap filling its button's cell, circle or plate, with
// its label on it. Which part of the key a point of the cell is on.
constexpr Rgb kKeyOutline{20, 20, 22};
constexpr Rgb kKeyBevel{168, 170, 178};
constexpr Rgb kKeyFace{52, 54, 62};
enum class KeyPart
{
    Outside,
    Outline,
    Bevel,
    Face,
    Edge,
    Letter,
};
KeyPart keyPart(const char *label, int width, int height, float x, float y);
// Each button's key, set from any thread.
KeyLabel keyLabel(size_t button);
void setKeyLabel(size_t button, const KeyLabel &label);
// The plate's face, cleared of the PlayStation's letters (and the shade
// below it), in the cell.
constexpr int kPlateFaceLeft = 4, kPlateFaceRight = 27, kPlateFaceTop = 4, kPlateFaceBottom = 15;

// The region of the picture at (x, y), `width` by `height` texels, as the
// game draws it (RGBA, alpha as the GS's), drawn `scale` times larger from
// its shapes when it is one of the Xbox's buttons or the registered mark:
// `out` is (width x scale) by (height x scale), row by row. False for
// anything else (the PlayStation's buttons are left as they are).
bool drawLarger(uint32_t x, uint32_t y, uint32_t width, uint32_t height, const uint8_t *rgba, uint32_t scale,
                std::vector<uint8_t> &out);

// The region of the loading screen's picture at (x, y) holding its cross
// (its 20x20 circle's corner at crossX, crossY), `scale` times larger: the picture as the
// GS's bilinear filter enlarges it, the circle cleared and the face button
// of `crossCell` (the special characters' Cross cell, 22x22 RGBA) drawn
// over it from its shapes, as the text's are. `panel`: the picture is opaque there, and
// what the circle leaves bare shows it. False for any other region.
bool drawLoadingLarger(uint32_t x, uint32_t y, uint32_t width, uint32_t height, const uint8_t *rgba,
                       uint32_t scale, int crossX, int crossY, bool panel, const std::vector<uint8_t> &crossCell,
                       std::vector<uint8_t> &out);

// Whole buttons drawn into the game's own pictures of the PlayStation's (the pause's
// and the battle's, prompt_regions.h): the eight buttons in Glyphs' order, then these.
enum Prompt : int
{
    kPromptStart = int(kButtons),
    kPromptSelect,
    kPromptL3,
    kPromptR3,
    // The right stick: the camera (the mouse, with the keyboard).
    kPromptRightStick,
    // Triangle's own button while exploring (the whole map), where its text is Start's.
    kPromptTriangle,
    // Not buttons: the four quarters of the lock-on ring (top left, top right, bottom
    // left, bottom right), drawn by landing_marker.cpp.
    kPromptLock,
    kPromptLockLast = kPromptLock + 3,
    kPrompts
};
// Buttons the game's text never had, given special characters of their own in the empty
// part of the picture (button_glyphs.cpp's "[sel]", "[r3]", "[rs]" and "[l3]"): face-sized cells,
// drawn larger as these prompts.
struct ExtraCell
{
    int x, y;
    int prompt;
};
constexpr ExtraCell kExtraCells[] = {
    {0, 176, kPromptSelect},
    {22, 176, kPromptR3},
    {44, 176, kPromptRightStick},
    {66, 176, kPromptL3},
    {88, 176, kPromptTriangle},
    {110, 176, kPromptLock},
    {132, 176, kPromptLock + 1},
    {154, 176, kPromptLock + 2},
    {176, 176, kPromptLock + 3},
};
// Whether a prompt's look was drawn into a region since last asked (and forget it).
bool takePromptDrawn();
// What a prompt shows from now on: PlayStation (left as the game draws it), Key with
// its label, or a controller's button (for Start, Select, L3 and R3 any other glyph
// stands for the Xbox pad's).
void setPromptLook(int prompt, Glyph glyph, const KeyLabel &label);
// Changes with every look that changes.
uint32_t promptLooksVersion();
bool promptDrawn(int prompt);
Glyph promptGlyph(int prompt);
// How wide the prompt is drawn at `height` texels; 0 when it isn't.
float promptWidth(int prompt, float height);
// The prompt drawn in a box of a region `regionWidth` by `regionHeight` texels (the
// rest transparent), `scale` times larger: false when it shows the PlayStation's.
bool drawPrompt(int prompt, uint32_t regionWidth, uint32_t regionHeight, float boxX, float boxY, float boxWidth,
                float boxHeight, uint32_t scale, std::vector<uint8_t> &out);

} // namespace rg::buttons::art
