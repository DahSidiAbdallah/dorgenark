// The main menu's Insectron and Toady rows and pages (src/menu_rows_logic.h,
// menu_row_art_logic.h, insectron_logic.h, toady_logic.h).

#include "check.h"
#include "insect_team.h"
#include "insectron_logic.h"
#include "menu_row_art_logic.h"
#include "menu_rows_logic.h"
#include "toady_logic.h"

#include <set>

namespace rows = rg::menurows::logic;
namespace art = rg::menurowart;
namespace insects = rg::insectron::logic;
namespace toady = rg::toady::logic;

TEST(menu_rows_cursor_goes_through_all_ten)
{
    // Down from the Factory: Insectron, Toady, System; and back up.
    rows::Cursor at = rows::afterGame({rows::kFactory, rows::kNone}, rows::kSystem);
    CHECK((at == rows::Cursor{rows::kSystem, rows::kInsectron}));
    at = rows::step(at, 1);
    CHECK((at == rows::Cursor{rows::kSystem, rows::kToady}));
    CHECK((rows::step(at, 0) == at));
    at = rows::step(at, 1);
    CHECK((at == rows::Cursor{rows::kSystem, rows::kNone}));
    at = rows::afterGame(at, rows::kFactory);
    CHECK((at == rows::Cursor{rows::kSystem, rows::kToady}));
    at = rows::step(rows::step(at, -1), -1);
    CHECK((at == rows::Cursor{rows::kFactory, rows::kNone}));
    // Over the ends, as the game goes.
    CHECK((rows::afterGame({rows::kSystem, rows::kNone}, 0) == rows::Cursor{0, rows::kNone}));
    CHECK((rows::afterGame({0, rows::kNone}, rows::kSystem) == rows::Cursor{rows::kSystem, rows::kNone}));
}

TEST(menu_rows_each_has_its_slot)
{
    std::set<int> slots;
    for (int row = 0; row < rows::kGameRows; ++row)
        slots.insert(rows::slotOf(row));
    for (int extra = 0; extra < rows::kExtras; ++extra)
        slots.insert(rows::slotOfExtra(extra));
    CHECK(static_cast<int>(slots.size()) == rows::kRows);
    CHECK(*slots.begin() == 0 && *slots.rbegin() == rows::kRows - 1);
    CHECK(rows::newY(rows::kRows - 1) + 32 < 448);
    CHECK(rows::flight(float(rows::oldY(7)), 7) == float(rows::newY(9)));
    CHECK(rows::flight(0.0f, 7) == 0.0f);
    // An opened row's plate, flown to the title, keeps none of its row's move.
    CHECK(rows::titleShare(float(rows::oldY(3)), 3) == 1.0f);
    CHECK(rows::titleShare(rows::kTitleY, 3) == 0.0f);
    CHECK(rows::titleShare(-20.0f, 7) == 0.0f);
    CHECK(rows::titleShare(rows::kTitleY + (float(rows::oldY(5)) - rows::kTitleY) / 2.0f, 5) == 0.5f);
}

TEST(menu_rows_icon_lights_up_as_the_games)
{
    rows::Light light;
    CHECK(!light.step(true));
    light.start();
    int ticks = 0;
    bool left = false;
    for (; ticks < 30 && !left; ++ticks)
        left = light.step(false);
    CHECK(ticks == 6);
    CHECK(light.rail == 1.0f);
    for (int i = 0; i < 25; ++i)
        CHECK(!light.step(false)); // it waits for the light to arrive
    CHECK(light.frame == 0.0f);
    CHECK(light.railAlpha == 0.0f);
    float most = 0.0f;
    for (int i = 0; i < 30; ++i)
    {
        light.step(true);
        if (light.frame > 1.2f)
            CHECK(light.frameAlpha > 0.8f); // it flares where it can be seen
        most = light.frame > most ? light.frame : most;
    }
    CHECK(most == rows::Light::kMost);
    CHECK(light.frame == 1.0f);
    CHECK(light.frameAlpha == 1.0f);
}

TEST(menu_rows_pictures_share_a_palette)
{
    std::array<art::Colour, 256> colours{};
    for (int i = 1; i < 256; ++i)
        colours[size_t(i)] = {uint8_t(i), uint8_t(i / 2), uint8_t(255 - i), 128};
    std::vector<uint8_t> picture;
    for (int i = 0; i < 2048; ++i)
        picture.push_back(uint8_t(i % 256));
    const art::Image icon = art::icon(art::Glyph::Beetle, true);
    const art::Palette shared = art::share(colours, picture, icon, 40);
    CHECK(shared.sheet.size() == icon.at.size());
    // What was clear stays clear, and no colour of the picture's moved far.
    CHECK(shared.colours[shared.remap[0]][3] == 0u);
    CHECK(shared.worst < 64);
    for (size_t i = 0; i < icon.at.size(); ++i)
        CHECK((shared.colours[shared.sheet[i]][3] == 0u) == (icon.at[i][3] == 0u));
    std::set<size_t> places;
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 64; ++x)
            places.insert(art::swizzled(x, y, 64));
    CHECK(places.size() == 64u * 32u && *places.rbegin() == 64u * 32u - 1u);
}

TEST(insectron_chances_follow_the_food)
{
    const std::array<uint16_t, 3> foods{10, 11, 12};
    CHECK(insects::chance(65, foods, 10) == 100);
    CHECK(insects::chance(65, foods, 12) == 65);
    CHECK(insects::chance(65, foods, 99) == 35);
    CHECK(insects::chance(20, foods, 99) == 0);
    CHECK(insects::chance(65, foods, 0) == 0);
    CHECK(insects::chance(0, foods, 10) == 0); // the trap can't hold it
    // One not had yet counts for more than two that were.
    const std::vector<insects::Kind> kinds = {{50, {1, 0, 0}, false}, {50, {2, 0, 0}, true}, {50, {2, 0, 0}, true}};
    CHECK(insects::bestFood(kinds, {2, 1}) == 1);
    CHECK(insects::bestFood(kinds, {}) == -1);
}

TEST(toady_nearest_first)
{
    const toady::Part seasoned{true, true, 100, false}, half{true, true, 50, false}, stored{true, false, 0, false}, none{};
    const int ready = toady::nearness({seasoned, seasoned, true}), nearly = toady::nearness({seasoned, half, false});
    const int away = toady::nearness({stored, stored, false}), one = toady::nearness({seasoned, none, false});
    CHECK(ready > nearly && nearly > away && away > one && one > 0);
    CHECK(toady::nearness({none, none, false}) == 0);
}

TEST(menu_rows_the_mouse_reaches_every_row)
{
    // From any row to any other, a press at a time, as the pointer walks the cursor.
    for (int slot = 0; slot < rows::kRows; ++slot)
        for (int from : {0, rows::kFactory, rows::kSystem})
        {
            rows::Cursor at{from, rows::kNone};
            const int y = rows::newY(slot) + 14;
            int presses = 0;
            for (int by = 0; (by = rows::towardsPointer(y, at)) != 0 && presses < 20; ++presses)
                at = at.extra != rows::kNone ? rows::step(at, by) : rows::afterGame(at, at.row + by);
            CHECK(presses < 20);
            CHECK((at.extra != rows::kNone ? rows::slotOfExtra(at.extra) : rows::slotOf(at.row)) == slot);
        }
    CHECK(rows::towardsPointer(20, {3, rows::kNone}) == 0);
    CHECK(rows::towardsPointer(447, {3, rows::kNone}) == 0);
}

TEST(menu_rows_words_lie_clear_of_each_other)
{
    CHECK(art::kInsectX + art::kInsectWidth < art::kToadyX);
    CHECK(art::kToadyX + art::kToadyWidth <= art::kWidth);
    CHECK(art::kWordTop >= art::kIcon && art::kLockedTop >= art::kWordTop + art::kWordHeight);
    CHECK(art::kSheetLeft + art::kWidth <= 256 && art::kSheetTop + art::kHeight <= 128);
}

TEST(insectron_shows_by_kind)
{
    using insects::Had;
    using insects::Show;
    CHECK(insects::shows(Show::All, true, true) && insects::shows(Show::All, false, false));
    CHECK(insects::shows(Show::Larvae, false, true) && !insects::shows(Show::Larvae, true, true));
    CHECK(insects::shows(Show::Males, true, false) && !insects::shows(Show::Males, true, true));
    CHECK(insects::shows(Had::New, false) && !insects::shows(Had::New, true) && insects::shows(Had::Caught, true));
    // Round and back again.
    Show at = Show::All;
    for (int i = 0; i < static_cast<int>(Show::Count); ++i)
        at = insects::next(at);
    CHECK(at == Show::All);
    CHECK(std::size(insects::kShowNames) == size_t(Show::Count) && std::size(insects::kSortNames) == size_t(insects::Sort::Count));
    CHECK(std::size(toady::kSortNames) == size_t(toady::Sort::Count));
}

TEST(toady_sorts_each_way)
{
    using namespace toady;
    Keys a, b;
    a.gain = 5, a.upgrade = -3, a.attack = 40, a.near = kReadyNow, a.level = 12, a.fighter = 1, a.have = true, a.named = true, a.name = "Alpha";
    b.gain = 9, b.upgrade = 7, b.attack = 30, b.near = kOwnBoth, b.level = 8, b.fighter = 0, b.named = false, b.name = "Aaa";
    const auto first = [&](Sort by, bool turned = false) { return compare(a, b, {by, turned}) < 0; };
    CHECK(!first(Sort::Gain) && first(Sort::Gain, true));
    CHECK(!first(Sort::Upgrade) && first(Sort::Attack) && first(Sort::Soonest) && !first(Sort::New) && !first(Sort::Level) && !first(Sort::Fighter));
    CHECK(first(Sort::Name) && first(Sort::Name, true)); // a secret stays last
    b.attack = 40;
    CHECK(!first(Sort::Attack) && !first(Sort::Attack, true)); // level: the more gained
    // The same again turns it round, another starts the usual way.
    Sorting now = chosen({Sort::Gain, false}, Sort::Gain);
    CHECK(now.turned && !chosen(now, Sort::Gain).turned && !chosen(now, Sort::Name).turned);
    CHECK(std::size(kOrders) == size_t(Sort::Count) && std::size(kShowNames) == size_t(Show::Count));
    CHECK(shows(Show::Second, true, true) && !shows(Show::First, true, true) && !shows(Show::New, true, true) && shows(Show::New, false, false));
}

TEST(insectron_pairs_as_the_game_does)
{
    using namespace insects;
    const std::vector<Special> specials = {{500, 1, 2}};
    const auto find = [](int kind, uint16_t family, int rank, int variety) { return static_cast<uint16_t>(kind * 1000 + family * 10 + rank + variety * 100); };
    const Parent low{1, 1, 0, 3, 0, true}, high{7, 1, 2, 4, 0, false}, level{8, 1, 2, 5, 0, true}, top{9, 1, 7, 6, 0, true};
    Parent two = high;
    two.id = 2;
    CHECK(child(specials, low, two, find) == 500 && child(specials, two, low, find) == 500);
    CHECK(child(specials, low, high, find) == 1043);   // the higher rank's next
    CHECK(child(specials, level, high, find) == 1053); // level: the female's
    CHECK(child(specials, high, level, find) == 1053);
    CHECK(child(specials, top, high, find) == 1067); // never past the last rank
    Parent old = low;
    old.family = kOldFamily;
    CHECK(child(specials, old, high, find) == kOldFamilyChild);
    CHECK(better({false, 1, 0}, {true, 5, 90}) && better({true, 5, 0}, {true, 4, 90}) && better({true, 4, 9}, {true, 4, 8}));
    CHECK(inherited(50, 100) == 90);
}

TEST(insectron_team_finds_its_places)
{
    using rg::insectteam::Member;
    const std::vector<Member> pool = {{4, 10}, {9, 11}, {2, 12}};
    CHECK((rg::insectteam::places({{2, 12}, {4, 10}}, pool) == std::vector<int>{2, 0}));
    CHECK(rg::insectteam::places({{4, 99}, {8, 10}}, pool).empty()); // gone, or its number another's now
    CHECK(rg::insectteam::places({{4, 10}, {4, 10}}, pool).size() == 1u);
}
