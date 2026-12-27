// The control guide's two switches (src/control_guide_logic.h) and their rows in the
// settings list (src/settings_list.cpp).

#include "check.h"
#include "control_guide_logic.h"
#include "settings_list.h"

#include <cstring>
#include <string>

namespace
{
namespace logic = rg::controlguide::logic;
namespace list = rg::settingslist;
using logic::Mode;

// The settings list's row of this key, and the name of its page.
const list::Row *findRow(const char *key, std::string &page, int &found)
{
    found = 0;
    const list::Row *row = nullptr;
    int count = 0;
    const list::Page *pages = list::pages(count);
    for (int at = 0; at < count; ++at)
    {
        for (int index = 0; index < pages[at].count; ++index)
        {
            if (std::strcmp(pages[at].rows[index].key, key) == 0)
            {
                ++found;
                row = &pages[at].rows[index];
                page = pages[at].name;
            }
        }
    }
    return row;
}

// A key the settings file's [game] section writes as "key = 1" and reads back: no
// spaces, no '=', and nothing a comment or a section starts with.
bool fileKey(const char *key)
{
    if (key == nullptr || *key == '\0' || *key == ';' || *key == '#' || *key == '[')
        return false;
    for (const char *at = key; *at != '\0'; ++at)
    {
        if (*at == '=' || *at == ' ' || *at == '\t' || *at == ']')
            return false;
    }
    return true;
}
} // namespace

TEST(control_guide_both_on_by_default)
{
    CHECK(logic::kDefaultOn);
    const logic::Switches fresh;
    CHECK(fresh.field);
    CHECK(fresh.battle);
    // As before the switches came: the guide shows exploring and in battle.
    CHECK(logic::shown(fresh, Mode::Field, false));
    CHECK(logic::shown(fresh, Mode::Battle, false));
}

TEST(control_guide_exploring_switch_hides_only_exploring)
{
    const logic::Switches on{false, true};
    CHECK(!logic::shown(on, Mode::Field, false));
    CHECK(logic::shown(on, Mode::Battle, false));
}

TEST(control_guide_battle_switch_hides_only_battle)
{
    const logic::Switches on{true, false};
    CHECK(logic::shown(on, Mode::Field, false));
    CHECK(!logic::shown(on, Mode::Battle, false));
}

TEST(control_guide_both_off_hides_both)
{
    const logic::Switches on{false, false};
    CHECK(!logic::shown(on, Mode::Field, false));
    CHECK(!logic::shown(on, Mode::Battle, false));
}

TEST(control_guide_never_outside_field_and_battle)
{
    for (const bool field : {false, true})
        for (const bool battle : {false, true})
            for (const bool map : {false, true})
                CHECK(!logic::shown(logic::Switches{field, battle}, Mode::Other, map));
}

TEST(control_guide_full_map_still_hides_exploring_guide)
{
    // As before: none of the field's buttons act over the full map.
    CHECK(!logic::shown(logic::Switches{}, Mode::Field, true));
    // The battle guide never looks at the map.
    CHECK(logic::shown(logic::Switches{}, Mode::Battle, true));
}

TEST(control_guide_saving_note_follows_exploring_guide)
{
    // Under the guide only while exploring with its guide on; else in its own place.
    CHECK(logic::noteUnderGuide(logic::Switches{true, true}, Mode::Field));
    CHECK(logic::noteUnderGuide(logic::Switches{true, false}, Mode::Field));
    CHECK(!logic::noteUnderGuide(logic::Switches{false, true}, Mode::Field));
    CHECK(!logic::noteUnderGuide(logic::Switches{true, true}, Mode::Battle));
    CHECK(!logic::noteUnderGuide(logic::Switches{true, true}, Mode::Other));
}

TEST(control_guide_tells_a_carried_thing)
{
    CHECK(logic::carrying("#\x8E\x9D\x82\xBF"));
    CHECK(!logic::carrying("#1\x83"));
    CHECK(!logic::carrying("\x8F" "e"));
    CHECK(!logic::carrying(""));
}

TEST(control_guide_keys_are_two_settings_file_keys)
{
    CHECK(fileKey(logic::kFieldKey));
    CHECK(fileKey(logic::kBattleKey));
    CHECK(std::strcmp(logic::kFieldKey, logic::kBattleKey) != 0);
    CHECK_EQ(std::string(logic::kFieldKey), std::string("control_guide_field"));
    CHECK_EQ(std::string(logic::kBattleKey), std::string("control_guide_battle"));
}

TEST(control_guide_rows_on_view_page)
{
    for (const char *key : {logic::kFieldKey, logic::kBattleKey})
    {
        std::string page;
        int found = 0;
        const list::Row *row = findRow(key, page, found);
        CHECK_EQ(found, 1);
        if (row == nullptr)
            continue;
        CHECK_EQ(page, std::string("Remaster"));
        CHECK(row->kind == list::Kind::Switch);
        // Takes effect at once, no restart.
        CHECK(!row->restart);
        CHECK(row->label != nullptr && std::strlen(row->label) <= 23);
        // The game's box holds about 43 letters.
        CHECK(row->hint != nullptr && std::strlen(row->hint) <= 43);
    }
}

TEST(control_guide_settings_pages_keep_room)
{
    // settings_pages.cpp keeps room for 160 rows' descriptions (kMostRows).
    int count = 0, shared = 0;
    const list::Page *pages = list::pages(count);
    for (int at = 0; at < count; ++at)
        shared += pages[at].shared;
    CHECK(shared < 160);
}
