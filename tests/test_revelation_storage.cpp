// Revelation Flow items from the Item Storage (src/revelation_storage_logic.h): a stored item
// is brought into the bag for the picker, then everything goes back where it was.
//
// The party's items here are a fake pool like the game's: a bag of 280 places (0-279, seven
// pages of 40, as Dah's full bag was on 2026-12-13) and storage places from 280 on.

#include "check.h"
#include "fake_ram.h"
#include "revelation_storage_logic.h"

namespace
{

namespace logic = rg::revelationstorage::logic;

constexpr uint32_t kParty = 0x00100000u;
constexpr uint32_t kPool = 0x00110000u;
constexpr uint32_t kElements = 0x00120000u;
constexpr uint32_t kUsedBits = 0x00130000u;
constexpr uint32_t kStride = 0x10u;
constexpr uint32_t kStacks = 512u;
constexpr int32_t kBagFirst = 0, kBagLast = 279;
constexpr int32_t kStoragePlace = 372; // where Dah's bell waited

struct Items
{
    FakeRam ram;

    Items()
    {
        ram.put<uint32_t>(logic::kGameData + logic::kGameDataParty, kParty);
        ram.put<uint32_t>(kParty + logic::kPartyPool, kPool);
        ram.put<uint32_t>(kPool + logic::kPoolElements, kElements);
        ram.put<uint32_t>(kPool + logic::kPoolStride, kStride);
        ram.put<uint32_t>(kPool + logic::kPoolSize, kStacks);
        ram.put<uint32_t>(kPool + logic::kPoolUsed, kUsedBits);
        ram.put<int32_t>(logic::kBagFirst, kBagFirst);
        ram.put<int32_t>(logic::kBagLast, kBagLast);
    }

    // Stack number `index` in use, at `place`; its guest address.
    uint32_t add(uint32_t index, int32_t place)
    {
        const uint32_t word = kUsedBits + (index >> 5u) * 4u;
        ram.put<uint32_t>(word, ram.get<uint32_t>(word) | (1u << (index & 31u)));
        const uint32_t stack = kElements + kStride * index;
        ram.put<int16_t>(stack + logic::kStackPlace, static_cast<int16_t>(place));
        return stack;
    }

    // The stack used up: its pool slot free again.
    void useUp(uint32_t stack)
    {
        const uint32_t index = (stack - kElements) / kStride;
        const uint32_t word = kUsedBits + (index >> 5u) * 4u;
        ram.put<uint32_t>(word, ram.get<uint32_t>(word) & ~(1u << (index & 31u)));
    }

    int16_t placeOf(uint32_t stack) const
    {
        return ram.get<int16_t>(stack + logic::kStackPlace);
    }

    // Every bag place taken, by stacks 0-279; the stack at the bag's last place.
    uint32_t fillBag()
    {
        uint32_t last = 0u;
        for (int32_t place = kBagFirst; place <= kBagLast; ++place)
            last = add(static_cast<uint32_t>(place), place);
        return last;
    }
};

} // namespace

TEST(revelation_free_bag_place_found)
{
    Items items;
    items.add(0, 0);
    items.add(1, 1);
    items.add(2, 3);
    uint32_t holder = 0u;
    CHECK_EQ(logic::freeBagPlace(items.ram.data(), holder), 2);
    CHECK_EQ(holder, 0u); // nothing at the bag's last place
}

TEST(revelation_full_bag_has_no_free_place)
{
    Items items;
    const uint32_t last = items.fillBag();
    uint32_t holder = 0u;
    CHECK_EQ(logic::freeBagPlace(items.ram.data(), holder), -1);
    CHECK_EQ(holder, last);
}

TEST(revelation_stored_item_goes_to_a_free_bag_place_and_back)
{
    Items items;
    items.add(0, 0);
    const uint32_t stored = items.add(300, kStoragePlace);
    logic::Borrow borrow;
    CHECK(logic::borrow(items.ram.data(), stored, borrow) == logic::BorrowResult::Brought);
    CHECK_EQ(items.placeOf(stored), 1);
    CHECK_EQ(borrow.from, kStoragePlace);
    CHECK_EQ(borrow.to, 1);
    CHECK_EQ(borrow.displaced, 0u);

    logic::restore(items.ram.data(), borrow);
    CHECK_EQ(items.placeOf(stored), kStoragePlace);
    CHECK_EQ(borrow.stack, 0u); // nothing out any more
}

// The regression of 2026-12-13: with the bag full, the stored item never reached the bag and
// the picker opened on page 1.
TEST(revelation_full_bag_swaps_with_the_bags_last_item)
{
    Items items;
    const uint32_t last = items.fillBag();
    const uint32_t stored = items.add(300, kStoragePlace);
    logic::Borrow borrow;
    CHECK(logic::borrow(items.ram.data(), stored, borrow) == logic::BorrowResult::Brought);
    CHECK_EQ(items.placeOf(stored), kBagLast);     // the stored item is in the bag, last place
    CHECK_EQ(items.placeOf(last), kStoragePlace);  // the bag's last item waits in the storage
    CHECK_EQ(borrow.displaced, last);

    // The chart closed, or the item placed with some left: both go back.
    logic::restore(items.ram.data(), borrow);
    CHECK_EQ(items.placeOf(stored), kStoragePlace);
    CHECK_EQ(items.placeOf(last), kBagLast);
}

TEST(revelation_item_used_up_lets_the_bag_item_come_back)
{
    Items items;
    const uint32_t last = items.fillBag();
    const uint32_t stored = items.add(300, kStoragePlace);
    logic::Borrow borrow;
    CHECK(logic::borrow(items.ram.data(), stored, borrow) == logic::BorrowResult::Brought);

    items.useUp(stored); // the placing used the last one
    logic::restore(items.ram.data(), borrow);
    CHECK_EQ(items.placeOf(last), kBagLast);
}

TEST(revelation_bag_item_not_moved_back_over_another)
{
    Items items;
    const uint32_t last = items.fillBag();
    const uint32_t stored = items.add(300, kStoragePlace);
    logic::Borrow borrow;
    CHECK(logic::borrow(items.ram.data(), stored, borrow) == logic::BorrowResult::Brought);

    // The item used up, and something else has since taken the bag's last place.
    items.useUp(stored);
    const uint32_t other = items.add(400, kBagLast);
    logic::restore(items.ram.data(), borrow);
    CHECK_EQ(items.placeOf(last), kStoragePlace); // stays in the storage, nothing lost
    CHECK_EQ(items.placeOf(other), kBagLast);
}

TEST(revelation_item_already_in_bag_is_left_alone)
{
    Items items;
    const uint32_t inBag = items.add(5, 12);
    logic::Borrow borrow;
    CHECK(logic::borrow(items.ram.data(), inBag, borrow) == logic::BorrowResult::AlreadyInBag);
    CHECK_EQ(items.placeOf(inBag), 12);
    CHECK_EQ(borrow.stack, 0u);
}

TEST(revelation_stack_not_the_partys_is_left_alone)
{
    Items items;
    const uint32_t stored = items.add(300, kStoragePlace);
    items.useUp(stored);
    logic::Borrow borrow;
    CHECK(logic::borrow(items.ram.data(), stored, borrow) == logic::BorrowResult::NotAnItem);
    CHECK(logic::borrow(items.ram.data(), 0u, borrow) == logic::BorrowResult::NotAnItem);
    CHECK_EQ(items.placeOf(stored), kStoragePlace);
}

TEST(revelation_restore_with_nothing_out_changes_nothing)
{
    Items items;
    const uint32_t last = items.fillBag();
    logic::Borrow none;
    logic::restore(items.ram.data(), none);
    CHECK_EQ(items.placeOf(last), kBagLast);
    CHECK_EQ(logic::stackAt(items.ram.data(), kBagLast), last);
}

TEST(revelation_no_party_reads_as_nothing)
{
    FakeRam empty; // no game data yet (the title screen)
    int16_t place = 0;
    CHECK(!logic::stackPlace(empty.data(), 0x00120000u, place));
    CHECK_EQ(logic::stackAt(empty.data(), 0), 0u);
}

// The note takes the count's place, and a long name the short note: never longer than the
// counts items_menu.cpp writes there.
TEST(revelation_storage_note_fits)
{
    const auto noted = [](const char *line) {
        char name[96] = {};
        std::snprintf(name, sizeof(name), "%s", line);
        logic::noteBorrowed(name, sizeof(name));
        return std::string(name);
    };
    CHECK_EQ(noted("Potion  x1  +12 stored"), std::string("Potion  from storage"));
    CHECK_EQ(noted("Potion"), std::string("Potion  from storage"));
    CHECK_EQ(noted("Star King's Ceremonial Robe  x1 (+3)"), std::string("Star King's Ceremonial Robe  stored"));
}
