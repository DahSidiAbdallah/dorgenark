#pragma once

#include <cstddef>
#include <map>
#include <sstream>
#include <string>

// "Play Style" (the Remaster page's first row): Classic sets every switch and number that
// changes how the game plays or looks to what the PS2 game does; Modern puts back what the
// player had before (kept in modern-settings.txt beside settings.ini), or this table's
// Modern when there is none. Each row can still be changed on its own after either.
//
// The other styles start from what the player had in Modern and change a few things of it
// (kChanges): Classic HD plays as Classic with Modern's picture, Story is an easy ride through
// the tale, Cinematic clears the screen and gives the picture its best, Challenge makes the
// battles count. Going back to Modern puts the player's own settings back from any of them.
//
// The graphics go to the Low preset (2x: at 1x small text can not be read), and the texture
// packs off (graphics.cpp, followPlayStyle). Left alone: the window, 60 FPS, widescreen, the sound, the
// languages, the controller's own settings and what waits for the next start.
namespace rg::playstyle::logic
{

constexpr const char *kKey = "play_style";
constexpr int kModern = 0, kClassic = 1, kClassicHd = 2, kStory = 3, kCinematic = 4, kChallenge = 5;
constexpr const char *kStyleNames[] = {"Modern", "Classic", "Classic HD", "Story", "Cinematic", "Challenge"};
constexpr const char *kStyleNotes[] = {
    "Modern: your own settings are back",
    "Classic: plays and looks like the PS2 game",
    "Classic HD: plays like the PS2 game, with your picture",
    "Story: fewer battles, bigger rewards",
    "Cinematic: a clear screen and the richest picture",
    "Challenge: more battles, smaller rewards, dearer shops",
};
constexpr int kStyles = static_cast<int>(sizeof(kStyleNames) / sizeof(kStyleNames[0]));

// The switches with a row of their own from 2026-12-17.
constexpr const char *kMenuHints = "menu_hints";
constexpr const char *kModernCamera = "modern_camera";
constexpr const char *kSprint = "sprint";
constexpr const char *kMarkers = "field_markers";
constexpr const char *kQuickMenus = "quick_menus";
constexpr const char *kModernButtons = "modern_buttons";
constexpr const char *kAllies = "smart_allies";
constexpr const char *kGun = "gun_comfort";
constexpr const char *kAutosave = "autosave_on_transporter";

// A Modern of kAsItIs, with nothing kept: the setting stays.
constexpr int kAsItIs = -1;
struct Setting
{
    const char *key;
    int modern, classic;
};
constexpr Setting kSettings[] = {
    {"map_relief", 1, 0},
    {"control_guide_field", 1, 0},
    {"control_guide_battle", 1, 0},
    {kMenuHints, 1, 0},
    {"input_prompts", 0, 2},
    {kModernCamera, 1, 0},
    {kSprint, 1, 0},
    {kMarkers, 1, 0},
    {kQuickMenus, 1, 0},
    {kModernButtons, 1, 0},
    {kAllies, 1, 0},
    {kGun, 1, 0},
    {kAutosave, 1, 0},
    {"save_anywhere", 0, 0},
    {"more_combos", 1, 0},
    {"lock_reticle", 1, 0},
    {"closer_switch", 1, 0},
    {"auto_relock", 1, 0},
    {"snappy_moves", 1, 0},
    {"smooth_turning", 1, 0},
    {"hit_stop", 1, 0},
    {"sword_gun_chain", 1, 0},
    {"roaming", 0, 0},
    {"instant_text", 0, 0},
    {"skip_ability_scene", 0, 0},
    {"skip_opening", 0, 0},
    {"instant_loading_recap", 0, 0},
    {"menu_pages", 1, 0},
    {"insect_care", 1, 0},
    {"insects_never_escape", 0, 0},
    {"factory_autobuild", 1, 0},
    {"factory_sixty", 1, 0},
    {"allies_keep_distance", 0, 0},
    {"full_action_gauge", 0, 0},
    {"always_drop", 0, 0},
    {"keep_items", 0, 0},
    {"challenges_any_level", 0, 0},
    {"resolution", kAsItIs, 2},
    {"smooth_edges", 1, 0},
    {"texture_filtering", 4, 0},
    {"effects_quality", 2, 0},
    {"sharper_picture", kAsItIs, 0},
    {"color_boost", kAsItIs, 0},
    {"typeface_letters", 1, 0},
    {"distance_blur", 1, 1},
    {"ambient_occlusion", 2, 0},
    {"sharpening", 0, 0},
    {"reflections", 0, 0},
    {"close_shadows", 0, 0},
    {"soft_light", 0, 0},
    {"light_shafts", 0, 0},
    {"surface_detail", 0, 0},
    {"grass", 0, 0},
    {"water_detail", 0, 0},
    {"metal_shine", 0, 0},
    {"fire_light", 0, 0},
    {"sky_life", 0, 0},
    {"rounder_shapes", 0, 0},
    {"living_world", 0, 0},
    {"motion_blur", 0, 0},
    // Rich, the default; Classic's Mild matters not, the effects themselves being off.
    {"effects_strength", 1, 0},
    {"action_gauge", 200, 100},
    {"encounter_rate", 100, 100},
    {"challenge_chance", 100, 100},
    {"battle_experience", 100, 100},
    {"battle_money", 100, 100},
    {"weapon_growth", 100, 100},
    {"item_drops", 100, 100},
    {"drop_amount", 1, 1},
    {"shop_prices", 100, 100},
    {"field_of_view", 52, 52},
    {"camera_distance", 100, 100},
    {"draw_distance", 100, 100},
    {"minimap_size", 100, 100},
    {"compass_size", 100, 100},
};

// The rows of kSettings that are the picture: Classic HD leaves them as in Modern.
constexpr const char *kPicture[] = {
    "resolution",        "smooth_edges",  "texture_filtering", "effects_quality", "sharper_picture",
    "color_boost",       "typeface_letters", "distance_blur",  "ambient_occlusion", "sharpening",
    "reflections",       "close_shadows", "soft_light",        "light_shafts",    "effects_strength",
    "field_of_view",     "draw_distance", "surface_detail",
    "grass",             "water_detail",  "metal_shine",       "fire_light",      "sky_life",
    "rounder_shapes",    "living_world",  "motion_blur",
};
constexpr bool sameText(const char *a, const char *b)
{
    for (; *a && *a == *b; ++a, ++b)
    {
    }
    return *a == *b;
}
constexpr bool picture(const char *key)
{
    for (const char *one : kPicture)
        if (sameText(one, key))
            return true;
    return false;
}

// What the other styles change of the player's own settings.
struct Change
{
    int style;
    const char *key;
    int value;
};
constexpr Change kChanges[] = {
    {kStory, "encounter_rate", 50},
    {kStory, "battle_experience", 200},
    {kStory, "battle_money", 200},
    {kStory, "weapon_growth", 300},
    {kStory, "item_drops", 200},
    {kStory, "shop_prices", 75},
    {kStory, "action_gauge", 300},
    {kStory, "skip_ability_scene", 1},
    {kStory, kAutosave, 1},
    {kStory, kMarkers, 1},
    {kStory, kAllies, 1},
    {kCinematic, "control_guide_field", 0},
    {kCinematic, "control_guide_battle", 0},
    {kCinematic, kMarkers, 0},
    {kCinematic, "minimap_size", 50},
    {kCinematic, "compass_size", 50},
    {kCinematic, "encounter_rate", 75},
    {kCinematic, "smooth_edges", 1},
    {kCinematic, "effects_quality", 2},
    {kCinematic, "distance_blur", 1},
    {kCinematic, "ambient_occlusion", 2},
    {kCinematic, "reflections", 1},
    {kCinematic, "close_shadows", 1},
    {kCinematic, "soft_light", 1},
    {kCinematic, "light_shafts", 1},
    {kCinematic, "surface_detail", 4},
    {kCinematic, "grass", 4},
    {kCinematic, "water_detail", 4},
    {kCinematic, "metal_shine", 4},
    {kCinematic, "fire_light", 4},
    {kCinematic, "sky_life", 4},
    {kCinematic, "rounder_shapes", 4},
    {kCinematic, "living_world", 4},
    {kCinematic, "motion_blur", 2},
    {kCinematic, "effects_strength", 1},
    {kChallenge, "encounter_rate", 125},
    {kChallenge, "battle_experience", 75},
    {kChallenge, "battle_money", 75},
    {kChallenge, "weapon_growth", 100},
    {kChallenge, "item_drops", 75},
    {kChallenge, "shop_prices", 150},
    {kChallenge, "action_gauge", 100},
    {kChallenge, "drop_amount", 1},
    {kChallenge, "full_action_gauge", 0},
    {kChallenge, "always_drop", 0},
    {kChallenge, "keep_items", 0},
    {kChallenge, "allies_keep_distance", 0},
    {kChallenge, "insects_never_escape", 0},
    {kChallenge, "challenges_any_level", 1},
};

using Values = std::map<std::string, int>;

// "key = value" a line.
inline std::string written(const Values &values)
{
    std::ostringstream out;
    for (const auto &[key, value] : values)
        out << key << " = " << value << '\n';
    return out.str();
}
inline Values parsed(const std::string &text)
{
    Values values;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line))
    {
        std::istringstream words(line);
        std::string key, equals;
        int value = 0;
        if (words >> key >> equals >> value && equals == "=")
            values[key] = value;
    }
    return values;
}

// What a setting takes going to a style; `kept` is what the player had in Modern.
inline int wanted(const Setting &setting, int style, const Values &kept)
{
    if (style == kClassic || (style == kClassicHd && !picture(setting.key)))
        return setting.classic;
    for (const Change &change : kChanges)
        if (change.style == style && sameText(change.key, setting.key))
            return change.value;
    const auto had = kept.find(setting.key);
    return had != kept.end() ? had->second : setting.modern;
}

} // namespace rg::playstyle::logic
