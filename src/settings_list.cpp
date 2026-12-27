#include "settings_list.h"

#include "control_guide_logic.h"
#include "play_style_logic.h"

#include <cstring>
#include <deque>
#include <iterator>
#include <vector>

namespace rg::settingslist
{
namespace
{

constexpr const char *kSides[] = {"Black", "Blurred", "Image"};
constexpr const char *kWalk[] = {"Hold", "Toggle"};
constexpr const char *kPrompts[] = {"Automatic", "Xbox", "PlayStation", "Keyboard"};
constexpr const char *kSync[] = {"On", "Fast", "Off"};
constexpr const char *kShape[] = {"Auto", "4:3", "16:9", "Native", "Stretch"};
constexpr const char *kFilter[] = {"Sharp", "Smooth", "Nearest", "FSR 1"};
constexpr const char *kCorner[] = {"Top Left", "Top Right", "Bottom Left", "Bottom Right"};
constexpr const char *kSpeed[] = {"2x", "3x", "4x", "No Limit"};
constexpr const char *kLanguage[] = {"English", "Francais", "Deutsch", "Espanol", "Italiano"};

constexpr Row toggle(const char *key, const char *label, const char *hint, bool restart = false)
{
    return {key, label, Kind::Switch, "", hint, nullptr, 0, restart};
}
constexpr Row number(const char *key, const char *label, const char *suffix, const char *hint)
{
    return {key, label, Kind::Number, suffix, hint};
}
template <size_t Count>
constexpr Row choice(const char *key, const char *label, const char *const (&names)[Count], const char *hint,
                     bool restart = false)
{
    return {key, label, Kind::Number, "", hint, names, static_cast<int>(Count), restart};
}
// What works in the places seen, on the cards tried, and is not certain beyond them: all that the
// Native Renderer draws, and Sharp Letters. Taken off a row once it is proven.
constexpr Row experimental(Row row)
{
    row.experimental = true;
    return row;
}
constexpr Row open(const char *key, const char *label, const char *hint)
{
    return {key, label, Kind::Open, "", hint};
}

// The game's own page, as its Settings has it first: these are the save's (game_options.h).
constexpr const char *kHeight[] = {"Low", "High"};
constexpr const char *kOutput[] = {"Stereo", "Mono"};
constexpr const char *kTurn[] = {"Normal", "Reversed"};
constexpr Row kGame[] = {
    choice("game_battle_camera", "Battle Camera", kHeight, "How high the camera is in battle."),
    toggle("game_auto_lock", "Auto Lock-on", "Locks on to an enemy by itself."),
    choice("game_sound_output", "Sound", kOutput, "Mono plays the same in both ears."),
    toggle("game_cursor_memory", "Cursor Memory", "Menus open where you left them."),
    toggle("game_compass", "Show Compass", "The compass while you explore."),
    toggle("game_minimap", "Show Mini-map", "The small map while you explore."),
    choice("game_camera_y", "Camera Rotation (U/D)", kTurn, "Which way up and down turn the camera."),
    choice("game_camera_x", "Camera Rotation (L/R)", kTurn, "Which way left and right turn the camera."),
    toggle("game_battle_messages", "Battle Messages", "What happens in battle, in words."),
    toggle("game_active_chat", "Active Chat", "Your party talks as you explore."),
};

// What this version adds to how the game plays, each with its switch, and one for them all
// (play_style_logic.h; the rest of them are on Feel, Gameplay and Extras).
constexpr Row kRemaster[] = {
    choice(playstyle::logic::kKey, "Play Style", playstyle::logic::kStyleNames, "Ready-made setups. Modern brings yours back."),
    toggle("map_relief", "New Maps", "Off brings back the original maps."),
    toggle(controlguide::logic::kFieldKey, "Button List: Explore", "The button list, top right, as you explore."),
    toggle(controlguide::logic::kBattleKey, "Button List: Battle", "The button list, top right, in battle."),
    toggle(playstyle::logic::kMenuHints, "Button Hints: Menus", "The buttons shown in the Items and Allies menus."),
    toggle(playstyle::logic::kModernButtons, "Modern Buttons", "Menu on Start, map on [tri], pause on Select."),
    toggle(playstyle::logic::kModernCamera, "Modern Camera", "Stays where you turn it, and can look up."),
    toggle(playstyle::logic::kSprint, "Sprint and Walk", "[r2] sprints, [l2] walks."),
    toggle(playstyle::logic::kMarkers, "Field Markers", "Where the story goes, and where you land."),
    toggle(playstyle::logic::kQuickMenus, "Quick Menus", "Faster menus; mark and move many items."),
    toggle("menu_pages", "Insectron and Toady", "Traps, Insectors and fusions in the main menu."),
    toggle(playstyle::logic::kAllies, "Smarter Allies", "Orders on [r1], and allies that break shields."),
    toggle(playstyle::logic::kGun, "Easier Guns", "Fast reloads, and shots don't cost Action."),
    toggle(playstyle::logic::kAutosave, "Autosave", "Saves when you step on a transporter."),
};

// Nine rows fill a page of the game's Settings; more go on to a second one there.
constexpr Row kDisplay[] = {
    toggle("fullscreen", "Full Screen", "Fills the whole screen. F11 does it too."),
    toggle("widescreen", "Widescreen", "Fills a wide screen with the picture."),
    choice("aspect", "Shape", kShape, "Auto follows the window."),
    toggle("sixty_fps", "60 FPS (Next Start)", "Smoother motion, from the next start.", true),
    choice("vsync", "VSync", kSync, "Stops tearing. Fast has less delay."),
    choice("filter", "Filter", kFilter, "How the picture is enlarged."),
    number("fsr_sharpness", "FSR Sharpness", "%", "For the FSR 1 filter only."),
    choice("sides", "Borders", kSides, "What fills the bars beside the picture."),
};
constexpr const char *kQuality[] = {"Low", "Medium", "High", "Ultra", "Custom"};
constexpr const char *kOcclusion[] = {"Off", "On", "High"};
constexpr const char *kTextures[] = {"Off", "2x", "4x", "8x", "16x"};
constexpr const char *kEffects[] = {"Low", "Medium", "High"};
constexpr const char *kSharpen[] = {"Off", "Low", "High"};
constexpr const char *kLevels[] = {"Off", "Low", "Medium", "High", "Ultra"}; // of each effect of the new look
constexpr const char *kBlur[] = {"Off", "Low", "Medium", "High"};
constexpr const char *kStrength[] = {"Mild", "Rich", "Bold"};
constexpr Row kGraphics[] = {
    choice("graphics_quality", "Quality", kQuality, "Sets the next 18 rows. Low suits older PCs."),
    number("resolution", "Resolution", "x", "Sharper picture; high needs a strong PC."),
    choice("ambient_occlusion", "Occlusion", kOcclusion, "Soft shade in corners; High: experimental."),
    toggle("smooth_edges", "Smooth Edges", "Softens jagged outlines. Costs little."),
    choice("texture_filtering", "Texture Filter", kTextures, "Keeps floors and walls sharp at a slant."),
    choice("effects_quality", "Effects", kEffects, "How fine glows and spell effects are."),
    choice("sharpening", "Sharpening", kSharpen, "Crisper textures and edges. Costs little."),
    experimental(toggle("reflections", "Reflections", "Water and metal mirror.")),
    experimental(toggle("close_shadows", "Sun Shadows", "Real shadows from the sun.")),
    experimental(toggle("soft_light", "Soft Light", "Bright places light others.")),
    experimental(toggle("light_shafts", "Light Shafts", "Sunlight shows in the air.")),
    experimental(choice("surface_detail", "Surface Detail", kLevels, "Depth for walls and ground.")),
    experimental(choice("grass", "Plants", kLevels, "Grass, ferns, ivy and vines.")),
    experimental(choice("water_detail", "Water", kLevels, "Finer waves and a soft shore.")),
    experimental(choice("metal_shine", "Metal Shine", kLevels, "Metal mirrors a little.")),
    experimental(choice("fire_light", "Fire and Lamps", kLevels, "Fires and lamps light people.")),
    experimental(choice("sky_life", "Sky and Air", kLevels, "Clouds, birds, blown leaves.")),
    experimental(choice("rounder_shapes", "Round Shapes", kLevels, "People look less blocky.")),
    experimental(choice("living_world", "Living World", kLevels, "Small life in every region.")),
    experimental(choice("effects_strength", "Effects Strength", kStrength, "How strong these effects are.")),
    number("draw_distance", "Draw Distance", "%", "How far away things are drawn."),
    experimental(choice("motion_blur", "Motion Blur", kBlur, "Smears as the view turns.")),
    toggle("distance_blur", "Distance Blur", "Blurs what is far away, as the game did."),
    toggle("color_boost", "Color Boost", "Brighter, richer colors."),
    number("brightness", "Brightness", "%", "Lighter or darker picture, menus too."),
    experimental(toggle("native_renderer", "Native Renderer", "Smoother, from next start.", true)),
    experimental(toggle("typeface_letters", "Sharp Letters", "Text drawn sharp, from fonts.")),
};
constexpr Row kView[] = {
    number("field_of_view", "Field of View", "", "How wide the camera sees."),
    number("camera_distance", "Camera Dist.", "%", "How far the camera sits behind you."),
    toggle("sharper_picture", "Sharper Picture", "Drops the blur meant for old TVs."),
    toggle("integer_scaling", "Whole Scaling", "Even pixels, with borders around."),
    number("minimap_size", "Minimap Size", "%", "The size of the map in the corner."),
    number("compass_size", "Compass Size", "%", "The size of the compass."),
};
constexpr Row kSound[] = {
    number("volume", "Volume", "%", "How loud the whole game is."),
    toggle("mute", "Mute", "Turns all sound off."),
    toggle("mute_background", "Mute Behind", "Silent while another window is in front."),
    choice("text_language", "Text", kLanguage, "Needs the European disc. From next start.", true),
    toggle("japanese_voices", "Japanese Voices", "Needs the Japanese disc. From next start.", true),
};
constexpr Row kControls[] = {
    choice("input_prompts", "Prompts", kPrompts, "Automatic follows what you used last."),
    toggle("mouse_control", "Mouse Control", "Camera, attacks, and menus by pointer."),
    number("mouse_speed", "Mouse Speed", "%", "How fast the mouse turns the camera."),
    choice("walk_mode", "[l2] Walk", kWalk, "[l2] walks while held, or tap to toggle."),
    toggle("rumble", "Rumble", "The controller vibrates with the game."),
    toggle("invert_x", "Invert Camera X", "Swaps the camera's left and right."),
    toggle("invert_y", "Invert Camera Y", "Swaps the camera's up and down."),
    number("dead_zone", "Dead Zone", "%", "Ignores the small drift of a worn stick."),
    number("trigger_press", "Trigger Press", "%", "How far a trigger goes before it counts."),
    open("bindings", "Buttons and Keys", "Choose what every button and key does."),
};
constexpr Row kFeel[] = {
    toggle("auto_relock", "Next Lock-On", "After a kill, lock on to the next enemy."),
    toggle("closer_switch", "Nearer Lock-On", "A clearly nearer enemy takes over, unless you chose this one."),
    toggle("lock_reticle", "Lock-On Marker", "A red ring marks the enemy you lock on to."),
    toggle("more_combos", "More Combos", "Quicker attacks, plus dash-ins and finishers."),
    toggle("sword_gun_chain", "Sword into Gun", "Shoot in the middle of a sword swing."),
    toggle("hit_stop", "Hit Impact", "Blows freeze the fight for a split second."),
    toggle("snappy_moves", "Snappy Moves", "Instant starts and stops, arcing jumps."),
    toggle("smooth_turning", "Smooth Turning", "Turn smoothly instead of snapping round."),
    toggle("roaming", "Roaming Battles", "See battles coming: no random encounters."),
};
constexpr Row kGameplay[] = {
    toggle("instant_text", "Instant Text", "Text appears a page at a time."),
    toggle("skip_ability_scene", "Skip Spell Scenes", "Spell and special move scenes are cut."),
    toggle("skip_opening", "Skip the Opening", "Goes straight to the title screen."),
    toggle("instant_loading_recap", "Quick Loading Recap", "Story recap appears whole when loading."),
    toggle("insect_care", "Easy Insector Care", "Feed Insectors freely; life stays full."),
    toggle("insects_never_escape", "Insects Never Escape", "Every insect at a trap is caught."),
    toggle("factory_autobuild", "Factory Autobuild", "Builds a Factory plan with one press."),
    toggle("factory_sixty", "Factory at 60 FPS", "Smoother. Off, the Factory's own 30."),
};
constexpr Row kExtras[] = {
    number("action_gauge", "Action Gauge", "%", "How fast the Action Gauge refills."),
    toggle("full_action_gauge", "Full Action Gauge", "The Action Gauge never runs out."),
    toggle("allies_keep_distance", "Allies Keep Distance", "Allies stop further from enemies."),
    number("encounter_rate", "Encounters", "%", "How often you meet enemies."),
    number("challenge_chance", "Challenges", "%", "How often battles come with a Challenge."),
    toggle("challenges_any_level", "Any-Level Challenges", "Challenges even when you outlevel an area."),
    number("battle_experience", "Experience", "%", "How much experience battles give."),
    number("battle_money", "Money", "%", "How much money battles give."),
    number("weapon_growth", "Weapon Growth", "%", "How fast weapons grow in won battles."),
    number("item_drops", "Item Drops", "%", "How likely enemies are to drop items."),
    toggle("always_drop", "Always Drop Items", "Enemies leave every item they can."),
    number("drop_amount", "Items per Drop", "x", "How many items each drop gives."),
    number("shop_prices", "Shop Prices", "%", "What shops charge you."),
    toggle("keep_items", "Items Never Run Out", "Using an item never uses it up."),
    toggle("bigger_bag", "Bag Page 7 (Next Start)", "A seventh bag page, from the next start.", true),
    toggle("director_cut_balance", "Director's Cut Stats", "Needs the Japanese disc. From next start.", true),
    toggle("director_cut_enemies", "Director's Cut Foes", "Needs the Japanese disc. From next start.", true),
    toggle("director_cut_party_ai", "Director's Cut Allies", "Needs the Japanese disc. From next start.", true),
};
constexpr Row kSystem[] = {
    toggle("show_fps", "Show Frame Rate", "A counter in a corner. F3 does it too."),
    choice("fps_corner", "Counter", kCorner, "Where the frame rate is shown."),
    toggle("notifications", "Messages", "Short notes, as for a new controller."),
    toggle("hide_cursor", "Hide Idle Mouse", "The pointer goes while you don't move it."),
    toggle("pause_background", "Pause Behind", "Stops while another window is in front."),
    choice("fast_forward", "Fast-Forward", kSpeed, "How fast F4 plays. Music keeps its pace."),
    toggle("save_anywhere", "Save Anywhere", "[r1] + (A) opens the Transporter menu."),
    toggle("achievements", "RetroAchievements", "Earn RetroAchievements while you play."),
    toggle("check_updates", "Check for Updates", "Says when a new version is out."),
    toggle("watchdog", "Bug Watchdog", "Notes odd things in watchdog-report.txt."),
    open("achievements_list", "Achievements", "Sign in, and see what you have earned."),
    open("bestiary", "Bestiary", "Monsters, what they drop, and weapons."),
    open("shortcuts", "Shortcuts", "Every key and button of this menu."),
    open("problem_report", "Report a Problem", "Puts the crash log in one file, ready to send."),
    open("about", "About", "Version, credits and the project's pages."),
    open("quit", "Quit the Game", "Asks first."),
};

template <size_t Count>
constexpr Page page(const char *name, const Row (&rows)[Count])
{
    int shared = 0;
    for (const Row &row : rows)
    {
        shared += row.kind != Kind::Open ? 1 : 0;
    }
    return {name, rows, static_cast<int>(Count), shared};
}
// Shown by the launcher alone: the game's Settings has this page itself.
constexpr Page kGamePage{"Game", kGame, static_cast<int>(std::size(kGame)), 0};

constexpr Page kPages[] = {
    kGamePage,
    page("Remaster", kRemaster),
    page("Graphics", kGraphics), page("Display", kDisplay), page("View", kView), page("Sound", kSound),       page("Controls", kControls),
    page("Feel", kFeel),         page("Gameplay", kGameplay), page("Extras", kExtras), page("System", kSystem),
};

struct Added
{
    std::string page, key, label, hint;
};
std::deque<Added> &added()
{
    static std::deque<Added> rows;
    return rows;
}

} // namespace

const Page *pages(int &count)
{
    count = static_cast<int>(std::size(kPages));
    static std::vector<std::vector<Row>> rows;
    static const std::vector<Page> list = [] {
        std::vector<Page> out(std::begin(kPages), std::end(kPages));
        rows.resize(out.size());
        for (size_t at = 0; at < out.size(); ++at)
        {
            Page &page = out[at];
            rows[at].assign(page.rows, page.rows + page.count);
            for (const Added &one : added())
            {
                if (one.page == page.name)
                {
                    rows[at].insert(rows[at].begin() + page.shared,
                                    toggle(one.key.c_str(), one.label.c_str(), one.hint.c_str()));
                    ++page.count;
                    ++page.shared;
                }
            }
            page.rows = rows[at].data();
        }
        return out;
    }();
    return list.data();
}

void addSwitch(const char *page, const std::string &key, const std::string &label, const std::string &hint)
{
    added().push_back({page, key, label, hint});
}

} // namespace rg::settingslist
