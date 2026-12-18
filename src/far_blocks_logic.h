#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

// Which of a map's blocks to keep loaded beyond the ones the game asks for (draw_distance.cpp).
// The game loads the block the leader is in and its neighbours; the next ones' buildings come
// up as it walks into a neighbour. With a longer draw distance the neighbours' neighbours are
// loaded too, the nearest first, while they leave the map's memory its reserve.
namespace rg::farblocks
{

// The game draws at most 20 maps at a time and does not check (MapDrawActiveAreas, 0x1E17E0):
// the area, its shares and its blocks. The extras stop well short of that.
constexpr size_t kMostBlocks = 12;
constexpr uint32_t kReserve = 768u * 1024u;

struct Block
{
    int id = -1;
    uint32_t bytes = 0; // its heap's size; 0: all there is
    bool usable = false;
    std::vector<int> links;
};

// `wanted` are the game's, the leader's own first; `room` the memory the blocks may take in
// all; `rings` how many steps past them to go.
inline std::vector<int> extras(const std::vector<Block> &blocks, const std::vector<int> &wanted, uint32_t room, int rings)
{
    std::vector<int> out;
    const auto find = [&](int id) -> const Block * {
        const auto at = std::find_if(blocks.begin(), blocks.end(), [id](const Block &b) { return b.id == id; });
        return at == blocks.end() ? nullptr : &*at;
    };
    uint64_t used = kReserve;
    for (const int id : wanted)
    {
        const Block *block = find(id);
        if (!block || block->bytes == 0u)
            return out;
        used += block->bytes;
    }
    std::vector<int> edge = wanted;
    for (int ring = 0; ring < rings && !edge.empty(); ++ring)
    {
        std::vector<int> next;
        for (const int from : edge)
            for (const int id : find(from)->links)
            {
                if (wanted.size() + out.size() >= kMostBlocks)
                    return out;
                const Block *block = find(id);
                if (!block || !block->usable || block->bytes == 0u || used + block->bytes > room ||
                    std::find(wanted.begin(), wanted.end(), id) != wanted.end() || std::find(out.begin(), out.end(), id) != out.end())
                    continue;
                used += block->bytes;
                out.push_back(id);
                next.push_back(id);
            }
        edge = std::move(next);
    }
    return out;
}

} // namespace rg::farblocks
