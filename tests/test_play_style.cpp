// Play Style (src/play_style_logic.h).

#include "check.h"
#include "play_style_logic.h"
#include "settings_list.h"
#include "../thirdparty/dq8-gfx/src/ui/effects_start_logic.h"

#include <algorithm>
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

TEST(settings_marked_experimental_fit_and_the_proven_are_not)
{
    std::set<std::string> marked;
    int count = 0;
    const rg::settingslist::Page *pages = rg::settingslist::pages(count);
    for (int at = 0; at < count; ++at)
        for (int row = 0; row < pages[at].count; ++row)
        {
            const rg::settingslist::Row &one = pages[at].rows[row];
            if (!one.experimental)
                continue;
            marked.insert(one.key);
            // The game's box holds about 43 letters.
            CHECK(std::strlen(rg::settingslist::kExperimentalHint) + std::strlen(one.hint) <= 43u);
        }
    for (const char *key : {"reflections", "close_shadows", "surface_detail", "living_world", "motion_blur"})
        CHECK(marked.count(key) == 1u);
    for (const char *key : {"native_renderer", "resolution", "smooth_edges", "texture_filtering", "brightness", "draw_distance"})
        CHECK(marked.count(key) == 0u);
}

// The effects that need Native Renderer start off, in a new install and in one that never had it on.
TEST(effects_that_need_the_native_renderer_start_off)
{
    namespace start = dq8::ui::logic;
    int off = 0;
    for (const logic::Setting &setting : logic::kSettings)
        if (start::nativeEffect(setting.key))
        {
            ++off;
            CHECK_EQ(logic::wanted(setting, logic::kModern, {}), 0);
        }
    CHECK_EQ(off, 13);
    CHECK(!start::keepsEffects(false, false)); // an older file, Native Renderer never on
    CHECK(start::keepsEffects(false, true));   // an older file, played with it on
    CHECK(start::keepsEffects(true, false));   // a file from now on
    CHECK_EQ(start::withoutEffects("grass = 3\nsprint = 1\nmotion_blur = 1\nambient_occlusion = 2\n"),
             std::string("sprint = 1\nambient_occlusion = 2\n"));
    CHECK_EQ(start::withoutEffects(""), std::string());
}

TEST(play_style_classic_has_none_of_the_added_effects)
{
    std::set<std::string> found;
    for (const logic::Setting &setting : logic::kSettings)
        for (const char *key : {"ambient_occlusion", "smooth_edges", "texture_filtering", "sharpening", "reflections",
                                "close_shadows", "soft_light", "light_shafts", "surface_detail", "grass", "water_detail",
                                "metal_shine", "fire_light", "sky_life", "rounder_shapes", "living_world", "motion_blur",
                                "typeface_letters"})
            if (std::string(key) == setting.key)
            {
                found.insert(key);
                CHECK(logic::wanted(setting, logic::kClassic, {}) == 0);
            }
    CHECK_EQ(found.size(), size_t(18));
}

TEST(play_style_the_others_change_what_there_is)
{
    std::set<std::string> known, seen;
    for (const logic::Setting &setting : logic::kSettings)
        known.insert(setting.key);
    for (const logic::Change &change : logic::kChanges)
    {
        CHECK(known.count(change.key) == 1u);
        CHECK(seen.insert(std::to_string(change.style) + change.key).second);
        CHECK(change.style > logic::kClassicHd && change.style < logic::kStyles);
    }
    CHECK(std::size(logic::kStyleNotes) == size_t(logic::kStyles));
    for (const char *key : logic::kPicture)
        CHECK(known.count(key) == 1u);
    const logic::Values kept = {{"encounter_rate", 25}, {"sprint", 0}, {"resolution", 5}};
    const logic::Setting rate{"encounter_rate", 100, 100}, sprint{"sprint", 1, 0}, scale{"resolution", logic::kAsItIs, 2};
    CHECK(logic::wanted(rate, logic::kStory, kept) == 50);
    CHECK(logic::wanted(sprint, logic::kStory, kept) == 0); // the player's own where nothing is changed
    CHECK(logic::wanted(rate, logic::kModern, kept) == 25);
    CHECK(logic::wanted(rate, logic::kClassicHd, kept) == 100);
    CHECK(logic::wanted(scale, logic::kClassicHd, kept) == 5);
    CHECK(logic::wanted(scale, logic::kClassic, kept) == 2);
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
