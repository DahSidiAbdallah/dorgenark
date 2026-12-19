#pragma once

// How near a fusion is, for the main menu's Toady page (toady_page.cpp).
namespace rg::toady::logic
{

struct Part
{
    bool owned = false, inBag = false;
    int seasoned = 0; // in a hundred
    bool tooRich = false;
};
struct Fusion
{
    Part a, b;
    bool ready = false;
};

// Ready before all; then both weapons owned, the better seasoned first and one in storage or
// too rich after; then one of the two.
// How the lists are sorted (L2 turns through them).
enum class Sort : int
{
    Gain, // the most attack gained
    Attack,
    Level, // what it takes to wear it
    Name,
    Count
};
constexpr const char *kSortNames[] = {"Gain", "Attack", "Level", "Name"};

// A fusion that makes again one of the two it is made of: the game's own recipe (Innocent
// Fairies + Snow Queens = Snow Queens), but it gains nothing, and the other weapon is used up.
// Ready lists it last, as no gain (Dah 2026-12-19: it looked like a good pick).
constexpr bool remakes(int a, int b, int result)
{
    return result == a || result == b;
}

constexpr int kReadyNow = 1000, kOwnBoth = 500, kMissingOne = 100;
constexpr int nearness(const Fusion &f)
{
    const auto use = [](const Part &p) { return p.inBag ? (p.tooRich ? 0 : p.seasoned) : 0; };
    if (f.ready)
        return kReadyNow;
    if (f.a.owned && f.b.owned)
        return kOwnBoth + use(f.a) + use(f.b);
    if (f.a.owned || f.b.owned)
        return kMissingOne + use(f.a) + use(f.b);
    return 0;
}

} // namespace rg::toady::logic
