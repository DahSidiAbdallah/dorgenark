// Play Style (src/play_style_logic.h).

#include "check.h"
#include "play_style_logic.h"
#include "settings_list.h"

#include <cstring>
#include <set>
#include <string>

namespace logic = rg::playstyle::logic;

TEST(play_style_every_setting_has_a_row)
{
    std::set<std::string> listed;
    int count = 0;
    const rg::settingslist::Page *pages = rg::settingslist::pages(count);
    for (int at = 0; at < count; ++at)
        for (int row = 0; row < pages[at].count; ++row)
            listed.insert(pages[at].rows[row].key);
    CHECK(listed.count(logic::kKey) == 1u);
    std::set<std::string> seen;
    for (const logic::Setting &setting : logic::kSettings)
    {
        CHECK(listed.count(setting.key) == 1u);
        CHECK(seen.insert(setting.key).second);
    }
}

TEST(play_style_modern_comes_back_as_it_was)
{
    const logic::Setting gauge{"action_gauge", 200, 100};
    const logic::Values kept = logic::parsed(logic::written({{"action_gauge", 350}, {"sprint", 0}}));
    CHECK(kept.size() == 2u);
    CHECK(logic::wanted(gauge, logic::kClassic, kept) == 100);
    CHECK(logic::wanted(gauge, logic::kModern, kept) == 350);
    CHECK(logic::wanted(gauge, logic::kModern, {}) == 200);
    // With nothing kept, the resolution stays what it is.
    const logic::Setting scale{"resolution", logic::kAsItIs, 2};
    CHECK(logic::wanted(scale, logic::kClassic, {}) == 2);
    CHECK(logic::wanted(scale, logic::kModern, {}) == logic::kAsItIs);
    CHECK(logic::parsed("junk\n= 3\nsprint 1\n").empty());
}
