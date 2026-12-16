#pragma once

#include <cstdint>
#include <initializer_list>

// What a shielded enemy needs, learned from the blows that land and the ones that do not, by
// the player and the allies alike. On plain values so tests/ runs it.
namespace rg::allysense::logic
{

enum class Way : uint8_t
{
    Plain,  // the weapon's string
    Charge, // the charged attack
    Jump,   // from the air
    Shot,   // the second weapon
};

struct Enemy
{
    int32_t id = -1;
    bool shut = false;      // plain blows bounce off now
    Way works = Way::Plain; // what got through while they bounced, Plain for not known
    uint8_t tried = 0u;     // a bit for each way that bounced too
};

// Whether a blow's name is a string's first: "...1", or one with no number. The later ones
// only follow on, and cannot be traded for another kind of attack.
constexpr bool opens(const char *name)
{
    char last = '\0';
    for (; *name != '\0'; ++name)
    {
        last = *name;
    }
    return last < '2' || last > '9';
}

inline void hit(Enemy &enemy, Way way, bool blocked, bool hurt)
{
    if (blocked)
    {
        if (way == Way::Plain)
        {
            enemy.shut = true;
            return;
        }
        enemy.tried = static_cast<uint8_t>(enemy.tried | (1u << static_cast<unsigned>(way)));
        if (enemy.works == way)
        {
            enemy.works = Way::Plain;
        }
        return;
    }
    if (!hurt)
    {
        return;
    }
    if (way == Way::Plain)
    {
        enemy.shut = false; // the shield is gone
        enemy.tried = 0u;
    }
    else if (enemy.shut)
    {
        enemy.works = way;
    }
}

// What an ally should strike with: the way seen to work, or the next one to try; once all
// have bounced, round again.
inline Way wanted(Enemy &enemy)
{
    if (!enemy.shut)
    {
        return Way::Plain;
    }
    if (enemy.works != Way::Plain)
    {
        return enemy.works;
    }
    for (const Way way : {Way::Charge, Way::Jump, Way::Shot})
    {
        if (!((enemy.tried >> static_cast<unsigned>(way)) & 1u))
        {
            return way;
        }
    }
    enemy.tried = 0u;
    return Way::Charge;
}

} // namespace rg::allysense::logic
