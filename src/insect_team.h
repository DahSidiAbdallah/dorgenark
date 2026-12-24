#pragma once

#include <cstdint>
#include <vector>

class PS2Runtime;

// The Insectors the player wants in the tournament: chosen on the main menu's Insectron page
// (insectron_page.cpp), kept beside the memory card, and put in the five places when the
// Insectron stadium asks for a team, whether the player lets the game choose or not. Taking
// one out again there works as ever. Off with the Insectron and Toady rows.
namespace rg::insectteam
{

constexpr size_t kPlaces = 5u;
struct Member
{
    int16_t item = -1; // the number the save knows it by
    uint16_t kind = 0;
    bool operator==(const Member &other) const { return item == other.item && kind == other.kind; }
};
// Which of a pool's Insectors go in, by their place in it: in the team's order, each once.
inline std::vector<int> places(const std::vector<Member> &team, const std::vector<Member> &pool)
{
    std::vector<int> out;
    for (const Member &one : team)
        for (size_t i = 0; i < pool.size() && out.size() < kPlaces; ++i)
            if (pool[i] == one)
            {
                bool twice = false;
                for (const int had : out)
                    twice = twice || had == static_cast<int>(i);
                if (!twice)
                    out.push_back(static_cast<int>(i));
                break;
            }
    return out;
}

std::vector<Member> load();
void keep(const std::vector<Member> &team);
void install(PS2Runtime &runtime);

} // namespace rg::insectteam
