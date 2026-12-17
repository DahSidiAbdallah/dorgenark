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
    Name,
    Count
};
constexpr const char *kSortNames[] = {"Cage", "Level", "HP", "Attack", "Name"};
enum class Show : int
{
    All,
    Adults,
    Larvae,
    Males,
    Females,
    Count
};
constexpr const char *kShowNames[] = {"All", "Adults", "Larvae", "Males", "Females"};
constexpr bool shows(Show what, bool adult, bool female)
{
    switch (what)
    {
    case Show::Adults: return adult;
    case Show::Larvae: return !adult;
    case Show::Males: return !female;
    case Show::Females: return female;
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
template <class Enum> constexpr Enum next(Enum value)
{
    return static_cast<Enum>((static_cast<int>(value) + 1) % static_cast<int>(Enum::Count));
}

} // namespace rg::insectron::logic
