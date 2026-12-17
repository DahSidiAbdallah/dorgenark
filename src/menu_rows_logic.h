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

} // namespace rg::menurows::logic
