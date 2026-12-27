// The maps' people, orbs and kept marks (src/square_minimap_logic.h).

#include "check.h"
#include "fake_ram.h"
#include "square_minimap_logic.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <sstream>
#include <vector>

namespace
{

namespace logic = rg::squareminimap::logic;

constexpr uint32_t kSave = 0x00200000u;
constexpr uint32_t kPerson = 0x00300000u;

// A fake save with the given save flags on.
void setSaveFlag(FakeRam &ram, int32_t id)
{
    ram.put<uint32_t>(0x004B8B30u + 0x10u, kSave);
    const uint32_t at = kSave + 0x28u + (static_cast<uint32_t>(id) >> 3);
    ram.put<uint8_t>(at, static_cast<uint8_t>(ram.get<uint8_t>(at) | (1u << (id & 7))));
}

// A person record with these orb bits, and each orb's own flag id.
void makePerson(FakeRam &ram, int32_t flags, const int16_t (&ids)[4])
{
    ram.put<int32_t>(kPerson + logic::kPersonFlags, flags);
    for (int orb = 0; orb < 4; ++orb)
        ram.put<int16_t>(kPerson + logic::kOrbFlags + static_cast<uint32_t>(orb) * 2u, ids[orb]);
}

logic::Mark mark(char kind, int32_t area, int32_t block, const std::string &map, uint8_t fill)
{
    logic::Mark m;
    m.chest = kind == 'C';
    m.quarry = kind == 'Q';
    m.area = area;
    m.blockId = block;
    m.map = map;
    for (uint32_t i = 0; i < logic::kMarkBytes; ++i)
        m.bytes[i] = static_cast<uint8_t>(fill + i);
    return m;
}

} // namespace

// The corner map stands still: a small place in the middle wherever the leader is, a wide
// one where most of it shows until the leader nears the square's edge.
TEST(minimap_factory_halls_on_the_teleport_page)
{
    const std::string factory = "\x83\x74\x83\x40\x83\x4E\x83\x67\x83\x8A\x81\x5B", hall = factory + "\x8D\x48\x8F\xEA" "3";
    CHECK(logic::onDrawnMap(hall, factory, true));
    CHECK(!logic::onDrawnMap(hall, factory, false)); // the field's own maps, as before
    CHECK(!logic::onDrawnMap(factory, hall, true));
    CHECK(!logic::onDrawnMap(factory + "2", factory, true));
    CHECK(logic::onDrawnMap("a", "a", false) && !logic::onDrawnMap("ab", "a", true));
}

TEST(minimap_holds_still)
{
    std::vector<uint8_t> cells(20 * 10 * 3, 0xFFu);
    const auto fill = [&](int x, int y) { cells[(y * 20 + x) * 3] = 0u; };
    for (int x = 2; x <= 11; ++x)
        fill(x, 1 + (x - 2) / 2 + (x == 11 ? 1 : 0));
    fill(18, 1); // another place, apart
    logic::Place p = logic::mapPlace(cells.data(), 20, 10, 16, 0, 100.0f, 60.0f);
    CHECK(p.filled && p.low[0] == 32.0f && p.top[0] == 192.0f && p.low[1] == 16.0f && p.top[1] == 112.0f);
    CHECK(logic::mapWindow(p) == 230.0f);
    float middle[2] = {0.0f, 0.0f};
    logic::mapMiddle(p, {40.0f, 20.0f}, 230.0f, false, middle);
    CHECK(middle[0] == 112.0f && middle[1] == 64.0f);
    logic::mapMiddle(p, {180.0f, 100.0f}, 230.0f, true, middle);
    CHECK(middle[0] == 112.0f && middle[1] == 64.0f);
    // Off the art the arrow stays in the square.
    logic::mapMiddle(p, {400.0f, 64.0f}, 230.0f, true, middle);
    CHECK(middle[0] == 299.0f && middle[1] == 64.0f);

    p = logic::mapPlace(cells.data(), 20, 10, 16, 2, 220.0f, 100.0f);
    CHECK(p.low[0] == 128.0f && p.top[0] == 288.0f && p.low[1] == 48.0f && p.top[1] == 144.0f);
    p = logic::mapPlace(cells.data(), 20, 10, 16, 1, 60.0f, 220.0f);
    CHECK(p.wide == 10 && p.low[0] == 16.0f && p.top[0] == 112.0f && p.low[1] == 128.0f && p.top[1] == 288.0f);
    p = logic::mapPlace(cells.data(), 20, 10, 16, 0, 300.0f, 20.0f);
    CHECK(p.low[0] == 288.0f && p.top[0] == 304.0f && p.low[1] == 16.0f && p.top[1] == 32.0f);
    std::fill(cells.begin(), cells.end(), uint8_t{0xFFu});
    CHECK(!logic::mapPlace(cells.data(), 20, 10, 16, 0, 0.0f, 0.0f).filled);

    // A road 60 cells long: the square stands while the leader walks, then moves on.
    std::vector<uint8_t> road(60 * 3, 0u);
    p = logic::mapPlace(road.data(), 60, 1, 16, 0, 20.0f, 8.0f);
    CHECK(logic::mapWindow(p) == 288.0f);
    logic::mapMiddle(p, {20.0f, 8.0f}, 288.0f, false, middle);
    const float stood = middle[0];
    CHECK(std::fabs(stood - 20.0f) <= 72.0f && middle[1] == 8.0f);
    logic::mapMiddle(p, {stood + 100.0f, 8.0f}, 288.0f, true, middle);
    CHECK(middle[0] == stood);
    logic::mapMiddle(p, {stood + 112.0f, 8.0f}, 288.0f, true, middle);
    CHECK(middle[0] > stood + 30.0f && std::fabs(middle[0] - stood - 112.0f) <= 72.0f);
}

TEST(minimap_built_stairs_only)
{
    // Gladius Towers' flights, then Juraika's slopes (measured 2026-12-17).
    CHECK(logic::builtStair(407.0f * 95.0f, 407.0f, 95.0f, 1.0f));
    CHECK(logic::builtStair(0.97f * 106.0f * 214.0f, 106.0f, 214.0f, 1.0f));
    CHECK(!logic::builtStair(0.5f * 157.0f * 198.0f, 157.0f, 198.0f, 0.924f));
    CHECK(!logic::builtStair(0.5f * 238.0f * 68.0f, 238.0f, 68.0f, 0.996f));
}

TEST(minimap_orb_colours)
{
    uint32_t rgb[3] = {};
    CHECK(!logic::orbColour(0, rgb));
    CHECK(!logic::orbColour(0x1, rgb)); // the map's own bit is no orb

    CHECK(logic::orbColour(0x2, rgb)); // Factory blueprints: orange
    CHECK_EQ(rgb[0], 0xFFu);
    CHECK_EQ(rgb[1], 0x60u);
    CHECK_EQ(rgb[2], 0x10u);

    CHECK(logic::orbColour(0x4, rgb)); // Info Edge memos: blue
    CHECK_EQ(rgb[0], 0x3Cu);
    CHECK_EQ(rgb[2], 0xFFu);

    CHECK(logic::orbColour(0x8, rgb)); // green
    CHECK_EQ(rgb[1], 0xF0u);

    CHECK(logic::orbColour(0x10, rgb)); // pink
    CHECK_EQ(rgb[0], 0xF0u);
    CHECK_EQ(rgb[2], 0xF0u);

    CHECK(logic::orbColour(0x2 | 0x10, rgb)); // two orbs: the last bit wins, as the game draws
    CHECK_EQ(rgb[0], 0xF0u);
    CHECK_EQ(rgb[1], 0x50u);
}

TEST(minimap_save_flag_needs_a_save)
{
    FakeRam ram;
    CHECK(!logic::saveFlag(ram.data(), 0x5A7)); // no save yet
    setSaveFlag(ram, 0x5A7);
    CHECK(logic::saveFlag(ram.data(), 0x5A7));
    CHECK(!logic::saveFlag(ram.data(), 0x5A6));
    CHECK(!logic::saveFlag(ram.data(), 0));     // ids 0 and -1 are "no flag"
    CHECK(!logic::saveFlag(ram.data(), -1));
    CHECK(!logic::saveFlag(ram.data(), 0x800)); // past the save's flags
}

TEST(minimap_orb_shown_while_its_flag_is_on)
{
    // Ulbor in Salgin (Dah, 2026-12-13): blue orb drawn over his head, its flag 712 on. He is
    // still to be talked to, so he stays on the maps; the flag doesn't hide him.
    FakeRam ram;
    makePerson(ram, 0x1 | 0x4, {0, 0x712, 0, 0});
    setSaveFlag(ram, 0x712);
    const uint8_t *person = ram.data() + kPerson;
    CHECK_EQ(logic::orbsLeft(person), 0x1 | 0x4);
    CHECK(logic::orbState(person, 1) == logic::OrbState::Offered);
    CHECK(logic::keptForOtherMaps(logic::orbsLeft(person), 0, false, false));
}

TEST(minimap_orb_follows_the_games_bits)
{
    FakeRam ram;
    makePerson(ram, 0x1 | 0x2 | 0x4, {0x5A7, 0x71A, -1, 0});
    ram.put<uint32_t>(0x004B8B30u + 0x10u, kSave);
    const uint8_t *person = ram.data() + kPerson;
    CHECK_EQ(logic::orbsLeft(person), 0x1 | 0x2 | 0x4);
    // Save flags never change what the game shows.
    setSaveFlag(ram, 0x5A7);
    setSaveFlag(ram, 0x71A);
    CHECK_EQ(logic::orbsLeft(person), 0x1 | 0x2 | 0x4);
    // The game takes the bit away: the orb is gone from the maps too.
    ram.put<int32_t>(kPerson + logic::kPersonFlags, 0x1);
    CHECK_EQ(logic::orbsLeft(person) & logic::kOrbBits, 0);
    CHECK(!logic::keptForOtherMaps(logic::orbsLeft(person), 0, true, true));
}

TEST(minimap_orb_report_states)
{
    FakeRam ram;
    // Orange offered (bit on, flag on), blue not offered (flag but no bit), green none (no
    // flag), pink not offered with its flag off.
    makePerson(ram, 0x1 | 0x2, {0x5A7, 0x71A, 0, 0x123});
    setSaveFlag(ram, 0x5A7);
    const uint8_t *person = ram.data() + kPerson;
    CHECK(logic::orbState(person, 0) == logic::OrbState::Offered);
    CHECK(logic::orbState(person, 1) == logic::OrbState::NotOffered);
    CHECK(logic::orbState(person, 2) == logic::OrbState::None);
    CHECK(logic::orbState(person, 3) == logic::OrbState::NotOffered);
    CHECK(logic::orbState(person, 4) == logic::OrbState::None);
    CHECK(logic::orbState(person, -1) == logic::OrbState::None);
    CHECK_EQ(logic::orbReport(ram.data(), person), std::string("orange, Factory blueprint (flag 5A7 on): offered now; "
                                                               "blue, Info Edge memo (flag 71A off): not offered now; "
                                                               "pink (flag 123 off): not offered now"));
}

TEST(minimap_orb_report_empty_without_orbs)
{
    FakeRam ram;
    makePerson(ram, 0x1 | 0x1E, {-1, 0, -1, 0x800}); // no flag in range: no orb
    ram.put<uint32_t>(0x004B8B30u + 0x10u, kSave);
    CHECK(logic::orbReport(ram.data(), ram.data() + kPerson).empty());
    // No save loaded: the flag reads off, the orb bit still says offered.
    FakeRam none;
    makePerson(none, 0x4, {0, 0x71A, 0, 0});
    CHECK_EQ(logic::orbReport(none.data(), none.data() + kPerson),
             std::string("blue, Info Edge memo (flag 71A off): offered now"));
}

TEST(minimap_orb_without_a_flag_stays)
{
    FakeRam ram;
    makePerson(ram, 0x8, {-1, -1, 0, -1});
    setSaveFlag(ram, 0x100);
    CHECK_EQ(logic::orbsLeft(ram.data() + kPerson), 0x8);
}

TEST(minimap_taken_orb_leaves_the_maps_while_its_flag_is_on)
{
    // Ulbor (22234): blue orb offered. Once the flag learned for him is on, his orb is off our
    // maps; the game's own bits (the orb over his head) are not touched.
    FakeRam ram;
    makePerson(ram, 0x1 | 0x4, {0, 0x712, 0, 0});
    ram.put<int16_t>(kPerson, 22234);
    setSaveFlag(ram, 0x712);
    const uint8_t *person = ram.data() + kPerson;
    std::vector<logic::TakenOrb> taken = {{22234, 0x1A3, 0x4}, {25233, 0x701, 0x2}};
    CHECK_EQ(logic::orbsOnMaps(ram.data(), person, taken), 0x1 | 0x4); // not taken yet
    setSaveFlag(ram, 0x1A3);
    CHECK_EQ(logic::orbsOnMaps(ram.data(), person, taken), 0x1);
    CHECK_EQ(logic::orbsLeft(person), 0x1 | 0x4);
    CHECK(!logic::keptForOtherMaps(logic::orbsOnMaps(ram.data(), person, taken), 0, false, false));
    // An earlier save, without the flag: back on the maps.
    FakeRam earlier;
    makePerson(earlier, 0x1 | 0x4, {0, 0x712, 0, 0});
    earlier.put<int16_t>(kPerson, 22234);
    setSaveFlag(earlier, 0x712);
    CHECK_EQ(logic::orbsOnMaps(earlier.data(), earlier.data() + kPerson, taken), 0x1 | 0x4);
    // Someone else's learned flag does nothing to him.
    CHECK_EQ(logic::takenOrbs(ram.data(), 25233, taken), 0);
}

TEST(minimap_taken_orb_only_the_orbs_offered_then)
{
    // Orange and blue offered; the flag was learned when only blue was: orange stays.
    FakeRam ram;
    makePerson(ram, 0x2 | 0x4, {0x5A7, 0x71A, 0, 0});
    ram.put<int16_t>(kPerson, 100);
    setSaveFlag(ram, 0x300);
    const std::vector<logic::TakenOrb> taken = {{100, 0x300, 0x4}};
    CHECK_EQ(logic::orbsOnMaps(ram.data(), ram.data() + kPerson, taken), 0x2);
}

TEST(minimap_learn_taken)
{
    FakeRam ram;
    makePerson(ram, 0x1 | 0x4, {0, 0x712, 0, 0});
    ram.put<int16_t>(kPerson, 22234);
    const uint8_t *person = ram.data() + kPerson;
    std::vector<logic::TakenOrb> taken;
    CHECK(logic::learnTaken(taken, person, 0x1A3));
    CHECK_EQ(taken.size(), size_t{1});
    CHECK_EQ(taken[0].person, int16_t{22234});
    CHECK_EQ(taken[0].orbs, 0x4);
    CHECK(!logic::learnTaken(taken, person, 0x1A3)); // known
    CHECK(!logic::learnTaken(taken, person, 0x712)); // his own orb flag: can offer, not taken
    CHECK(!logic::learnTaken(taken, person, 0));
    CHECK(!logic::learnTaken(taken, person, 0x800));
    CHECK(logic::learnTaken(taken, person, 0x1A4));
    CHECK(logic::learnTaken(taken, person, 0x1A5));
    CHECK(logic::learnTaken(taken, person, 0x1A6));
    CHECK(!logic::learnTaken(taken, person, 0x1A7)); // four per person at most
    CHECK_EQ(taken.size(), size_t{4});
    // No orb offered, or no id: nothing learned.
    FakeRam plain;
    makePerson(plain, 0x1, {0, 0x712, 0, 0});
    plain.put<int16_t>(kPerson, 5);
    CHECK(!logic::learnTaken(taken, plain.data() + kPerson, 0x1B0));
    FakeRam nobody;
    makePerson(nobody, 0x4, {0, 0x712, 0, 0});
    CHECK(!logic::learnTaken(taken, nobody.data() + kPerson, 0x1B0));
    CHECK_EQ(taken.size(), size_t{4});
}

TEST(minimap_talk_is_the_nearest_orb_person_in_reach)
{
    const float at[3] = {1000.0f, 50.0f, 1000.0f};
    std::vector<logic::Nearby> people = {
        {10, 0x4, {1300.0f, 50.0f, 1000.0f}},  // 300 away
        {11, 0x2, {1100.0f, 60.0f, 1050.0f}},  // about 112 away: nearest
        {12, 0x0, {1000.0f, 50.0f, 1010.0f}},  // closer, but no orb
        {13, 0x4, {1010.0f, 400.0f, 1000.0f}}, // one floor up
        {0, 0x4, {1000.0f, 50.0f, 1001.0f}},   // no id
    };
    CHECK_EQ(logic::nearestTalk(people, at), 1);
    people[1].orbs = 0;
    CHECK_EQ(logic::nearestTalk(people, at), 0);
    people[0].place[0] = 1700.0f; // 700 away: out of reach
    CHECK_EQ(logic::nearestTalk(people, at), -1);
    CHECK_EQ(logic::nearestTalk({}, at), -1);
    // Still found, with how far, for the log.
    float apart = 0.0f;
    CHECK_EQ(logic::nearestOrb(people, at, apart), 0);
    CHECK(apart > 699.0f && apart < 701.0f);
    CHECK_EQ(logic::nearestOrb({}, at, apart), -1);
}

TEST(minimap_flags_turned_on)
{
    uint8_t before[0x100] = {}, after[0x100] = {};
    before[0x22] = 0x01; // 0x110 on already
    after[0x22] = 0x05;  // 0x112 turned on
    after[0x40] = 0x80;  // 0x207 turned on
    after[0x10] = 0x00;  // a flag turned off is not counted
    before[0x10] = 0x01;
    const std::vector<int16_t> on = logic::flagsTurnedOn(before, after, sizeof(after));
    CHECK_EQ(on.size(), size_t{2});
    CHECK_EQ(on[0], int16_t{0x112});
    CHECK_EQ(on[1], int16_t{0x207});
    // A save loaded: far more than a talk turns on, so nothing.
    uint8_t loaded[0x100];
    std::memset(loaded, 0xFF, sizeof(loaded));
    CHECK(logic::flagsTurnedOn(before, loaded, sizeof(loaded)).empty());
}

TEST(minimap_talk_reward_takes_the_person_off_every_map)
{
    // Dah, 2026-12-13: Ulbor offers his blue orb, Dah talks to him and gets the memo, and he
    // must leave every map while the orb over his head stays the game's.
    FakeRam ram;
    makePerson(ram, 0x1 | 0x4, {0, 0x712, 0, 0});
    ram.put<int16_t>(kPerson, 22234);
    setSaveFlag(ram, 0x712);
    const uint8_t *person = ram.data() + kPerson;
    std::vector<logic::TakenOrb> taken;
    CHECK(logic::keptForOtherMaps(logic::orbsOnMaps(ram.data(), person, taken), 0, false, false));

    // The talk: the flags before and after, the leader 1.5 m from him.
    uint8_t before[0x100];
    std::memcpy(before, ram.data() + kSave + 0x28u, sizeof(before));
    setSaveFlag(ram, 0x1A3);
    const std::vector<int16_t> on = logic::flagsTurnedOn(before, ram.data() + kSave + 0x28u, sizeof(before));
    CHECK_EQ(on.size(), size_t{1});
    const std::vector<logic::Nearby> near = {{22234, logic::orbsOnMaps(ram.data(), person, taken), {300.0f, 0.0f, 0.0f}}};
    const float leader[3] = {0.0f, 20.0f, 0.0f};
    CHECK_EQ(logic::nearestTalk(near, leader), 0);
    CHECK(logic::learnTaken(taken, person, on[0]));

    // Off every map (each map asks orbsOnMaps and keptForOtherMaps); the game's bits as they were.
    CHECK_EQ(logic::orbsOnMaps(ram.data(), person, taken) & logic::kOrbBits, 0);
    CHECK(!logic::keptForOtherMaps(logic::orbsOnMaps(ram.data(), person, taken), 0, true, true));
    CHECK_EQ(logic::orbsLeft(person), 0x1 | 0x4);
    // Kept across sessions.
    std::stringstream file;
    logic::writeTaken(file, taken);
    std::vector<logic::TakenOrb> back;
    logic::readTaken(file, back);
    CHECK_EQ(logic::orbsOnMaps(ram.data(), person, back) & logic::kOrbBits, 0);
}

TEST(minimap_reward_had_before_learned_from_a_talk_again)
{
    // Dah, 2026-12-13: Ulbor gave his memo before the learning came in; his orb is still
    // offered as the game has it and he stayed on every map. Talked to again, he gives
    // nothing: the talk turns no flag on, and the one flag the game found on that is not an
    // orb flag nor the field's own is his reward check. Off every map, in this save and any
    // other that has it on; in a save before the reward he is back.
    FakeRam ram;
    makePerson(ram, 0x1 | 0x4, {0, 0x712, 0, 0});
    ram.put<int16_t>(kPerson, 22234);
    setSaveFlag(ram, 0x712);
    setSaveFlag(ram, 0x6E1); // another person's orb flag
    setSaveFlag(ram, 0x7A3); // his reward, had long ago
    setSaveFlag(ram, 0x050); // checked by the field all the time
    const uint8_t *person = ram.data() + kPerson;
    std::vector<logic::TakenOrb> taken;
    CHECK(logic::keptForOtherMaps(logic::orbsOnMaps(ram.data(), person, taken), 0, false, false));
    // Nothing learned: the line says nothing (it no longer asks for another talk).
    CHECK(logic::rewardCheckReport(ram.data(), 22234, taken).empty());

    const std::vector<logic::FlagRead> reads = {
        {0x712, true}, {0x6E1, true}, {0x050, true}, {0x7A3, true}, {0x101, false}, {0x7A3, true}};
    const std::vector<int16_t> notIt = {0x6E1, 0x050};
    CHECK_EQ(logic::rewardCheckCandidates(person, reads, {}, notIt).size(), size_t{1});
    const int16_t check = logic::rewardCheckFromTalk(person, reads, {}, notIt);
    CHECK_EQ(check, int16_t{0x7A3});
    CHECK(logic::learnTaken(taken, person, check));

    // Off every map; the game's bits (the orb over his head) as they were.
    CHECK_EQ(logic::orbsOnMaps(ram.data(), person, taken) & logic::kOrbBits, 0);
    CHECK(!logic::keptForOtherMaps(logic::orbsOnMaps(ram.data(), person, taken), 0, true, true));
    CHECK_EQ(logic::orbsLeft(person), 0x1 | 0x4);
    CHECK_EQ(logic::rewardCheckReport(ram.data(), 22234, taken), std::string("reward check flag 7A3 on: had, off our maps"));
    // Kept across sessions, and so for a save loaded later without talking again.
    std::stringstream file;
    logic::writeTaken(file, taken);
    std::vector<logic::TakenOrb> back;
    logic::readTaken(file, back);
    FakeRam later;
    makePerson(later, 0x1 | 0x4, {0, 0x712, 0, 0});
    later.put<int16_t>(kPerson, 22234);
    setSaveFlag(later, 0x712);
    setSaveFlag(later, 0x7A3);
    CHECK_EQ(logic::orbsOnMaps(later.data(), later.data() + kPerson, back) & logic::kOrbBits, 0);
    // A save from before the reward: he is on the maps again.
    FakeRam earlier;
    makePerson(earlier, 0x1 | 0x4, {0, 0x712, 0, 0});
    earlier.put<int16_t>(kPerson, 22234);
    setSaveFlag(earlier, 0x712);
    CHECK_EQ(logic::orbsOnMaps(earlier.data(), earlier.data() + kPerson, back) & logic::kOrbBits, 0x4);
    CHECK_EQ(logic::rewardCheckReport(earlier.data(), 22234, back), std::string("reward check flag 7A3 off: not had yet"));
}

TEST(minimap_owned_reward_ulbor_off_every_map)
{
    // Dah, 2026-12-13/14: Ulbor gave his memo long ago, his orb is still offered as the game
    // has it (the orb's own flag 712 stays on) and he stayed on every map. The memo his orb
    // gives, "Raul's Treasure Chest 1", is owned while its got flag 1441 is on: off every map,
    // with no talk, nothing learned and orbs-taken.txt empty. The game's bits stay as they are.
    FakeRam ram;
    makePerson(ram, 0x1 | 0x4, {0, 0x712, 0, 0});
    ram.put<int16_t>(kPerson, 22234);
    setSaveFlag(ram, 0x712);
    setSaveFlag(ram, 1441);
    const uint8_t *person = ram.data() + kPerson;
    const std::vector<logic::TakenOrb> none;
    CHECK_EQ(logic::ownedOrbs(ram.data(), person), 0x4);
    CHECK_EQ(logic::orbsOnMaps(ram.data(), person, none) & logic::kOrbBits, 0);
    CHECK(!logic::keptForOtherMaps(logic::orbsOnMaps(ram.data(), person, none), 0, true, true));
    CHECK_EQ(logic::orbsLeft(person), 0x1 | 0x4);
    CHECK_EQ(logic::doneOrbs(ram.data(), person, none), 0x4);
    CHECK_EQ(logic::rewardReport(ram.data(), person),
             std::string("reward Info Edge memo \"Raul's Treasure Chest 1\" (flag 5A1 on): owned, off our maps"));
    // A save from before the memo: he is on the maps again.
    FakeRam earlier;
    makePerson(earlier, 0x1 | 0x4, {0, 0x712, 0, 0});
    setSaveFlag(earlier, 0x712);
    CHECK_EQ(logic::orbsOnMaps(earlier.data(), earlier.data() + kPerson, none), 0x1 | 0x4);
    CHECK(logic::keptForOtherMaps(logic::orbsOnMaps(earlier.data(), earlier.data() + kPerson, none), 0, false, false));
    CHECK_EQ(logic::rewardReport(earlier.data(), earlier.data() + kPerson),
             std::string("reward Info Edge memo \"Raul's Treasure Chest 1\" (flag 5A1 off): not owned yet"));
    // The second memo (opening the chest, 1442) is not his: it alone leaves him on.
    FakeRam chest;
    makePerson(chest, 0x1 | 0x4, {0, 0x712, 0, 0});
    setSaveFlag(chest, 1442);
    CHECK_EQ(logic::orbsOnMaps(chest.data(), chest.data() + kPerson, none), 0x1 | 0x4);
}

TEST(minimap_owned_reward_nommid_hint_off_every_map)
{
    // Dah, 2026-12-14: Nommid (Rockbelter Mine) gave his blueprint long ago; his orange orb
    // (flag 701, "Factory 34") is still offered as the game has it and he stayed on every
    // map. His talk's parts are hint 701's, for "Dreadnought Cannons", had while its
    // "Obtained Factory Hint" flag 1112 is on: off every map, with no talk and nothing
    // learned. The game's bits (the orb over his head) stay as they are.
    FakeRam ram;
    makePerson(ram, 0x1 | 0x2, {0x701, 0, 0, 0});
    ram.put<int16_t>(kPerson, 25233);
    setSaveFlag(ram, 0x701);
    setSaveFlag(ram, 1112);
    const uint8_t *person = ram.data() + kPerson;
    const std::vector<logic::TakenOrb> none;
    CHECK_EQ(logic::ownedOrbs(ram.data(), person), 0x2);
    CHECK_EQ(logic::orbsOnMaps(ram.data(), person, none) & logic::kOrbBits, 0);
    CHECK(!logic::keptForOtherMaps(logic::orbsOnMaps(ram.data(), person, none), 0, true, true));
    CHECK_EQ(logic::orbsLeft(person), 0x1 | 0x2);
    CHECK_EQ(logic::rewardReport(ram.data(), person),
             std::string("reward factory hint for \"Dreadnought Cannons\" (flag 458 on): owned, off our maps"));
    // A save from before the blueprint: he is on the maps again.
    FakeRam earlier;
    makePerson(earlier, 0x1 | 0x2, {0x701, 0, 0, 0});
    setSaveFlag(earlier, 0x701);
    CHECK_EQ(logic::orbsOnMaps(earlier.data(), earlier.data() + kPerson, none), 0x1 | 0x2);
    CHECK(logic::keptForOtherMaps(logic::orbsOnMaps(earlier.data(), earlier.data() + kPerson, none), 0, false, false));
    CHECK_EQ(logic::rewardReport(earlier.data(), earlier.data() + kPerson),
             std::string("reward factory hint for \"Dreadnought Cannons\" (flag 458 off): not owned yet"));
    // Every other hint flag on (1113 is the other hint for the same cannons, whose parts are
    // all named, not his talk), and every other reward owned: he stays.
    FakeRam others;
    makePerson(others, 0x1 | 0x2, {0x701, 0, 0, 0});
    setSaveFlag(others, 0x701);
    for (int32_t hint = 1100; hint < 1172; ++hint)
        if (hint != 1112)
            setSaveFlag(others, hint);
    for (const logic::OrbReward &reward : logic::kOrbRewards)
        if (reward.ownedFlag != 1112)
            setSaveFlag(others, reward.ownedFlag);
    CHECK_EQ(logic::ownedOrbs(others.data(), others.data() + kPerson), 0);
    CHECK_EQ(logic::orbsOnMaps(others.data(), others.data() + kPerson, none), 0x1 | 0x2);
}

TEST(minimap_owned_reward_unknown_orb_stays)
{
    // An orange orb whose hint is not in the table (flag 6F6, "Factory 23", which nobody holds) stays on the
    // maps while the game offers it, whatever the save holds, and its line says the reward is
    // not known; another person's reward being owned never hides it.
    FakeRam ram;
    makePerson(ram, 0x1 | 0x2, {0x6F6, 0, 0, 0});
    setSaveFlag(ram, 0x6F6);
    for (const logic::OrbReward &reward : logic::kOrbRewards)
        setSaveFlag(ram, reward.ownedFlag);
    for (int32_t hint = 1100; hint < 1172; ++hint) // every "Obtained Factory Hint" flag
        setSaveFlag(ram, hint);
    const uint8_t *person = ram.data() + kPerson;
    const std::vector<logic::TakenOrb> none;
    CHECK_EQ(logic::ownedOrbs(ram.data(), person), 0);
    CHECK_EQ(logic::orbsOnMaps(ram.data(), person, none), 0x1 | 0x2);
    CHECK(logic::keptForOtherMaps(logic::orbsOnMaps(ram.data(), person, none), 0, false, false));
    CHECK_EQ(logic::rewardReport(ram.data(), person), std::string("orb flag 6F6: reward not known yet"));
}

TEST(minimap_owned_reward_dorban_leaves_on_first_reward)
{
    // Dorban (Salgin, 22212): orange orb (flag 6E1, "Factory 02") offered and not had yet, as
    // Dah's log shows. On the maps until his talk gives hint 501, for "Devil Forks" (flag
    // 1108, on from then); off them the moment it is. 1109, the other hint for the same
    // forks, is not his.
    FakeRam ram;
    makePerson(ram, 0x1 | 0x2, {0x6E1, 0, 0, 0});
    ram.put<int16_t>(kPerson, 22212);
    setSaveFlag(ram, 0x6E1);
    setSaveFlag(ram, 1109);
    const uint8_t *person = ram.data() + kPerson;
    const std::vector<logic::TakenOrb> none;
    CHECK_EQ(logic::orbsOnMaps(ram.data(), person, none), 0x1 | 0x2);
    CHECK(logic::keptForOtherMaps(logic::orbsOnMaps(ram.data(), person, none), 0, false, false));
    CHECK_EQ(logic::rewardReport(ram.data(), person),
             std::string("reward factory hint for \"Devil Forks\" (flag 454 off): not owned yet"));
    setSaveFlag(ram, 1108); // the talk: the game records the hint
    CHECK_EQ(logic::orbsOnMaps(ram.data(), person, none), 0x1);
    CHECK(!logic::keptForOtherMaps(logic::orbsOnMaps(ram.data(), person, none), 0, true, true));
    CHECK_EQ(logic::orbsLeft(person), 0x1 | 0x2);
    CHECK_EQ(logic::rewardReport(ram.data(), person),
             std::string("reward factory hint for \"Devil Forks\" (flag 454 on): owned, off our maps"));
}

TEST(minimap_rewards_known_only_when_every_offered_orb_is)
{
    // Whose talks are left alone: a person whose every offered orb has its reward known.
    FakeRam nommid;
    makePerson(nommid, 0x1 | 0x2, {0x701, 0, 0, 0});
    CHECK(logic::rewardsKnown(nommid.data() + kPerson));
    FakeRam ulbor;
    makePerson(ulbor, 0x1 | 0x4, {0, 0x712, 0, 0});
    CHECK(logic::rewardsKnown(ulbor.data() + kPerson));
    FakeRam unknown;
    makePerson(unknown, 0x1 | 0x2, {0x6F6, 0, 0, 0});
    CHECK(!logic::rewardsKnown(unknown.data() + kPerson));
    // One known and one not, both offered: not known; the unknown one not offered: known.
    FakeRam mixed;
    makePerson(mixed, 0x1 | 0x2 | 0x4, {0x6F6, 0x71A, 0, 0});
    CHECK(!logic::rewardsKnown(mixed.data() + kPerson));
    FakeRam offeredOne;
    makePerson(offeredOne, 0x1 | 0x4, {0x6F6, 0x71A, 0, 0});
    CHECK(logic::rewardsKnown(offeredOne.data() + kPerson));
    // No orb offered: nothing to know.
    FakeRam plain;
    makePerson(plain, 0x1, {0x701, 0, 0, 0});
    CHECK(!logic::rewardsKnown(plain.data() + kPerson));
}

TEST(minimap_owned_reward_new_person_leaves_on_first_reward)
{
    // Misanna (church in Salgin, flag 71A, memo "The Sword Whisperer 2", 1453) and Muskul
    // (Sylvazard, flag 71C, memo "The Ancient Sword in the Labyrinth 1", 1410): on the maps
    // while offered and the memo not had; off them the moment its got flag turns on.
    struct One
    {
        int16_t orbFlag;
        int32_t owned;
    };
    for (const One one : {One{0x71A, 1453}, One{0x71C, 1410}})
    {
        FakeRam ram;
        makePerson(ram, 0x1 | 0x4, {0, one.orbFlag, 0, 0});
        setSaveFlag(ram, one.orbFlag);
        const uint8_t *person = ram.data() + kPerson;
        const std::vector<logic::TakenOrb> none;
        CHECK_EQ(logic::orbsOnMaps(ram.data(), person, none), 0x1 | 0x4);
        CHECK(logic::keptForOtherMaps(logic::orbsOnMaps(ram.data(), person, none), 0, false, false));
        setSaveFlag(ram, one.owned); // the talk: the game records the memo
        CHECK_EQ(logic::orbsOnMaps(ram.data(), person, none), 0x1);
        CHECK(!logic::keptForOtherMaps(logic::orbsOnMaps(ram.data(), person, none), 0, true, true));
        CHECK_EQ(logic::orbsLeft(person), 0x1 | 0x4);
    }
    // An orb given in another slot is matched by its own flag, slot by slot (6F6, an orange
    // orb whose hint is not in the table, beside it).
    FakeRam two;
    makePerson(two, 0x1 | 0x2 | 0x4, {0x6F6, 0x71A, 0, 0});
    setSaveFlag(two, 1453);
    CHECK_EQ(logic::ownedOrbs(two.data(), two.data() + kPerson), 0x4);
    CHECK_EQ(logic::orbsOnMaps(two.data(), two.data() + kPerson, {}), 0x1 | 0x2);
    CHECK_EQ(logic::rewardReport(two.data(), two.data() + kPerson),
             std::string("orb flag 6F6: reward not known yet; reward Info Edge memo \"The Sword Whisperer 2\" "
                         "(flag 5AD on): owned, off our maps"));
    // No save loaded: nothing is owned.
    FakeRam unloaded;
    makePerson(unloaded, 0x4, {0, 0x712, 0, 0});
    CHECK_EQ(logic::ownedOrbs(unloaded.data(), unloaded.data() + kPerson), 0);
}

TEST(minimap_owned_reward_table_is_sound)
{
    // Each orb flag once, an "NPC Essential Info" flag (1760-1829); each reward an Info Edge
    // got flag (1410-1485) or an "Obtained Factory Hint" flag (1100-1171), none an orb flag,
    // each once; a person without orbs reports nothing.
    for (size_t i = 0; i < std::size(logic::kOrbRewards); ++i)
    {
        const logic::OrbReward &reward = logic::kOrbRewards[i];
        CHECK((reward.orbFlag >= 1760 && reward.orbFlag <= 1829) || // NPC Essential Info
              (reward.orbFlag >= 1351 && reward.orbFlag <= 1370) || // "Talk to ..."
              reward.orbFlag == 1693);                              // Ikarot
        CHECK((reward.ownedFlag >= 1410 && reward.ownedFlag <= 1485) ||
              (reward.ownedFlag >= 1100 && reward.ownedFlag <= 1171));
        CHECK(reward.name != nullptr && reward.name[0] != '\0');
        CHECK(logic::rewardOf(reward.orbFlag) == &reward);
        for (size_t j = i + 1; j < std::size(logic::kOrbRewards); ++j)
        {
            CHECK(logic::kOrbRewards[j].orbFlag != reward.orbFlag);
            CHECK(logic::kOrbRewards[j].ownedFlag != reward.ownedFlag);
        }
    }
    CHECK(logic::rewardOf(0x6F6) == nullptr);
    CHECK(logic::rewardOf(0) == nullptr);
    FakeRam ram;
    makePerson(ram, 0x1, {-1, 0, 0x800, 0});
    CHECK(logic::rewardReport(ram.data(), ram.data() + kPerson).empty());
}

TEST(minimap_reward_check_never_guessed)
{
    FakeRam ram;
    makePerson(ram, 0x1 | 0x2, {0x701, 0, 0, 0});
    ram.put<int16_t>(kPerson, 25233);
    const uint8_t *person = ram.data() + kPerson;
    // Two flags on that could be it (a story step checked beside the reward): none taken.
    const std::vector<logic::FlagRead> two = {{0x701, true}, {0x2C0, true}, {0x7B0, true}};
    CHECK_EQ(logic::rewardCheckCandidates(person, two, {}, {}).size(), size_t{2});
    CHECK_EQ(logic::rewardCheckFromTalk(person, two, {}, {}), int16_t{0});
    // A talk that turned a flag on gave the reward now: that is learned the other way.
    const std::vector<logic::FlagRead> one = {{0x701, true}, {0x7B0, true}};
    CHECK_EQ(logic::rewardCheckFromTalk(person, one, {0x7B1}, {}), int16_t{0});
    // Only flags found on; never the person's own orb flag, another orb flag or the field's.
    CHECK_EQ(logic::rewardCheckFromTalk(person, {{0x7B0, false}, {0x701, true}}, {}, {}), int16_t{0});
    CHECK_EQ(logic::rewardCheckFromTalk(person, {{0x7B0, true}}, {}, {0x7B0}), int16_t{0});
    CHECK_EQ(logic::rewardCheckFromTalk(person, {{0x7B0, true}}, {}, {}), int16_t{0x7B0});
    // Odd ids are no flag.
    CHECK_EQ(logic::rewardCheckFromTalk(person, {{0, true}, {0x800, true}, {-3, true}}, {}, {}), int16_t{0});
    // No orb on offer, or no person: nothing.
    FakeRam plain;
    makePerson(plain, 0x1, {0x701, 0, 0, 0});
    plain.put<int16_t>(kPerson, 25233);
    CHECK_EQ(logic::rewardCheckFromTalk(plain.data() + kPerson, {{0x7B0, true}}, {}, {}), int16_t{0});
    FakeRam nobody;
    makePerson(nobody, 0x1 | 0x2, {0x701, 0, 0, 0});
    CHECK_EQ(logic::rewardCheckFromTalk(nobody.data() + kPerson, {{0x7B0, true}}, {}, {}), int16_t{0});
}

TEST(minimap_taken_file_round_trip)
{
    const std::vector<logic::TakenOrb> taken = {{22234, 0x1A3, 0x4}, {25233, 0x701, 0x2}};
    std::stringstream file;
    logic::writeTaken(file, taken);
    CHECK_EQ(file.str(), std::string("22234 1A3 4\n25233 701 2\n"));
    std::vector<logic::TakenOrb> back;
    logic::readTaken(file, back);
    CHECK_EQ(back.size(), size_t{2});
    CHECK_EQ(back[1].person, int16_t{25233});
    CHECK_EQ(back[1].flag, int16_t{0x701});
    CHECK_EQ(back[1].orbs, 0x2);
}

TEST(minimap_taken_file_bad_lines_skipped)
{
    std::stringstream file("22234 1A3 4\n"
                           "22234 1A3 4\n"   // twice
                           "0 1A3 4\n"       // no person
                           "5 800 4\n"       // flag out of range
                           "5 10 1\n"        // the map's bit, no orb
                           "5 10 24\n"       // not an orb bit
                           "5 10\n"          // short
                           "5 10 4 extra\n"  // long
                           "nonsense\n"
                           "7 20 10\n");
    std::vector<logic::TakenOrb> taken;
    logic::readTaken(file, taken);
    CHECK_EQ(taken.size(), size_t{2});
    CHECK_EQ(taken[1].person, int16_t{7});
    CHECK_EQ(taken[1].orbs, 0x10);
}

TEST(minimap_orb_status_dorban_offered_shows_where_the_mark_goes)
{
    // Dah, 2026-12-14: Dorban offered his orange orb, its hint not had, yet no mark was seen
    // in Salgin. His line says all of it: offered, not had, on our maps, and the map his mark
    // goes on, or plainly that no map was found for where he stands.
    FakeRam ram;
    makePerson(ram, 0x1 | 0x2, {0x6E1, 0, 0, 0});
    ram.put<int16_t>(kPerson, 22212);
    ram.put<float>(kPerson + 0x38u, 1770.94f);
    ram.put<float>(kPerson + 0x3Cu, 22.3f);
    ram.put<float>(kPerson + 0x40u, 1298.39f);
    setSaveFlag(ram, 0x6E1);
    const uint8_t *person = ram.data() + kPerson;
    const std::vector<logic::TakenOrb> none;
    CHECK_EQ(logic::orbStatusLine(ram.data(), person, 210, true, "rz01_town", 7, none),
             std::string("Dorban (person 22212), area 210, place 1771 22 1298, kind 0, the game's own map marks them itself: "
                         "no, the game drew them near you lately: yes | orange orb: offered now, reward factory hint for "
                         "\"Devil Forks\" not had yet, on our maps | map mark: on map rz01_town (block 7)"));
    CHECK_EQ(logic::orbStatusLine(ram.data(), person, 210, false, "", -1, none),
             std::string("Dorban (person 22212), area 210, place 1771 22 1298, kind 0, the game's own map marks them itself: "
                         "no, the game drew them near you lately: no | orange orb: offered now, reward factory hint for "
                         "\"Devil Forks\" not had yet, on our maps | map mark: NO MAP FOUND for the place they stand, so no "
                         "mark"));
    // Had: off our maps, no mark needed.
    setSaveFlag(ram, 1108);
    CHECK_EQ(logic::orbStatusLine(ram.data(), person, 210, true, "", -1, none),
             std::string("Dorban (person 22212), area 210, place 1771 22 1298, kind 0, the game's own map marks them itself: "
                         "no, the game drew them near you lately: yes | orange orb: offered now, reward factory hint for "
                         "\"Devil Forks\" had, not on our maps | map mark: none needed"));
}

TEST(minimap_orb_status_map_name_is_readable_ascii)
{
    // Dah, 2026-12-14: Dorban's "on map" was followed by the minimap's Shift-JIS name, raw,
    // so the file read as mojibake. The same bytes now come out as ASCII hex in brackets,
    // and nothing but printable ASCII is ever written.
    const std::string dorbansMap("\x83\x8A\x83\x55\x81\x5B\x83\x69\x82\xDC\x82\xC5", 12);
    CHECK_EQ(logic::readableMapName(dorbansMap), std::string("[83 8A 83 55 81 5B 83 69 82 DC 82 C5]"));
    CHECK_EQ(logic::readableMapName("rz01_town"), std::string("rz01_town"));
    CHECK_EQ(logic::readableMapName(std::string("RZ\x82\xDC" "01\x83", 7)), std::string("RZ[82 DC]01[83]"));
    CHECK_EQ(logic::readableMapName("a|b[c]"), std::string("a[7C]b[5B]c[5D]"));
    CHECK_EQ(logic::readableMapName(std::string("\x01\x7F", 2)), std::string("[01 7F]"));
    // A lead byte's partner stays with it even when it is ASCII; a lone lead byte at the end too.
    CHECK_EQ(logic::readableMapName(std::string("\x83\x55X\x82", 4)), std::string("[83 55]X[82]"));
    CHECK(logic::readableMapName("").empty());
    FakeRam ram;
    makePerson(ram, 0x1 | 0x2, {0x6E1, 0, 0, 0});
    ram.put<int16_t>(kPerson, 22212);
    setSaveFlag(ram, 0x6E1);
    const std::vector<logic::TakenOrb> none;
    const std::string line = logic::orbStatusLine(ram.data(), ram.data() + kPerson, 210, false, dorbansMap, 3, none);
    const std::string end = "| map mark: on map [83 8A 83 55 81 5B 83 69 82 DC 82 C5] (block 3)";
    CHECK(line.size() > end.size() && line.compare(line.size() - end.size(), end.size(), end) == 0);
    for (const char c : line)
        CHECK(static_cast<unsigned char>(c) >= 0x20u && static_cast<unsigned char>(c) < 0x7Fu);
    // Read back from the file as the same person and area.
    logic::OrbStatus back;
    CHECK(logic::parseOrbStatus(line, back));
    CHECK_EQ(back.person, int16_t{22212});
    CHECK_EQ(back.area, 210);
}

TEST(minimap_orb_status_tells_whether_the_game_maps_them_itself)
{
    // Dah, 2026-12-14: an orange orb and the game's shop letter drawn on one spot in Salgin,
    // and nobody there. The line says whether the game's own map draws the person itself
    // (kind 2 or 4, the map's bit, the shown bit: all three) and, apart from that, whether
    // the world drew them near the party, so the file tells which one is wrong.
    FakeRam ram;
    makePerson(ram, 0x1 | 0x2, {0x6E1, 0, 0, 0});
    ram.put<int16_t>(kPerson, 22212);
    setSaveFlag(ram, 0x6E1);
    const uint8_t *person = ram.data() + kPerson;
    CHECK(!logic::gameMapsThemItself(person));
    ram.put<int16_t>(kPerson + logic::kPersonKindAt, 6);
    CHECK(!logic::gameMapsThemItself(person)); // not shown
    ram.put<uint8_t>(kPerson + logic::kPersonShownAt, 1);
    CHECK(logic::gameMapsThemItself(person));
    const std::vector<logic::TakenOrb> none;
    CHECK_EQ(logic::orbStatusLine(ram.data(), person, 210, false, "rz01_town", 7, none),
             std::string("Dorban (person 22212), area 210, place 0 0 0, kind 6, the game's own map marks them itself: yes, "
                         "the game drew them near you lately: no | orange orb: offered now, reward factory hint for "
                         "\"Devil Forks\" not had yet, on our maps | map mark: on map rz01_town (block 7)"));
    // Without the map's bit, or with a kind of neither 2 nor 4, the game's map leaves them.
    makePerson(ram, 0x2, {0x6E1, 0, 0, 0});
    CHECK(!logic::gameMapsThemItself(person));
    makePerson(ram, 0x1 | 0x2, {0x6E1, 0, 0, 0});
    ram.put<int16_t>(kPerson + logic::kPersonKindAt, 8);
    CHECK(!logic::gameMapsThemItself(person));
    ram.put<int16_t>(kPerson + logic::kPersonKindAt, 2);
    CHECK(logic::gameMapsThemItself(person));
}

TEST(minimap_orb_status_unknown_reward_is_never_guessed)
{
    // A person not in our tables: no name, the reward unknown, both orbs told; one not
    // offered now; a person without orbs has no line.
    FakeRam ram;
    makePerson(ram, 0x1 | 0x2, {0x6F6, 0x712, 0, 0});
    ram.put<int16_t>(kPerson, 100);
    setSaveFlag(ram, 1441);
    const std::vector<logic::TakenOrb> none;
    CHECK_EQ(logic::orbStatusLine(ram.data(), ram.data() + kPerson, 300, true, "jr_town", 2, none),
             std::string("unknown name (person 100), area 300, place 0 0 0, kind 0, the game's own map marks them itself: "
                         "no, the game drew them near you lately: yes | orange orb: offered now, reward unknown, on our "
                         "maps; blue orb: not offered now, reward Info Edge memo \"Raul's Treasure Chest 1\" had, not on our "
                         "maps | map mark: on map jr_town (block 2)"));
    // Learned as had (orbs-taken.txt): said so, still "unknown" as to which reward.
    setSaveFlag(ram, 0x300);
    const std::vector<logic::TakenOrb> taken = {{100, 0x300, 0x2}};
    CHECK_EQ(logic::orbStatusLine(ram.data(), ram.data() + kPerson, 300, true, "", -1, taken),
             std::string("unknown name (person 100), area 300, place 0 0 0, kind 0, the game's own map marks them itself: "
                         "no, the game drew them near you lately: yes | orange orb: offered now, reward unknown (learned as "
                         "had), not on our maps; blue orb: not offered now, reward Info Edge memo \"Raul's Treasure Chest "
                         "1\" had, not on our maps | map mark: none needed"));
    FakeRam plain;
    makePerson(plain, 0x1, {0, 0, 0, 0});
    plain.put<int16_t>(kPerson, 101);
    CHECK(logic::orbStatusLine(plain.data(), plain.data() + kPerson, 300, true, "", -1, none).empty());
    // Every name in the table once.
    for (size_t i = 0; i < std::size(logic::kOrbPersonNames); ++i)
        for (size_t j = i + 1; j < std::size(logic::kOrbPersonNames); ++j)
            CHECK(logic::kOrbPersonNames[i].person != logic::kOrbPersonNames[j].person);
    CHECK(logic::orbPersonName(22234) != nullptr && std::string(logic::orbPersonName(22234)) == "Ulbor");
    CHECK(logic::orbPersonName(1) == nullptr);
}

TEST(minimap_orb_status_file_round_trip)
{
    // Lines kept by person, replaced when they change, sorted by area then person; the header
    // and odd lines are skipped when read back.
    std::vector<logic::OrbStatus> list;
    CHECK(logic::putOrbStatus(list, {22234, 210, "Ulbor (person 22234), area 210, standing in the world now: yes | x"}));
    CHECK(logic::putOrbStatus(list, {25233, 530, "Nommid (person 25233), area 530, standing in the world now: yes | y"}));
    CHECK(logic::putOrbStatus(list, {22212, 210, "Dorban (person 22212), area 210, standing in the world now: no | z"}));
    CHECK(!logic::putOrbStatus(list, {22212, 210, "Dorban (person 22212), area 210, standing in the world now: no | z"}));
    CHECK(logic::putOrbStatus(list, {22212, 210, "Dorban (person 22212), area 210, standing in the world now: yes | z"}));
    CHECK_EQ(list.size(), size_t{3});
    std::stringstream file;
    logic::writeOrbStatus(file, list);
    std::vector<logic::OrbStatus> back;
    logic::readOrbStatus(file, back);
    CHECK_EQ(back.size(), size_t{3});
    CHECK_EQ(back[0].person, int16_t{22212});
    CHECK_EQ(back[1].person, int16_t{22234});
    CHECK_EQ(back[2].person, int16_t{25233});
    CHECK_EQ(back[2].area, 530);
    CHECK_EQ(back[0].text, std::string("Dorban (person 22212), area 210, standing in the world now: yes | z"));
    std::stringstream odd("garbage\nX (person abc), area 1\nY (person 5, area 2\nZ (person 7), area -3\r\nW (person 9), area 4\r\n");
    std::vector<logic::OrbStatus> some;
    logic::readOrbStatus(odd, some);
    CHECK_EQ(some.size(), size_t{1});
    CHECK_EQ(some[0].person, int16_t{9});
    CHECK_EQ(some[0].text, std::string("W (person 9), area 4"));
}

TEST(minimap_who_is_kept_for_other_maps)
{
    // An orb they can give: kept, wherever they are.
    CHECK(logic::keptForOtherMaps(0x2, 0, false, false));
    CHECK(logic::keptForOtherMaps(0x10, 1, false, false));
    // Someone the map shows (kind 2 or 4 with the map's bit), here or seen.
    CHECK(logic::keptForOtherMaps(0x1, 2, true, false));
    CHECK(logic::keptForOtherMaps(0x1, 4, false, true));
    // ... but not if never here and never seen.
    CHECK(!logic::keptForOtherMaps(0x1, 2, false, false));
    // Without the map's bit, or of a kind the map doesn't show.
    CHECK(!logic::keptForOtherMaps(0x0, 2, true, true));
    CHECK(!logic::keptForOtherMaps(0x1, 1, true, true));
    // Their orb bits gone (the game took them), nothing else: off the maps.
    CHECK(!logic::keptForOtherMaps(0x0, 0, true, true));
}

TEST(minimap_marks_file_round_trip)
{
    std::vector<logic::Mark> marks = {mark('P', 3, 17, "Rosa", 1), mark('C', 3, 18, "Rosa", 50),
                                      mark('Q', 4, 2, "Zerard Plains", 90)};
    std::stringstream file;
    logic::writeMarks(file, marks);

    std::vector<logic::Mark> back;
    logic::readMarks(file, back, 100);
    CHECK_EQ(back.size(), size_t(3));
    if (back.size() != 3u)
        return;

    CHECK(!back[0].chest && !back[0].quarry);
    CHECK_EQ(back[0].area, 3);
    CHECK_EQ(back[0].blockId, 17);
    CHECK_EQ(back[0].map, std::string("Rosa"));
    CHECK(std::memcmp(back[0].bytes, marks[0].bytes, logic::kMarkBytes) == 0);

    CHECK(back[1].chest);
    CHECK(std::memcmp(back[1].bytes, marks[1].bytes, logic::kMarkBytes) == 0);

    // A quarry keeps its place (12 bytes at +0x38) alone; the rest reads back as zero.
    CHECK(back[2].quarry);
    CHECK_EQ(back[2].map, std::string("Zerard Plains"));
    CHECK(std::memcmp(back[2].bytes + logic::kQuarryPlace, marks[2].bytes + logic::kQuarryPlace, 12u) == 0);
    CHECK_EQ(back[2].bytes[0], uint8_t(0));
    CHECK_EQ(back[2].bytes[logic::kQuarryPlace + 12u], uint8_t(0));
}

TEST(minimap_marks_file_line_format)
{
    logic::Mark m = mark('Q', 1, 2, "AB", 0);
    std::stringstream file;
    logic::writeMarks(file, {m});
    // "Q <area> <block> <name hex> <24 hex digits>"
    CHECK_EQ(file.str(), std::string("Q 1 2 4142 38393a3b3c3d3e3f40414243\n"));
}

TEST(minimap_bad_lines_are_skipped)
{
    const std::string good = logic::hexOf(reinterpret_cast<const uint8_t *>("Rosa"), 4);
    const std::string bytes(logic::kMarkBytes * 2u, 'a');
    std::stringstream file;
    file << "P 1 1 " << good << ' ' << bytes.substr(2) << '\n'      // bytes too short
         << "P 1 2 " << good << ' ' << bytes.substr(1) << "g\n"     // not hex
         << "Q 1 3 " << good << ' ' << bytes << '\n'                // a quarry with 88 bytes
         << "P 1 4 " << good << ' ' << bytes << '\n';               // fine
    std::vector<logic::Mark> marks;
    logic::readMarks(file, marks, 100);
    CHECK_EQ(marks.size(), size_t(1));
    if (!marks.empty())
        CHECK_EQ(marks[0].blockId, 4);
}

TEST(minimap_marks_read_stops_at_most)
{
    std::stringstream file;
    std::vector<logic::Mark> many;
    for (int i = 0; i < 10; ++i)
        many.push_back(mark('P', 1, i, "M", static_cast<uint8_t>(i)));
    logic::writeMarks(file, many);
    std::vector<logic::Mark> marks;
    logic::readMarks(file, marks, 4);
    CHECK_EQ(marks.size(), size_t(4));
}

TEST(minimap_loaded_quarries_dropped)
{
    std::vector<logic::Mark> marks = {mark('Q', 1, 10, "A", 0), mark('P', 1, 10, "A", 0),
                                      mark('Q', 1, 11, "B", 0), mark('Q', 1, 10, "A", 5)};
    const size_t dropped = logic::dropLoadedQuarries(marks, [](int32_t block) { return block == 10; });
    CHECK_EQ(dropped, size_t(2));
    CHECK_EQ(marks.size(), size_t(2));
    CHECK(!marks[0].quarry);          // the person stays, even on a loaded map
    CHECK_EQ(marks[1].blockId, 11);   // the other map's quarry stays
}

TEST(minimap_same_person_is_id_and_kind)
{
    logic::Mark a = mark('P', 1, 10, "A", 0), b = a;
    // Walked and gave an orb: still the same person.
    b.bytes[0x38] ^= 0xFF;
    b.bytes[logic::kPersonFlags] ^= 0x02;
    CHECK(logic::samePerson(a.bytes, b.bytes));
    // Another id, or another kind: someone else.
    b = a;
    b.bytes[logic::kPersonIdAt] ^= 1;
    CHECK(!logic::samePerson(a.bytes, b.bytes));
    b = a;
    b.bytes[logic::kPersonKindAt + 1] ^= 1;
    CHECK(!logic::samePerson(a.bytes, b.bytes));
    // The bit iterNext lends (kind bit 2): the same person.
    b = a;
    b.bytes[logic::kPersonKindAt] ^= 2;
    CHECK(logic::samePerson(a.bytes, b.bytes));
}

TEST(minimap_person_kept_twice_dropped)
{
    // The shopkeeper of area 2, copied while the party's area still read 1, and copied again
    // now under 2 at a new place (he walks).
    logic::Mark shopkeeper = mark('P', 2, 10, "Forest", 0x40);
    logic::Mark old = shopkeeper;
    old.area = 1;
    old.bytes[0x38] = 0x77;
    std::vector<logic::Mark> marks = {
        old,
        mark('P', 1, 10, "Forest", 0x10),    // someone else of area 1, on a loaded block: stays
        mark('C', 1, 10, "Forest", 0x40),    // a chest with the same bytes: not a person, stays
    };
    logic::Mark far = old;                   // the same bytes on a block not loaded: stays
    far.blockId = 30;
    marks.push_back(far);
    logic::Mark own = shopkeeper;            // the party's own area's: not this rule's
    marks.push_back(own);
    const std::vector<logic::Mark> taken = {shopkeeper};
    const size_t dropped = logic::dropKeptTwice(marks, taken, 2, [](int32_t block) { return block == 10; });
    CHECK_EQ(dropped, size_t(1));
    CHECK_EQ(marks.size(), size_t(4));
    CHECK(std::none_of(marks.begin(), marks.end(), [](const logic::Mark &m) { return m.area == 1 && !m.chest && m.blockId == 10 && m.bytes[0x38] == 0x77; }));
    CHECK_EQ(marks[2].blockId, 30);
    CHECK_EQ(marks[3].area, 2);
}

TEST(minimap_nothing_taken_drops_nothing)
{
    std::vector<logic::Mark> marks = {mark('P', 1, 10, "Forest", 0x40)};
    CHECK_EQ(logic::dropKeptTwice(marks, {}, 2, [](int32_t) { return true; }), size_t(0));
    // A quarry or chest just taken is not a person.
    CHECK_EQ(logic::dropKeptTwice(marks, {mark('C', 2, 10, "Forest", 0x40), mark('Q', 2, 10, "Forest", 0x40)}, 2,
                                  [](int32_t) { return true; }),
             size_t(0));
    CHECK_EQ(marks.size(), size_t(1));
}

TEST(minimap_copy_of_a_person_drawn_live_is_not_drawn)
{
    // Person 22196 (Dah's watchdog report): drawn from the game's list, and a copy of them
    // from an earlier visit, its record another and its place older.
    logic::Mark live = mark('P', 240, 10, "Forest", 0x20);
    const int16_t id = 22196;
    std::memcpy(live.bytes + logic::kPersonIdAt, &id, sizeof(id));
    logic::Mark copy = live;
    copy.bytes[0x38] ^= 0x5A;
    const logic::Mark other = mark('P', 240, 10, "Forest", 0x30);
    CHECK(logic::copyOfLive(copy.bytes, {logic::whoOf(other.bytes), logic::whoOf(live.bytes)}));
    // Someone else drawn, or no one: the copy is drawn.
    CHECK(!logic::copyOfLive(copy.bytes, {logic::whoOf(other.bytes)}));
    CHECK(!logic::copyOfLive(copy.bytes, {}));
    // Same id, another kind: not the same person.
    logic::Mark shop = live;
    shop.bytes[logic::kPersonKindAt] ^= 4;
    CHECK(!logic::copyOfLive(copy.bytes, {logic::whoOf(shop.bytes)}));
    // The lent bit (kind bit 2) on the live one: still them.
    logic::Mark lent = live;
    lent.bytes[logic::kPersonKindAt] ^= 2;
    CHECK(logic::copyOfLive(copy.bytes, {logic::whoOf(lent.bytes)}));
}

TEST(minimap_id_0_is_not_a_persons_own)
{
    // Several records can hold id 0: a copy with it is left to the record check.
    logic::Mark live = mark('P', 220, 10, "Forest", 0x20);
    const int16_t zero = 0, below = -1;
    std::memcpy(live.bytes + logic::kPersonIdAt, &zero, sizeof(zero));
    logic::Mark copy = live;
    CHECK(!logic::copyOfLive(copy.bytes, {logic::whoOf(live.bytes)}));
    std::memcpy(live.bytes + logic::kPersonIdAt, &below, sizeof(below));
    std::memcpy(copy.bytes + logic::kPersonIdAt, &below, sizeof(below));
    CHECK(!logic::copyOfLive(copy.bytes, {logic::whoOf(live.bytes)}));
}

TEST(minimap_marks_added_make_room)
{
    // Full: the oldest district's marks go, and the new district's all go in.
    std::vector<logic::Mark> marks = {mark('P', 1, 1, "A", 0), mark('P', 1, 2, "A", 1), mark('P', 2, 3, "B", 2),
                                      mark('P', 3, 4, "C", 3)};
    const std::vector<logic::Mark> taken = {mark('P', 4, 5, "D", 4), mark('C', 4, 6, "D", 5)};
    logic::addMarks(marks, taken, 5);
    CHECK_EQ(marks.size(), size_t(5));
    CHECK_EQ(marks[0].blockId, 2); // only the first went
    CHECK_EQ(marks[3].area, 4);
    CHECK_EQ(marks[4].blockId, 6);
}

TEST(minimap_marks_added_with_room)
{
    std::vector<logic::Mark> marks = {mark('P', 1, 1, "A", 0)};
    logic::addMarks(marks, {mark('Q', 2, 2, "B", 0)}, 4096);
    CHECK_EQ(marks.size(), size_t(2));
    CHECK(marks[1].quarry);
}

TEST(minimap_owned_reward_shared_blueprint_is_each_ones_own_hint)
{
    // Alban and Mukajiri (Rosa) speak of the same plan but each gives its own hint: having
    // one's takes only that one off the maps. Balmon gives two memos and stays until the last.
    const std::vector<logic::TakenOrb> none;
    FakeRam alban, mukajiri, balmon;
    makePerson(alban, 0x1 | 0x2, {0x6E2, 0, 0, 0});
    makePerson(mukajiri, 0x1 | 0x2, {0x6E4, 0, 0, 0});
    setSaveFlag(alban, 1117);
    setSaveFlag(mukajiri, 1117);
    CHECK_EQ(logic::orbsOnMaps(alban.data(), alban.data() + kPerson, none), 0x1);
    CHECK_EQ(logic::orbsOnMaps(mukajiri.data(), mukajiri.data() + kPerson, none), 0x1 | 0x2);
    makePerson(balmon, 0x1 | 0x4, {0, 0x725, 0, 0});
    setSaveFlag(balmon, 1425);
    CHECK_EQ(logic::orbsOnMaps(balmon.data(), balmon.data() + kPerson, none), 0x1 | 0x4);
    setSaveFlag(balmon, 1426);
    CHECK_EQ(logic::orbsOnMaps(balmon.data(), balmon.data() + kPerson, none), 0x1);
}

TEST(minimap_an_orb_person_of_the_last_district_is_not_on_this_one)
{
    CHECK(logic::orbStillHere(0.0, 330, 330));
    CHECK(logic::orbStillHere(2.9, 330, 330));
    CHECK(logic::orbStillHere(-0.5, 330, 330)); // drawn after the map's last pass in the field
    CHECK(!logic::orbStillHere(3.1, 330, 330)); // walked away from, then the menu opened
    CHECK(!logic::orbStillHere(1.0, 110, 330)); // Pedock of Salgin, teleported away from
}
