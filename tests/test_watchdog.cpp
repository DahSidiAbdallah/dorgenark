// The play-time watchdog's checks (src/watchdog_logic.h).

#include "check.h"
#include "fake_ram.h"
#include "watchdog_logic.h"

#include <cmath>
#include <string>
#include <vector>

namespace
{
namespace logic = rg::watchdog::logic;

constexpr uint32_t kParty = 0x00130000u, kPool = 0x00120000u, kElements = 0x00100000u, kUsed = 0x00110000u;
constexpr uint32_t kStride = 0x30u, kStacks = 64u;
constexpr uint32_t kItems = 0x00140000u, kNames = 0x00150000u;

// A game with an empty bag (places 0..239) and storage (240..559).
struct Game
{
    FakeRam ram;

    Game()
    {
        ram.put<uint32_t>(logic::kGameData + logic::kGameDataParty, kParty);
        ram.put<uint32_t>(kParty + logic::kPartyPool, kPool);
        ram.put<uint32_t>(kPool + logic::kPoolElements, kElements);
        ram.put<uint32_t>(kPool + logic::kPoolStride, kStride);
        ram.put<uint32_t>(kPool + logic::kPoolSize, kStacks);
        ram.put<uint32_t>(kPool + logic::kPoolUsed, kUsed);
        ram.put<int32_t>(logic::kBagFirst, 0);
        ram.put<int32_t>(logic::kBagLast, 239);
        ram.put<int32_t>(logic::kStorageFirst, 240);
        ram.put<int32_t>(logic::kStorageLast, 559);
        ram.put<int32_t>(logic::kDefaultStackLimit, 99);
    }

    // Item `index`: its kind and name.
    uint32_t item(uint32_t index, int8_t kind, const std::string &name)
    {
        const uint32_t at = kItems + index * 0x20u;
        const uint32_t text = kNames + index * 0x40u;
        ram.put<int8_t>(at + logic::kItemKind, kind);
        ram.put<uint32_t>(at + logic::kItemName, text);
        std::memcpy(ram.data() + text, name.c_str(), name.size() + 1u);
        return at;
    }

    // Stack `index` in use: its item, place and count.
    void stack(uint32_t index, uint32_t item, int16_t place, int16_t count, uint8_t flags = 0u)
    {
        const uint32_t at = kElements + index * kStride;
        ram.put<int16_t>(at + logic::kStackPlace, place);
        ram.put<uint8_t>(at + logic::kStackFlags, flags);
        ram.put<uint32_t>(at + logic::kStackItem, item);
        ram.put<int16_t>(at + logic::kStackCount, count);
        const uint32_t word = kUsed + (index >> 5u) * 4u;
        ram.put<uint32_t>(word, ram.get<uint32_t>(word) | (1u << (index & 31u)));
    }

    void drop(uint32_t index)
    {
        const uint32_t word = kUsed + (index >> 5u) * 4u;
        ram.put<uint32_t>(word, ram.get<uint32_t>(word) & ~(1u << (index & 31u)));
    }
};

} // namespace

TEST(watchdog_no_game_no_problems)
{
    FakeRam ram;
    CHECK(logic::scanItems(ram.data()).empty());
    int64_t money = 0, limit = 0;
    CHECK(!logic::moneyOutOfRange(ram.data(), money, limit));
}

TEST(watchdog_healthy_bag)
{
    Game game;
    const uint32_t potion = game.item(0, 4, "Potion");
    const uint32_t sword = game.item(1, 0, "Desert Claw");
    game.stack(0, potion, 0, 12);
    game.stack(1, sword, 1, 0);      // a weapon's count is not checked
    game.stack(2, potion, 240, 99);  // the storage
    game.stack(3, potion, 600, -5);  // past the storage: key items and the rest, not checked
    CHECK(logic::scanItems(game.ram.data()).empty());
}

TEST(watchdog_two_items_one_square)
{
    Game game;
    const uint32_t potion = game.item(0, 4, "Potion");
    const uint32_t antidote = game.item(1, 4, "Antidote");
    game.stack(0, potion, 41, 5);
    game.stack(5, antidote, 41, 2);
    const auto problems = logic::scanItems(game.ram.data());
    CHECK_EQ(problems.size(), size_t(1));
    if (problems.size() == 1u)
    {
        CHECK(problems[0].kind == logic::ItemProblem::Kind::SharedPlace);
        CHECK(problems[0].inBag);
        CHECK_EQ(problems[0].place, 41);
        CHECK_EQ(problems[0].item, potion);
        CHECK_EQ(problems[0].other, antidote);
        CHECK_EQ(logic::placeText(true, problems[0].place), std::string("bag page 2, square 2"));
        CHECK_EQ(logic::itemName(game.ram.data(), problems[0].other), std::string("\"Antidote\""));
    }

    // The same in the storage, counted from its own first square.
    game.stack(5, antidote, 245, 2);
    game.stack(6, potion, 245, 2);
    const auto stored = logic::scanItems(game.ram.data());
    CHECK_EQ(stored.size(), size_t(1));
    if (stored.size() == 1u)
    {
        CHECK(!stored[0].inBag);
        CHECK_EQ(stored[0].place, 5);
        CHECK_EQ(logic::placeText(false, stored[0].place), std::string("storage square 6"));
    }
}

TEST(watchdog_set_aside_and_unused_stacks_are_left_out)
{
    Game game;
    const uint32_t potion = game.item(0, 4, "Potion");
    game.stack(0, potion, 7, 5);
    game.stack(1, potion, 7, 5, logic::kStackAside);
    game.stack(2, potion, 7, 5);
    game.drop(2);
    CHECK(logic::scanItems(game.ram.data()).empty());
}

TEST(watchdog_counts_out_of_range)
{
    Game game;
    const uint32_t potion = game.item(0, 4, "Potion");
    const uint32_t ore = game.item(1, 11, "Iron Ore");
    const uint32_t bait = game.item(2, 21, "Bait");
    game.stack(0, potion, 0, 0);
    game.stack(1, ore, 1, 150);
    game.stack(2, bait, 2, 99);       // at the limit: fine
    game.stack(3, potion, 300, 0);    // the storage's counts are not checked
    const auto problems = logic::scanItems(game.ram.data());
    CHECK_EQ(problems.size(), size_t(2));
    for (const auto &problem : problems)
    {
        CHECK(problem.kind == logic::ItemProblem::Kind::BadCount);
        CHECK_EQ(problem.limit, 99);
    }
    if (problems.size() == 2u)
    {
        CHECK_EQ(problems[0].count, 0);
        CHECK_EQ(problems[1].count, 150);
        CHECK(problems[0].key() != problems[1].key());
    }

    // A bigger default limit than 99 is the limit.
    game.ram.put<int32_t>(logic::kDefaultStackLimit, 200);
    const auto bigger = logic::scanItems(game.ram.data());
    CHECK_EQ(bigger.size(), size_t(1)); // the potion at 0 only
}

TEST(watchdog_odd_pool_is_not_read)
{
    Game game;
    const uint32_t potion = game.item(0, 4, "Potion");
    game.stack(0, potion, 3, 1);
    game.stack(1, potion, 3, 1);
    game.ram.put<uint32_t>(kPool + logic::kPoolSize, 100000u); // not a pool
    CHECK(logic::scanItems(game.ram.data()).empty());
    game.ram.put<uint32_t>(kPool + logic::kPoolSize, kStacks);
    game.ram.put<int32_t>(logic::kBagLast, -1); // no bag
    CHECK(logic::scanItems(game.ram.data()).empty());
}

TEST(watchdog_item_names)
{
    Game game;
    CHECK_EQ(logic::itemName(game.ram.data(), 0u), std::string("an item"));
    const uint32_t odd = game.item(3, 4, std::string("Ale\x01x"));
    CHECK_EQ(logic::itemName(game.ram.data(), odd), std::string("\"Ale?x\""));
    const uint32_t nameless = game.item(4, 4, "");
    CHECK_EQ(logic::itemName(game.ram.data(), nameless), std::string("an item"));
}

TEST(watchdog_money)
{
    Game game;
    int64_t money = 0, limit = 0;
    game.ram.put<int64_t>(logic::kMoneyLimit, 99999999);
    game.ram.put<int64_t>(kParty + logic::kPartyMoney, 1234);
    CHECK(!logic::moneyOutOfRange(game.ram.data(), money, limit));
    CHECK_EQ(money, int64_t(1234));
    game.ram.put<int64_t>(kParty + logic::kPartyMoney, 99999999);
    CHECK(!logic::moneyOutOfRange(game.ram.data(), money, limit));
    game.ram.put<int64_t>(kParty + logic::kPartyMoney, 100000000);
    CHECK(logic::moneyOutOfRange(game.ram.data(), money, limit));
    game.ram.put<int64_t>(kParty + logic::kPartyMoney, -1);
    CHECK(logic::moneyOutOfRange(game.ram.data(), money, limit));
}

TEST(watchdog_where_the_party_is)
{
    Game game;
    game.ram.put<int32_t>(logic::kGameMode, logic::kModeField);
    game.ram.put<int16_t>(kParty + logic::kPartyPlanet, 2);
    game.ram.put<uint32_t>(kParty + logic::kPartyLocation, 0x00160000u);
    game.ram.put<int16_t>(0x00160000u, 410);
    const logic::Place here = logic::place(game.ram.data());
    CHECK_EQ(here.mode, 6);
    CHECK_EQ(here.planet, 2);
    CHECK_EQ(here.area, 410);
    CHECK_EQ(logic::placeText(here), std::string("in the field, planet 2, area 410"));
    CHECK_EQ(logic::modeText(7), std::string("in a battle"));
    CHECK_EQ(logic::modeText(17), std::string("in the main menu"));
    CHECK_EQ(logic::modeText(3), std::string("on game screen 3"));

    FakeRam empty;
    CHECK_EQ(logic::placeText(logic::place(empty.data())), std::string("on game screen 0"));
}

TEST(watchdog_confirm_waits_and_tells_once)
{
    logic::Confirm confirm(3, 3.0);
    const std::vector<std::string> one{"a"}, none{};
    CHECK(confirm.update(0.0, one).empty());
    CHECK(confirm.update(1.0, one).empty());
    CHECK(confirm.update(2.0, one).empty()); // three checks, but only 2 s
    const auto told = confirm.update(3.0, one);
    CHECK_EQ(told.size(), size_t(1));
    CHECK(confirm.update(4.0, one).empty()); // once

    // Gone in between: starts over, and a key once told stays told.
    logic::Confirm fresh(3, 3.0);
    CHECK(fresh.update(0.0, one).empty());
    CHECK(fresh.update(1.0, one).empty());
    CHECK(fresh.update(2.0, none).empty());
    CHECK(fresh.update(3.0, one).empty());
    CHECK(fresh.update(4.0, one).empty());
    CHECK(fresh.update(5.0, one).empty());
    CHECK_EQ(fresh.update(6.0, one).size(), size_t(1));

    // A key found twice in one check counts once.
    logic::Confirm twice(2, 0.0);
    CHECK(twice.update(0.0, {"b", "b"}).empty());
    CHECK_EQ(twice.update(1.0, {"b", "b"}).size(), size_t(1));
}

namespace
{
using Detector = logic::StutterDetector;

std::vector<logic::Stutter> play(Detector &detector, uint64_t &frame, size_t count, double ms, bool calm = true)
{
    std::vector<logic::Stutter> out;
    for (size_t at = 0u; at < count; ++at)
    {
        if (auto stutter = detector.push(++frame, ms, calm))
        {
            out.push_back(*stutter);
        }
    }
    return out;
}
} // namespace

TEST(watchdog_stutter_in_calm_play)
{
    Detector detector;
    uint64_t frame = 0u;
    CHECK(play(detector, frame, 80, 33.3).empty());
    CHECK(play(detector, frame, 1, 240.0).empty());
    const uint64_t longFrame = frame;
    const auto told = play(detector, frame, Detector::kAfter, 33.3);
    CHECK_EQ(told.size(), size_t(1));
    if (told.size() == 1u)
    {
        CHECK_EQ(told[0].frame, longFrame);
        CHECK(told[0].ms > 239.0);
        CHECK(told[0].usual > 33.0 && told[0].usual < 34.0);
    }
    // And another later.
    CHECK(play(detector, frame, Detector::kBefore, 16.7).empty());
    CHECK(play(detector, frame, 1, 120.0).empty());
    CHECK_EQ(play(detector, frame, Detector::kAfter, 16.7).size(), size_t(1));
}

TEST(watchdog_no_stutter_next_to_a_change_of_scene)
{
    Detector detector;
    uint64_t frame = 0u;
    play(detector, frame, 80, 33.3);
    play(detector, frame, 1, 500.0);
    play(detector, frame, 10, 33.3);
    CHECK(play(detector, frame, 1, 33.3, false).empty()); // the scene changes just after
    CHECK(play(detector, frame, 40, 33.3).empty());

    // Just before: too few calm frames since.
    play(detector, frame, 1, 33.3, false);
    play(detector, frame, 20, 33.3);
    play(detector, frame, 1, 500.0);
    CHECK(play(detector, frame, 40, 33.3).empty());
}

TEST(watchdog_no_stutter_in_slow_or_short_frames)
{
    Detector detector;
    uint64_t frame = 0u;
    play(detector, frame, 80, 50.0);  // a slow scene: not calm play
    play(detector, frame, 1, 400.0);
    CHECK(play(detector, frame, 40, 50.0).empty());

    Detector quick;
    frame = 0u;
    play(quick, frame, 80, 16.7);
    play(quick, frame, 1, 90.0); // under 100 ms
    CHECK(play(quick, frame, 40, 16.7).empty());
}

TEST(watchdog_stutter_followed_by_slow_frames_is_dropped)
{
    Detector detector;
    uint64_t frame = 0u;
    play(detector, frame, 80, 33.3);
    play(detector, frame, 1, 300.0);
    CHECK(play(detector, frame, Detector::kAfter, 60.0).empty()); // the game slowed down after it
}

TEST(watchdog_log_lines)
{
    CHECK(logic::problemLine("[rg] keep items: the hook is missing, see above"));
    CHECK(logic::problemLine("[rg] 0x00143650 is not in the function table"));
    CHECK(logic::problemLine("[vif1] list failed: timeout"));
    CHECK(logic::problemLine("[rg] Revelation Flow: item 01A2 could not be brought from the storage"));
    CHECK(logic::problemLine("[stall] no flip for 15 s (1200 flips so far, VIF1 idle), guest threads:"));
    CHECK(logic::problemLine("[crash] access violation at 0x0000"));
    CHECK(logic::problemLine("[ee] thread 3 ended with pc 0"));
    CHECK(!logic::problemLine("[rg] presenting on the game's flips"));
    CHECK(!logic::problemLine("[watch] ITEMS: two items in one square: failed"));
    CHECK(!logic::problemLine("[gfx] 60.0 fps, depth lost 3, tested after 2"));
    CHECK(!logic::problemLine("no tag here, failed"));
    CHECK(!logic::problemLine(""));

    CHECK_EQ(logic::lineShape("[rg] item 01A2 at 0x00143650, 15 s"), std::string("[rg] item # at #, # s"));
    CHECK_EQ(logic::lineShape("[rg] item 0042 lost"), logic::lineShape("[rg] item 0077 lost"));
}

TEST(watchdog_log_pieces)
{
    std::string pending = "[rg] one\r\n[rg] two\n[rg] thr";
    const auto lines = logic::takeLines(pending);
    CHECK_EQ(lines.size(), size_t(2));
    if (lines.size() == 2u)
    {
        CHECK_EQ(lines[0], std::string("[rg] one"));
        CHECK_EQ(lines[1], std::string("[rg] two"));
    }
    CHECK_EQ(pending, std::string("[rg] thr"));
    pending += "ee\n";
    const auto rest = logic::takeLines(pending);
    CHECK_EQ(rest.size(), size_t(1));
    CHECK(pending.empty());
}

TEST(watchdog_report_entry)
{
    CHECK_EQ(logic::playTime(0.0), std::string("0:00"));
    CHECK_EQ(logic::playTime(725.9), std::string("12:05"));
    CHECK_EQ(logic::playTime(-3.0), std::string("0:00"));
    const std::string text = logic::entry(65.0, "ITEMS: two items in one square", "one item a square",
                                          "bag page 1, square 3 holds both", "in the field");
    CHECK_EQ(text, std::string("[1:05] ITEMS: two items in one square\n"
                               "  Checked: one item a square\n"
                               "  Wrong:   bag page 1, square 3 holds both\n"
                               "  Where:   in the field\n\n"));
    CHECK(logic::entry(1.0, "t", "c", "w", "").find("Where") == std::string::npos);
}

namespace
{
// A person's record at `at`: who, kind and place, as the corner map's pass reads it.
void person(FakeRam &ram, uint32_t at, int16_t id, int16_t kind, float x, float z)
{
    ram.put<int16_t>(at + logic::kPersonId, id);
    ram.put<int16_t>(at + logic::kPersonKind, kind);
    ram.put<float>(at + logic::kPersonPlace, x);
    ram.put<float>(at + logic::kPersonPlace + 4u, 0.0f);
    ram.put<float>(at + logic::kPersonPlace + 8u, z);
}

std::vector<logic::MapPerson> pass(FakeRam &ram, const std::vector<std::pair<uint32_t, bool>> &drawn)
{
    std::vector<logic::MapPerson> out;
    for (const auto &[record, copy] : drawn)
    {
        logic::MapPerson read;
        if (logic::mapPerson(ram.data(), record, copy, read))
        {
            out.push_back(read);
        }
    }
    return out;
}
} // namespace

TEST(watchdog_map_people_each_once)
{
    FakeRam ram;
    person(ram, 0x00200000u, 12, 6, 10.0f, 20.0f);   // a shopkeeper
    person(ram, 0x00200058u, 13, 0, 40.0f, 20.0f);   // someone else
    person(ram, 0x00200100u, 14, 6, 10.5f, 20.0f);   // a second shop beside the first
    CHECK(logic::doubleMarks(pass(ram, {{0x00200000u, false}, {0x00200058u, false}, {0x00200100u, true}})).empty());
    // One record drawn twice in a pass (two sprites for one person) is one mark.
    CHECK(logic::doubleMarks(pass(ram, {{0x00200000u, false}, {0x00200000u, false}})).empty());
    CHECK(logic::doubleMarks({}).empty());
}

TEST(watchdog_map_shopkeeper_with_a_copy_left_behind)
{
    FakeRam ram;
    person(ram, 0x00200000u, 12, 6, 13.0f, 24.0f);   // the shopkeeper as he walks
    person(ram, 0x00300000u, 12, 6, 10.0f, 20.0f);   // the copy remembered where he stood
    const auto found = logic::doubleMarks(pass(ram, {{0x00200000u, false}, {0x00300000u, true}}));
    CHECK_EQ(found.size(), size_t(1));
    CHECK_EQ(found[0].id, int16_t(12));
    CHECK_EQ(found[0].count, 2);
    CHECK(found[0].copy);
    CHECK(found[0].apart > 4.99f && found[0].apart < 5.01f);
    CHECK_EQ(found[0].key(), std::string("map:12:4"));
    CHECK_EQ(logic::doubleMarkText(found[0]),
             std::string("person 12 (a shop or a pointer above the head) has 2 marks on the corner map, 5 apart; "
                         "one is the copy remembered from an earlier visit"));
}

TEST(watchdog_map_lent_kind_is_the_same_person)
{
    FakeRam ram;
    // The pass lends a person with an orb the pointer's bit (kind | 2) while it draws them.
    person(ram, 0x00200000u, 30, 2, 1.0f, 1.0f);
    person(ram, 0x00210000u, 30, 0, 1.0f, 1.0f);
    const auto found = logic::doubleMarks(pass(ram, {{0x00200000u, false}, {0x00210000u, false}}));
    CHECK_EQ(found.size(), size_t(1));
    CHECK(!found[0].copy);
    CHECK_EQ(logic::doubleMarkText(found[0]), std::string("person 30 has 2 marks on the corner map, 0 apart"));
    // Another kind under the same id is someone else.
    person(ram, 0x00210000u, 30, 4, 1.0f, 1.0f);
    CHECK(logic::doubleMarks(pass(ram, {{0x00200000u, false}, {0x00210000u, false}})).empty());
}

TEST(watchdog_map_odd_records_are_left_out)
{
    FakeRam ram;
    person(ram, 0x00200000u, -1, 6, 1.0f, 1.0f);     // no id
    person(ram, 0x00210000u, -1, 6, 1.0f, 1.0f);
    person(ram, 0x00220000u, 5, 6, std::nanf(""), 1.0f);
    person(ram, 0x00230000u, 5, 6, 1.0f, 1.0f);
    logic::MapPerson read;
    CHECK(!logic::mapPerson(ram.data(), 0u, false, read));
    CHECK(!logic::mapPerson(ram.data(), logic::kRamSize - 0x10u, false, read));
    CHECK(!logic::mapPerson(ram.data(), 0x00220000u, false, read));
    CHECK(logic::doubleMarks(pass(ram, {{0x00200000u, false}, {0x00210000u, false}, {0x00220000u, false},
                                        {0x00230000u, false}}))
              .empty());
}

TEST(watchdog_map_person_zero_is_no_one)
{
    FakeRam ram;
    // Dah's second report: "person 0" three times at one place, all the game's own records.
    person(ram, 0x00200000u, 0, 0, 0.0f, 0.0f);
    person(ram, 0x00200058u, 0, 0, 0.0f, 0.0f);
    person(ram, 0x002000B0u, 0, 0, 0.0f, 0.0f);
    CHECK(logic::doubleMarks(pass(ram, {{0x00200000u, false}, {0x00200058u, false}, {0x002000B0u, false}})).empty());
    // A real person beside them, drawn with a copy, is still told.
    person(ram, 0x00300000u, 22196, 6, 5.0f, 5.0f);
    person(ram, 0x00310000u, 22196, 6, 5.0f, 5.0f);
    const auto found = logic::doubleMarks(
        pass(ram, {{0x00200000u, false}, {0x00200058u, false}, {0x00300000u, false}, {0x00310000u, true}}));
    CHECK_EQ(found.size(), size_t(1));
    CHECK_EQ(found[0].id, int16_t(22196));
}

TEST(watchdog_stutters_only_on_steady_screens)
{
    CHECK(logic::steadyMode(logic::kModeField));
    CHECK(logic::steadyMode(logic::kModeBattle));
    CHECK(logic::steadyMode(logic::kModeMainMenu));
    CHECK(logic::steadyMode(logic::kModeFactory));
    // Dah's second report: 417 and 684 ms on a transporter's warp (11), after screen 19.
    CHECK(!logic::steadyMode(logic::kModeWarp));
    CHECK(!logic::steadyMode(19));
    CHECK(!logic::steadyMode(13));
    CHECK(!logic::steadyMode(-1));
    CHECK_EQ(logic::modeText(logic::kModeWarp), std::string("on a transporter's warp"));
    CHECK_EQ(logic::modeText(19), std::string("on game screen 19"));
}

namespace
{
// Frames of `ms` each into the detector; the dips it tells.
std::vector<logic::Dip> feed(logic::DipDetector &dips, uint64_t &frame, int count, double ms, double aim, int scene)
{
    std::vector<logic::Dip> told;
    for (int i = 0; i < count; ++i)
    {
        if (std::optional<logic::Dip> dip = dips.push(frame++, ms, aim, scene))
        {
            told.push_back(*dip);
        }
    }
    return told;
}
constexpr double kAim60 = logic::kVblankMs;
} // namespace

TEST(watchdog_dip_in_a_story_scene)
{
    logic::DipDetector dips;
    uint64_t frame = 0u;
    CHECK(feed(dips, frame, 300, 16.7, kAim60, logic::kModeField).empty());
    // A cutscene at about 30 fps for 4 seconds, where the game aims at 60.
    CHECK(feed(dips, frame, 120, 33.4, kAim60, logic::kSceneStory).empty());
    CHECK(dips.open());
    const std::vector<logic::Dip> told = feed(dips, frame, 120, 16.7, kAim60, logic::kModeField);
    CHECK_EQ(told.size(), size_t{1});
    const logic::Dip &dip = told.front();
    CHECK_EQ(dip.scene, logic::kSceneStory);
    CHECK(dip.seconds > 3.5 && dip.seconds < 5.0);
    CHECK(dip.averageMs > 28.0 && dip.averageMs < 34.0);
    CHECK(dip.worstMs > 33.0 && dip.worstMs < 34.0);
    CHECK(dip.aimMs > 16.0 && dip.aimMs < 17.0);
    CHECK_EQ(dip.firstFrame, uint64_t{300});
    CHECK(!dips.open());
    const std::string text = logic::dipText(dip);
    CHECK(text.find("the game aims at 17 ms a frame (60 fps)") != std::string::npos);
    CHECK(text.find("the slowest 33 ms") != std::string::npos);
    CHECK_EQ(logic::sceneText(dip.scene), std::string("a story scene (a voice line was playing)"));
}

TEST(watchdog_dip_not_for_one_long_frame)
{
    logic::DipDetector dips;
    uint64_t frame = 0u;
    // Long single frames (a stutter, a load) now and then: not a dip.
    for (int round = 0; round < 20; ++round)
    {
        CHECK(feed(dips, frame, 40, 16.7, kAim60, logic::kModeBattle).empty());
        CHECK(feed(dips, frame, 1, 700.0, kAim60, logic::kModeBattle).empty());
        CHECK(!dips.open());
    }
    CHECK(!dips.finish());
}

TEST(watchdog_dip_too_short_is_not_told)
{
    logic::DipDetector dips;
    uint64_t frame = 0u;
    feed(dips, frame, 100, 16.7, kAim60, logic::kModeField);
    // Under a second slow, then back: shorter than 2 s in all.
    CHECK(feed(dips, frame, 25, 30.0, kAim60, logic::kModeField).empty());
    CHECK(feed(dips, frame, 100, 16.7, kAim60, logic::kModeField).empty());
}

TEST(watchdog_dip_aim_follows_the_game)
{
    logic::DipDetector dips;
    uint64_t frame = 0u;
    // A movie or the 30 fps mode aims at two vblanks: 30 fps there is no dip.
    CHECK(feed(dips, frame, 300, 33.4, 2.0 * kAim60, logic::kSceneMovie).empty());
    CHECK(!dips.open());
    // 20 fps there is.
    CHECK(feed(dips, frame, 120, 50.0, 2.0 * kAim60, logic::kSceneMovie).empty());
    CHECK(dips.open());
    const std::optional<logic::Dip> dip = dips.finish();
    CHECK(dip.has_value());
    CHECK_EQ(dip->scene, logic::kSceneMovie);
    CHECK(dip->aimMs > 33.0 && dip->aimMs < 34.0);
    CHECK(logic::dipText(*dip).find("(30 fps)") != std::string::npos);
}

TEST(watchdog_dip_names_every_scene_it_took_in)
{
    logic::DipDetector dips;
    uint64_t frame = 0u;
    feed(dips, frame, 60, 16.7, kAim60, logic::kModeBattle);
    feed(dips, frame, 150, 40.0, kAim60, logic::kSceneAbility);
    feed(dips, frame, 40, 40.0, kAim60, logic::kModeBattle);
    const std::optional<logic::Dip> dip = dips.finish();
    CHECK(dip.has_value());
    CHECK_EQ(dip->scene, logic::kSceneAbility);
    CHECK_EQ(dip->others.size(), size_t{1});
    CHECK_EQ(logic::dipScenes(*dip), std::string("an ability or special attack in battle; it also took in a battle"));
}

TEST(watchdog_dip_odd_frames_are_left_out)
{
    logic::DipDetector dips;
    uint64_t frame = 0u;
    CHECK(!dips.push(frame++, -1.0, kAim60, logic::kModeField));
    CHECK(!dips.push(frame++, 0.0, kAim60, logic::kModeField));
    CHECK(!dips.push(frame++, std::nan(""), kAim60, logic::kModeField));
    CHECK(!dips.push(frame++, 16.7, 0.0, logic::kModeField));
    CHECK(dips.recentMs() == 0.0);
}

TEST(watchdog_scene_of_a_frame)
{
    CHECK_EQ(logic::sceneOf(logic::kModeBattle, true, true, true), logic::kSceneMovie);
    CHECK_EQ(logic::sceneOf(logic::kModeBattle, false, true, true), logic::kSceneAbility);
    CHECK_EQ(logic::sceneOf(logic::kModeField, false, false, true), logic::kSceneStory);
    CHECK_EQ(logic::sceneOf(logic::kModeField, false, false, false), logic::kModeField);
    CHECK_EQ(logic::sceneText(logic::kModeMainMenu), std::string("the main menu"));
    CHECK_EQ(logic::sceneText(19), std::string("game screen 19"));
    CHECK_EQ(logic::fpsText(16.683), std::string("60 fps"));
    CHECK_EQ(logic::fpsText(0.0), std::string("0 fps"));
}
