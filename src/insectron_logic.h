#pragma once

#include <array>
#include <cstdint>
#include <vector>

// The Insectron page's sums (insectron_page.cpp): the game's own catch rules
// (CageRecRollCatchesMaybe), as numbers to show.
namespace rg::insectron::logic
{

// An Insector's chance at a trap, in a hundred: its own for that kind of trap, sure with its
// favourite food, 30 less with one it doesn't care for, and none without food.
constexpr int chance(int base, const std::array<uint16_t, 3> &foods, uint16_t food)
{
    if (base <= 0 || food == 0u)
        return 0;
    if (food == foods[0])
        return 100;
    if (food == foods[1] || food == foods[2])
        return base > 100 ? 100 : base;
    return base > 30 ? (base > 130 ? 100 : base - 30) : 0;
}

struct Kind
{
    int base = 0;
    std::array<uint16_t, 3> foods{};
    bool known = true; // had before
};
// The food that does best here: for the Insectors not had yet first, then for all.
inline int bestFood(const std::vector<Kind> &kinds, const std::vector<uint16_t> &foods)
{
    int best = -1, most = 0;
    for (size_t i = 0; i < foods.size(); ++i)
    {
        int sum = 0;
        for (const Kind &kind : kinds)
            sum += chance(kind.base, kind.foods, foods[i]) * (kind.known ? 1 : 4);
        if (sum > most)
        {
            most = sum;
            best = static_cast<int>(i);
        }
    }
    return best;
}

// My Insectors' order and which are shown (L2 and R2 turn through them).
enum class Sort : int
{
    Cage,
    Level,
    Hp,
    Attack,
    Defense,
    Rank,
    Name,
    Count
};
constexpr const char *kSortNames[] = {"Cage", "Level", "HP", "Attack", "Defense", "Rank", "Name"};
enum class Show : int
{
    All,
    Adults,
    Larvae,
    Males,
    Females,
    Team, // the tournament's
    Count
};
constexpr const char *kShowNames[] = {"All", "Adults", "Larvae", "Males", "Females", "Team"};
constexpr bool shows(Show what, bool adult, bool female, bool team = false)
{
    switch (what)
    {
    case Show::Adults: return adult;
    case Show::Larvae: return !adult;
    case Show::Males: return !female;
    case Show::Females: return female;
    case Show::Team: return team;
    default: return true;
    }
}
// The Insectors of a place or of the whole collection.
enum class Had : int
{
    All,
    New, // not caught yet
    Caught,
    Count
};
constexpr const char *kHadNames[] = {"All", "New", "Caught"};
constexpr bool shows(Had what, bool known)
{
    return what == Had::All || (what == Had::Caught) == known;
}

// What two paired Insectors become, by the game's own rules (InsectApplyItem): some pairs make
// a kind of their own; one family always makes the same one; any other pair makes the next
// rank of the higher ranked of the two (the female's when they are level).
struct Parent
{
    uint16_t id = 0;
    int kind = 0, rank = 0;
    uint16_t family = 0;
    int variety = 0;
    bool female = false;
};
struct Special
{
    uint16_t child = 0, a = 0, b = 0;
};
constexpr uint16_t kOldFamily = 0x7DFu, kLastFamily = 0x7E0u, kOldFamilyChild = 0x424Au;
constexpr int kRankMost = 7;
// `find` is the game's look-up of a kind: (kind, family, rank, variety), 0 when there is none.
template <class Find> uint16_t child(const std::vector<Special> &specials, const Parent &a, const Parent &b, Find &&find)
{
    for (const Special &one : specials)
        if ((one.a == a.id && one.b == b.id) || (one.a == b.id && one.b == a.id))
            return one.child;
    if (a.family == kOldFamily || b.family == kOldFamily)
        return kOldFamilyChild;
    const Parent &from = a.rank != b.rank ? (a.rank > b.rank ? a : b) : (a.female ? a : b);
    const int rank = from.family == kLastFamily ? 0 : from.rank + 1 > kRankMost ? kRankMost : from.rank + 1;
    return find(from.kind, from.family, rank, from.variety);
}
// How good a pair is: what the player has never had first, then the higher rank, then the
// better parents.
struct PairWorth
{
    bool known = true;
    int rank = 0, strength = 0;
};
constexpr bool better(const PairWorth &a, const PairWorth &b)
{
    if (a.known != b.known)
        return !a.known;
    return a.rank != b.rank ? a.rank > b.rank : a.strength > b.strength;
}
// Of what the child gets of its parents: the better of the two, a tenth less.
constexpr int inherited(int a, int b) { return (a > b ? a : b) * 9 / 10; }

template <class Enum> constexpr Enum next(Enum value)
{
    return static_cast<Enum>((static_cast<int>(value) + 1) % static_cast<int>(Enum::Count));
}

} // namespace rg::insectron::logic
