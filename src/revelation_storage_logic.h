#pragma once

// The Revelation Flow from storage's bookkeeping, on the game's memory alone: which bag place
// is free, where a stack is, and the borrow (a stored stack brought into the bag, then put
// back). No game calls and no framework, so tests/ runs it on a fake memory with fake
// stacks. revelation_storage.cpp is the game's side: the hooks, the log lines.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace rg::revelationstorage::logic
{

// The PS2's main memory, as the framework's PS2_RAM_SIZE (revelation_storage.cpp checks).
constexpr uint32_t kRamSize = 32u * 1024u * 1024u;

// The party's item pool, as factory_autobuild.cpp reads it: game data +0x18 the party, its
// +0x168 the pool; the pool's stacks (elements, stride, count) and its in-use bits. A stack's
// place (a bag place or a storage place) is its +6. The bag's places run from the word at
// 0x465A08 to the word at 0x465A10.
constexpr uint32_t kGameData = 0x004B8B30u;
constexpr uint32_t kGameDataParty = 0x18u;
constexpr uint32_t kPartyPool = 0x168u;
constexpr uint32_t kPoolElements = 0x8u;
constexpr uint32_t kPoolStride = 0x10u;
constexpr uint32_t kPoolSize = 0x14u;
constexpr uint32_t kPoolUsed = 0x20u;
constexpr uint32_t kBagFirst = 0x00465A08u;
constexpr uint32_t kBagLast = 0x00465A10u;
constexpr uint32_t kStackPlace = 0x6u;

template <typename T>
inline bool read(const uint8_t *rdram, uint32_t address, T &out)
{
    address &= 0x1FFFFFFFu;
    if (address == 0u || address + sizeof(T) > kRamSize)
    {
        return false;
    }
    std::memcpy(&out, rdram + address, sizeof(T));
    return true;
}

// A free place in the bag, or -1; `holder` gets the stack at the bag's last place.
inline int32_t freeBagPlace(const uint8_t *rdram, uint32_t &holder)
{
    uint32_t party = 0u, pool = 0u, elements = 0u, stride = 0u, size = 0u, used = 0u;
    int32_t first = 0, last = -1;
    holder = 0u;
    if (!read(rdram, kGameData + kGameDataParty, party) || !read(rdram, party + kPartyPool, pool) ||
        !read(rdram, pool + kPoolElements, elements) || !read(rdram, pool + kPoolStride, stride) ||
        !read(rdram, pool + kPoolSize, size) || !read(rdram, pool + kPoolUsed, used) ||
        !read(rdram, kBagFirst, first) || !read(rdram, kBagLast, last) || last < first)
    {
        return -1;
    }
    std::vector<bool> taken(static_cast<size_t>(last - first + 1), false);
    for (uint32_t index = 0u; index < size && index < 4096u; ++index)
    {
        uint32_t bits = 0u;
        int16_t place = 0;
        if (read(rdram, used + (index >> 5u) * 4u, bits) && (bits & (1u << (index & 31u))) &&
            read(rdram, elements + stride * index + kStackPlace, place) && place >= first && place <= last)
        {
            taken[static_cast<size_t>(place - first)] = true;
            if (place == last)
            {
                holder = elements + stride * index;
            }
        }
    }
    for (int32_t place = first; place <= last; ++place)
    {
        if (!taken[static_cast<size_t>(place - first)])
        {
            return place;
        }
    }
    return -1;
}

// Whether `stack` is still an item of the party's (its pool slot in use), and its place.
inline bool stackPlace(const uint8_t *rdram, uint32_t stack, int16_t &place)
{
    uint32_t party = 0u, pool = 0u, elements = 0u, stride = 0u, size = 0u, used = 0u, bits = 0u;
    if (stack == 0u || !read(rdram, kGameData + kGameDataParty, party) || !read(rdram, party + kPartyPool, pool) ||
        !read(rdram, pool + kPoolElements, elements) || !read(rdram, pool + kPoolStride, stride) ||
        !read(rdram, pool + kPoolSize, size) || !read(rdram, pool + kPoolUsed, used) || stride == 0u ||
        stack < elements)
    {
        return false;
    }
    const uint32_t index = (stack - elements) / stride;
    return index < size && read(rdram, used + (index >> 5u) * 4u, bits) && (bits & (1u << (index & 31u))) &&
           read(rdram, stack + kStackPlace, place);
}

// The party's stack at `place`, or 0.
inline uint32_t stackAt(const uint8_t *rdram, int32_t place)
{
    uint32_t party = 0u, pool = 0u, elements = 0u, stride = 0u, size = 0u, used = 0u;
    if (!read(rdram, kGameData + kGameDataParty, party) || !read(rdram, party + kPartyPool, pool) ||
        !read(rdram, pool + kPoolElements, elements) || !read(rdram, pool + kPoolStride, stride) ||
        !read(rdram, pool + kPoolSize, size) || !read(rdram, pool + kPoolUsed, used))
    {
        return 0u;
    }
    for (uint32_t index = 0u; index < size && index < 4096u; ++index)
    {
        uint32_t bits = 0u;
        int16_t at = 0;
        if (read(rdram, used + (index >> 5u) * 4u, bits) && (bits & (1u << (index & 31u))) &&
            read(rdram, elements + stride * index + kStackPlace, at) && at == place)
        {
            return elements + stride * index;
        }
    }
    return 0u;
}

// A stack's place set, as items_menu.cpp's Arrange sets them: where a stack is (the bag,
// the storage) is its place alone. InvMoveItem won't take a storage stack to a bag place
// (Dah's log, 2026-12-13: it returned 0 and moved nothing), so the borrow sets the places.
inline void setPlace(uint8_t *rdram, uint32_t stack, int32_t place)
{
    const int16_t value = static_cast<int16_t>(place);
    std::memcpy(rdram + (stack & 0x1FFFFFFFu) + kStackPlace, &value, sizeof(value));
}

// A borrow: the item brought from the storage (its stack, the bag place it was brought to
// and the storage place it came from) and, when the bag had no free place, the bag item it
// swapped places with, which waits at that storage place.
struct Borrow
{
    uint32_t stack = 0u;
    int32_t to = -1;
    int32_t from = -1;
    uint32_t displaced = 0u;
};

enum class BorrowResult
{
    Brought,     // in the bag now; `out` says how to put it back
    NotAnItem,   // the stack is not one of the party's
    AlreadyInBag,
    NoRoom,      // the bag full and its last place empty: nothing to swap with
    Failed,      // the places were set but the stack is not where it was put
};

// The storage's stack brought to the bag: to a free place, or, the bag full, swapped with
// the bag's last item (that item waits at the stored item's place).
inline BorrowResult borrow(uint8_t *rdram, uint32_t stack, Borrow &out)
{
    int16_t from = -1;
    if (!stackPlace(rdram, stack, from))
    {
        return BorrowResult::NotAnItem;
    }
    int32_t bagFirst = 0, bagLast = -1;
    if (!read(rdram, kBagFirst, bagFirst) || !read(rdram, kBagLast, bagLast) || (from >= bagFirst && from <= bagLast))
    {
        return BorrowResult::AlreadyInBag;
    }
    uint32_t lastStack = 0u;
    int32_t to = freeBagPlace(rdram, lastStack);
    if (to >= 0)
    {
        lastStack = 0u;
    }
    else if (lastStack == 0u)
    {
        return BorrowResult::NoRoom;
    }
    else
    {
        to = bagLast;
    }
    // The full bag's last item to the stored item's place, the stored item to the bag.
    if (lastStack != 0u)
    {
        setPlace(rdram, lastStack, from);
    }
    setPlace(rdram, stack, to);
    int16_t now = -1;
    if (!stackPlace(rdram, stack, now) || now != to)
    {
        return BorrowResult::Failed;
    }
    out.stack = stack;
    out.to = to;
    out.from = from;
    out.displaced = lastStack;
    return BorrowResult::Brought;
}

// The borrow put back: what is left of the borrowed item to its storage place (the bag item
// waiting there swaps back to the bag); or, the item used up, that bag item to its place.
// `borrowed` is cleared.
inline void restore(uint8_t *rdram, Borrow &borrowed)
{
    if (borrowed.stack != 0u)
    {
        int16_t at = -1, displacedAt = -1;
        const bool borrowedThere = stackPlace(rdram, borrowed.stack, at) && at == borrowed.to;
        const bool displacedThere = borrowed.displaced != 0u && stackPlace(rdram, borrowed.displaced, displacedAt) &&
                                    displacedAt == borrowed.from;
        if (borrowedThere)
        {
            setPlace(rdram, borrowed.stack, borrowed.from);
        }
        if (displacedThere && (borrowedThere || stackAt(rdram, borrowed.to) == 0u))
        {
            setPlace(rdram, borrowed.displaced, borrowed.to);
        }
    }
    borrowed = Borrow{};
}

// The note on a borrowed item's line, in a buffer of `bytes`: in place of its count
// (items_menu.cpp's "  x1 (+3)"), which says nothing of an item lent for the picking, and
// no longer than the counts are, so the end of it never goes past the box: a long name
// takes the short one.
constexpr size_t kLongName = 10u; // items_menu.cpp's
inline void noteBorrowed(char *name, size_t bytes)
{
    size_t length = strnlen(name, bytes - 1u);
    for (size_t i = length; i-- > 0u;)
    {
        if (i + 3u < length && name[i] == ' ' && name[i + 1u] == ' ' && name[i + 2u] == 'x' && name[i + 3u] >= '0' &&
            name[i + 3u] <= '9')
        {
            length = i;
            break;
        }
    }
    std::snprintf(name + length, bytes - length, "%s", length > kLongName ? "  stored" : "  from storage");
}

} // namespace rg::revelationstorage::logic
