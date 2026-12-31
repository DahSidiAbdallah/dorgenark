#pragma once
// The look of the setup window: the in-game launcher's (thirdparty/dq8-gfx/src/ui/ui_game_menu.cpp),
// in the same units and with the same pieces of the same pictures.
//
// The pictures are the game's, so they are not in this program. It draws stand-ins of its own
// (look.cpp), laid out alike, and changes to the real ones once the player's disc image or
// unpacked disc is there to read them from (disc_look.cpp). Its letters are a free typeface
// until then, Rogue Letters (thirdparty/fonts/rogue-letters).

#ifndef NOMINMAX
#define NOMINMAX
#endif
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0A00
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <objidl.h>

#include <algorithm>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
namespace Gdiplus
{
using std::max;
using std::min;
} // namespace Gdiplus
#include <gdiplus.h>

namespace rg::setup
{

using Gdiplus::Color;

inline const Color kLetter(222, 226, 226), kLetterDim(112, 120, 128), kCaption(158, 154, 206), kGold(248, 206, 112),
    kNavy(27, 33, 51), kGoldEdge(196, 172, 128), kPlate(22, 26, 40);

constexpr float kHigh = 448.0f, kShape = 7.0f / 6.0f; // a unit is wider than tall, as on a television
constexpr float kWide = kHigh * 16.0f / 9.0f / kShape;
constexpr float kTextSize = 22.0f;

struct Sheet
{
    std::unique_ptr<Gdiplus::Bitmap> picture;
    float scale = 1.0f;
};
// A letter's outline, in parts of a line's height, from the line's top.
struct Letter
{
    std::unique_ptr<Gdiplus::GraphicsPath> path;
    float advance = 0.0f;
};
struct Sheets : std::map<std::string, Sheet>
{
    // The game's letters, once read from the disc; the others are added as they are needed.
    mutable std::map<wchar_t, Letter> letters;
    // Pieces and words as they were last drawn, so that a frame copies them.
    mutable std::map<std::string, std::unique_ptr<Gdiplus::Bitmap>> drawn;
};

// The stand-ins, drawn here.
Sheets ownSheets();
// The game's, read from a disc image or an unpacked disc's folder; empty when they are not there.
// Slow (a second), and works once in a run.
Sheets discSheets(const std::wstring &isoOrFolder);

enum class Icon
{
    Play,
    Update,
    Crown,
    Info
};

// Draws in units of the launcher's.
struct Canvas
{
    Gdiplus::Graphics &g;
    const Sheets &sheets;
    float sy, sx = sy * kShape;

    Gdiplus::RectF at(float x, float y, float w, float h) const { return {x * sx, y * sy, w * sx, h * sy}; }
    void piece(const char *name, float x, float y, float w, float h, float u, float v, float uw, float vh, float alpha = 1.0f) const;
    void tile(const char *name, float x, float y, float w, float h, float u, float v, float uw, float vh, float times) const;
    void bar(const char *name, float x, float y, float w, float h, float u, float v, float uw, float vh, float end, float alpha = 1.0f) const;
    void box(float x, float y, float w, float h, const Color &color, float round = 0.0f) const;
    // Draws at whole pixels, through a picture kept under a name of what it shows.
    void kept(const std::string &key, int x, int y, int w, int h, const std::function<void(Gdiplus::Graphics &)> &draw) const;
    float textWidth(const std::wstring &text, float size = kTextSize) const;
    void text(float x, float middle, const std::wstring &text, const Color &color, float size = kTextSize) const;
    // In `room`: smaller when it is too long, and cut when it would be too small.
    void fitted(float x, float middle, float room, std::wstring text, const Color &color, float size, int align = 0) const;
    // Broken into lines; returns their height, and draws them when asked to.
    float wrapped(float x, float y, float room, const std::wstring &text, const Color &color, float size, bool draw = true, int align = 0) const;

    void map() const;
    void rail(int slots) const;
    void plate(const std::wstring &title) const;
    void panel(float x, float y, float w, float h) const;
    void ring(float x, float y, float k) const;
    void icon(Icon icon, float x, float y, float size, bool lit) const;
    void goldBox(float x, float y, float w, float h, bool lit) const;
    // A key's or a controller button's picture; returns its width.
    float chip(float x, float middle, const std::wstring &word, float height, bool draw, const Color &color, bool round) const;
};

} // namespace rg::setup
