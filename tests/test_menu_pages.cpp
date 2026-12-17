// The main menu's Insectron and Toady rows and pages (src/menu_rows_logic.h,
// menu_row_art_logic.h, insectron_logic.h, toady_logic.h).

#include "check.h"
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

TEST(menu_rows_letters_keep_only_their_own_strokes)
{
    // A letter of two columns, its edge, and a brighter bit of the next one beyond a gap.
    const int wide = 8;
    const std::vector<uint8_t> cell = {
        0, 2, 7, 7, 2, 0, 7, 7, //
        0, 2, 7, 7, 2, 0, 0, 0, //
        0, 2, 7, 7, 2, 0, 0, 0, //
    };
    const std::vector<bool> own = art::strokes(cell, wide);
    CHECK(own[2] && own[3] && own[18] && own[19]);
    CHECK(!own[1] && !own[6] && !own[7]);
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
