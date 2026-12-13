#include "bounty_places.h"

// The quarries' words for the maps, on plain lists alone (no game calls), so tests/ builds
// this file without the game.

#include <algorithm>
#include <string>
#include <vector>

namespace rg::bountyplaces
{

void merge(std::vector<Bounty> &into, const std::vector<Bounty> &from)
{
    for (const Bounty &bounty : from)
        if (std::none_of(into.begin(), into.end(), [&](const Bounty &b) { return b.monster == bounty.monster; }))
            into.push_back(bounty);
}

std::string line(const std::vector<Bounty> &bounties, size_t letters)
{
    std::string out;
    for (size_t i = 0; i < bounties.size(); ++i)
    {
        const Bounty &b = bounties[i];
        const std::string one = (i ? ", " : "") + b.name + (b.area.empty() ? "" : ": " + b.area) +
                                (b.where > 0 ? " (above)" : b.where < 0 ? " (below)" : "");
        const size_t left = bounties.size() - i - 1u;
        if (i > 0 && out.size() + one.size() + (left ? 4u : 0u) > letters)
            return out + ", +" + std::to_string(left + 1u);
        out += one;
    }
    return out;
}

} // namespace rg::bountyplaces
