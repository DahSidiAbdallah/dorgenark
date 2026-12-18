#pragma once

#include <algorithm>

// The main menu with two rows more, Insectron and Toady, between the Factory and the System
// (menu_rows.cpp). The game goes on with its own eight rows; what is here says where each is
// drawn and how the cursor crosses the two that only we know.
namespace rg::menurows::logic
{

constexpr int kGameRows = 8, kRows = 10;
constexpr int kFactory = 6, kSystem = 7; // the game's rows
enum Extra : int
{
    kNone = -1,
    kInsectron = 0,
    kToady = 1,
    kExtras = 2
};

// The game's rows are 39 apart from 80; ten fit with 35 from 78.
constexpr int kOldTop = 80, kOldPitch = 39, kTop = 78, kPitch = 35;
// The rail's own pieces: one to a row, from 74.
constexpr int kRailTop = 74;

constexpr int slotOf(int row) { return row >= kSystem ? row + kExtras : row; }
constexpr int slotOfExtra(int extra) { return kSystem + extra; }
constexpr int oldY(int row) { return kOldTop + row * kOldPitch; }
constexpr int newY(int slot) { return kTop + slot * kPitch; }

// Where the cursor is: on one of the game's rows, or with the game on System while one of ours
// is chosen.
struct Cursor
{
    int row = 0;
    int extra = kNone;
    bool operator==(const Cursor &) const = default;
};
// After the game moved its own cursor from `from` (`from.extra` none) to `row`.
constexpr Cursor afterGame(Cursor from, int row)
{
    if (from.row == kFactory && row == kSystem)
        return {kSystem, kInsectron}; // down from the Factory
    if (from.row == kSystem && row == kFactory)
        return {kSystem, kToady}; // up from the System
    return {row, kNone};
}
// A step up (-1) or down (1) with one of ours chosen.
constexpr Cursor step(Cursor from, int by)
{
    const int to = from.extra + (by > 0 ? 1 : by < 0 ? -1 : 0);
    if (to < 0)
        return {kFactory, kNone};
    if (to >= kExtras)
        return {kSystem, kNone};
    return {kSystem, to};
}

// The way the mouse at height `y` takes the cursor: a press down (1) or up (-1), or none.
constexpr int towardsPointer(int y, Cursor at)
{
    const int here = at.extra != kNone ? slotOfExtra(at.extra) : slotOf(at.row);
    const int there = y < kTop - 2 ? -1 : (y - (kTop - 2)) / kPitch;
    if (there < 0 || there >= kRows || there == here)
        return 0;
    return there > here ? 1 : -1;
}

// A height in the old menu where a row's icon flies from its row to the top (0): the same way
// from the new row.
constexpr float flight(float y, int row)
{
    return y <= 0.0f ? y : y * float(newY(slotOf(row))) / float(oldY(row));
}

// The game flies an opened row's plate up to the page's title at this height.
constexpr float kTitleY = 12.0f;
// How much of its row's move a plate at height `y` takes: all of it in its row, none at the
// title's place or above, in between on the way.
constexpr float titleShare(float y, int row)
{
    const float rest = float(oldY(row));
    if (y >= rest)
        return 1.0f;
    if (y <= kTitleY)
        return 0.0f;
    return (y - kTitleY) / (rest - kTitleY);
}

// What the game does with an opened row's icon (TopMenuSelectFlashStep, 0x295EC0), a step a
// tick, with its own numbers: in the rail it flares up and settles, then goes out while a light
// runs up the rail; when that is in the round frame, the icon there comes up from black, past
// its own brightness, and settles.
struct Light
{
    enum Stage
    {
        Off,
        Flare,
        Settle,
        Travel,
        Kindle,
        Cool,
        Lit
    };
    Stage stage = Off;
    float rail = 1.0f, railAlpha = 1.0f;   // the icon in the rail: its brightness, and how much of it is left
    float frame = 0.0f, frameAlpha = 0.0f; // the one in the round frame
    static constexpr float kMost = 1.9f;

    void start()
    {
        *this = Light{};
        stage = Flare;
    }
    // Whether the icon in the rail is still flaring: the menu's rows stay until it has.
    bool flaring() const { return stage == Flare || stage == Settle; }
    // A tick; `arrived`, the light is in the round frame. True as it leaves the rail.
    bool step(bool arrived)
    {
        if (stage >= Travel)
            railAlpha = std::max(0.0f, railAlpha - 0.05f);
        if (stage >= Kindle)
            frameAlpha = std::min(1.0f, frameAlpha + 0.125f);
        switch (stage)
        {
        case Flare:
            rail = std::min(kMost, rail + 0.4f);
            if (rail >= kMost)
                stage = Settle;
            break;
        case Settle:
            rail = std::max(1.0f, rail - 0.3f);
            if (rail <= 1.0f)
            {
                stage = Travel;
                return true;
            }
            break;
        case Travel:
            if (arrived)
                stage = Kindle;
            break;
        case Kindle:
            // Solid first, then white like a bulb, then at rest: as the game's own, filmed
            // (2026-12-18; flaring as it faded in, the flash was over before it could be seen).
            frame = frameAlpha < 0.75f ? 1.0f : std::min(kMost, frame + 0.15f);
            if (frame >= kMost)
                stage = Cool;
            break;
        case Cool:
            frame = std::max(1.0f, frame - 0.11f);
            if (frame <= 1.0f)
                stage = Lit;
            break;
        default:
            break;
        }
        return false;
    }
};

} // namespace rg::menurows::logic
