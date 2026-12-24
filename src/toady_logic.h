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

// How the lists are sorted: L2 asks. The one in use, chosen again, turns the other way round.
enum class Sort : int
{
    Gain,    // the most attack over the two it is made of
    Upgrade, // the most attack over what its owner wears now
    Attack,
    Soonest, // what is nearest to being ready
    New,     // what the player has never owned
    Level,   // what it takes to wear it
    Fighter,
    Name,
    Count
};
constexpr const char *kSortNames[] = {"Gain", "Upgrade", "Attack", "Soonest", "New", "Level", "Fighter", "Name"};
struct Order
{
    const char *usual, *turned; // as L2's question says them
};
constexpr Order kOrders[] = {
    {"Attack gained, the most first", "Attack gained, the least first"},
    {"Better than what they wear, the most first", "Better than what they wear, the least first"},
    {"Attack, the strongest first", "Attack, the weakest first"},
    {"The soonest ready first", "The furthest from ready first"},
    {"The ones you don't have first", "The ones you have first"},
    {"Level to wear it, the lowest first", "Level to wear it, the highest first"},
    {"By fighter, Jaster first", "By fighter, Jaster last"},
    {"By name, A to Z", "By name, Z to A"},
};
struct Sorting
{
    Sort by = Sort::Gain;
    bool turned = false;
};
constexpr Sorting chosen(Sorting now, Sort by) { return {by, by == now.by && !now.turned}; }

// What the lists are sorted on, of one fusion.
struct Keys
{
    int gain = 0, upgrade = 0, attack = 0, near = 0, level = 0, fighter = 0;
    bool have = false;  // the player has what it makes
    bool named = false; // its name is no secret
    const char *name = "";
};
constexpr int compareNames(const char *a, const char *b)
{
    for (; *a && *a == *b; ++a, ++b)
    {
    }
    return static_cast<unsigned char>(*a) - static_cast<unsigned char>(*b);
}
// Below 0 when `a` comes first. Those level in it go by the attack they gain; what is still a
// secret stays last by name whichever way that runs.
constexpr int compare(const Keys &a, const Keys &b, Sorting sorting)
{
    int by = 0;
    switch (sorting.by)
    {
    case Sort::Upgrade: by = b.upgrade - a.upgrade; break;
    case Sort::Attack: by = b.attack - a.attack; break;
    case Sort::Soonest: by = b.near - a.near; break;
    case Sort::New: by = int(a.have) - int(b.have); break;
    case Sort::Level: by = a.level - b.level; break;
    case Sort::Fighter: by = a.fighter - b.fighter; break;
    case Sort::Name:
        if (a.named != b.named)
            return a.named ? -1 : 1;
        by = a.named ? compareNames(a.name, b.name) : 0;
        break;
    default: by = b.gain - a.gain; break;
    }
    if (by != 0)
        return sorting.turned ? -by : by;
    return b.gain - a.gain;
}

// Which weapons are shown (R2 asks), beside whose.
enum class Show : int
{
    All,
    First,
    Second,
    New, // not owned
    Count
};
constexpr const char *kShowNames[] = {"All", "First", "Second", "New"};
constexpr bool shows(Show what, bool second, bool have)
{
    return what == Show::First ? !second : what == Show::Second ? second : what == Show::New ? !have : true;
}

// Ready before all; then both weapons owned, the better seasoned first and one in storage or
// too rich after; then one of the two.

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
