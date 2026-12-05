#include "settings_pages.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>

#include "free_camera.h"
#include "overlay/overlay_manager.h"
#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::settingspages
{
namespace
{

constexpr uint32_t kOptionsSetItem = 0x0034F5C0u;
constexpr uint32_t kOptionsRefresh = 0x0034F8E0u;
constexpr uint32_t kOptionsCloseState = 0x0034FC20u;
constexpr uint32_t kOptionsSelectState = 0x0034FE70u;
constexpr uint32_t kOptionsOpenState = 0x0034FF50u;
constexpr uint32_t kOptionLoadValue = 0x00350240u;
// The title screen's Options, in TITLE.BIN: the same screen under its own ids.
constexpr uint32_t kTitleToggle = 0x004EF3F0u;
constexpr uint32_t kTitleRefreshAll = 0x004EF710u;
constexpr uint32_t kTitleCursorMove = 0x004EF940u;
constexpr uint32_t kTitleClose = 0x004EFC10u;
constexpr uint32_t kTitleTick = 0x004EFDD0u;
constexpr uint32_t kTitleOpen = 0x004EFEB0u;
constexpr uint32_t kDimShade = 0x0047D288u;

// Where one of the two screens keeps what the pages change.
struct Ui
{
    uint32_t layout;
    uint32_t grids;
    // The column and row its cursor callback last saw.
    uint32_t lastColumn;
    uint32_t lastRow;
    uint16_t gridTag;
    uint16_t labels;
    uint16_t rowBar;
    uint16_t firstChoice;
    uint16_t hand;
};
constexpr Ui kMenuUi{0x00482360u, 0x00482364u, 0x00482E84u, 0x00482E86u, 0x1Du, 0x1B4u, 0x1B5u, 0x1B7u, 0x1CBu};
constexpr Ui kTitleUi{0x00484254u, 0x00484258u, 0x00484260u, 0x00484262u, 0x7536u, 0x49u, 0x4Au, 0x4Cu, 0x60u};
// The screen up now, set by whichever screen's function runs (the game
// thread's alone).
const Ui *g_ui = &kMenuUi;
constexpr int kRows = 10;
constexpr int kChoices = kRows * 2;
constexpr int kRowHeight = 30;
// Widget fields: flags (bit 0 hidden), position (and where it is headed),
// colour, sprite and text arrays; a sprite's v; a text's string.
constexpr uint32_t kWidgetFlags = 0x1Cu;
constexpr uint32_t kWidgetPos = 0x14u;
constexpr uint32_t kWidgetPosTarget = 0x60u;
constexpr uint32_t kWidgetColour = 0x30u;
constexpr uint32_t kWidgetSprites = 0x20u;
constexpr uint32_t kWidgetTexts = 0x28u;
constexpr uint32_t kSpriteV = 0xAu;
// A choice draws two sprites (x, y, w, h, u, v, its piece's w and h, ...;
// a list ended by x -1): its button, the same picture for every choice
// (the upper half picked, the lower not), and its word, a piece of the
// words' picture. The game's page has Low and High on row 0, On and Off
// on row 3.
constexpr uint32_t kSpriteBytes = 0x20u;
constexpr int kOnChoice = 6;
constexpr uint32_t kTextString = 0x4u;
constexpr uint32_t kTextStride = 0x10u;
constexpr int16_t kLowerHalf = 0x1A;
// Pad 1: this frame's buttons and the lock that makes the game read none.
constexpr uint32_t kPad1 = 0x004B2570u;
constexpr uint32_t kPadButtons = 0x4u;
constexpr uint32_t kPadLock = 0x24Cu;
constexpr uint32_t kButtonL1 = 0x4u;
constexpr uint32_t kButtonR1 = 0x8u;
constexpr uint32_t kButtonRight = 0x2000u;
constexpr uint32_t kButtonLeft = 0x8000u;
// A number's slider: held, it steps again after this, then this often.
constexpr auto kRepeatDelay = std::chrono::milliseconds(400);
constexpr auto kRepeatEvery = std::chrono::milliseconds(70);
constexpr uint32_t kTextBytes = 48u;

enum class Kind
{
    Switch,
    Number,
};

struct Row
{
    const char *key;
    const char *label;
    Kind kind;
    const char *suffix;
    // A number that names a choice: its value's name in the label.
    const char *const *names = nullptr;
};

// The F1 menu's Display > Borders, in its order, and its named choices.
constexpr const char *kSidesNames[] = {"Black", "Blurred", "Image"};
constexpr const char *kWalkNames[] = {"Hold", "Toggle"};
constexpr const char *kPromptNames[] = {"Automatic", "Xbox", "PlayStation", "Keyboard"};
// On the two buttons of a row with more names than buttons.
constexpr const char *kBackWord = "< Back";
constexpr const char *kNextWord = "Next >";

struct Description
{
    const char *key;
    const char *text;
};
// One short line each: the box under the selected row holds about 43 letters.
constexpr Description kDescriptions[] = {
    {"widescreen", "Fills a wide screen with the picture."},
    {"menus_standard", "Menus unstretched, with bars at the sides."},
    {"sixty_fps", "Smoother motion, from the next start."},
    {"field_of_view", "How wide the camera sees."},
    {"draw_distance", "How far away things are drawn."},
    {"sides", "What fills the bars beside the picture."},
    {"distance_blur", "Blurs what is far away, as the game did."},
    {"calm_completed", "No random battles once all Transporters are found."},
    {"minimap_size", "The size of the map in the corner."},
    {"map_relief", "Maps show this floor's rooms raised, in 3D."},
    {"map_stairs", "Stairs on the maps, narrowing as they climb."},
    {"compass_size", "The size of the compass."},
    {"camera_distance", "How far the camera sits behind you."},
    {"free_camera", "Move the camera freely; the party waits."},
    {"walk_mode", "[l2] walks while held, or tap to toggle."},
    {"smooth_turning", "Turn smoothly instead of snapping round."},
    {"auto_relock", "After a kill, lock on to the next enemy."},
    {"rumble", "The controller vibrates with the game."},
    {"closer_switch", "Locked on, a clearly nearer enemy takes over."},
    {"lock_reticle", "Red arrows mark the enemy you lock on to."},
    {"more_combos", "Mid-combo: toward to dash in, away to finish."},
    {"roaming", "See battles coming: no random encounters."},
    {"snappy_moves", "Start, stop and turn pace faster."},
    {"hit_stop", "Blows freeze the fight for a split second."},
    {"dodge_step", "[r1] + stick: side step, backflip, or leaping attack forward."},
    {"sword_gun_chain", "Shoot in the middle of a sword swing."},
    {"input_prompts", "Automatic follows what you used last."},
    {"mouse_control", "Camera, attacks, and menus by pointer."},
    {"mouse_speed", "How fast the mouse turns the camera."},
    {"save_anywhere", "[r1] + (A) opens the Transporter menu."},
    {"skip_opening", "Goes straight to the title screen."},
    {"instant_loading_recap", "Story recap appears whole when loading."},
    {"instant_text", "Text appears a page at a time."},
    {"skip_ability_scene", "Spell and special move scenes are cut."},
    {"fast_travel", "Full map: Up/Down pick a Transporter, X go."},
    {"fast_transporter", "Transporter warps play up to twice as fast."},
    {"faster_menus", "Menu fades and slides run twice as fast."},
    {"quick_equipment", "Allies: shortcuts, strongest gear first."},
    {"quick_items", "Items: select many, send to storage."},
    {"seamless_saving", "No memory card screens; faster saves."},
    {"transporter_autosave", "Stepping on a Transporter saves the game."},
    {"factory_autobuild", "Builds a Factory plan with one press."},
    {"insect_care", "Feed Insectors freely; life stays full."},
    {"dev_tools", "The developers' hidden tools, switched on."},
    {"action_gauge", "How fast the Action Gauge refills."},
    {"full_action_gauge", "The Action Gauge never runs out."},
    {"separate_gun_gauge", "Guns don't use the Action Gauge."},
    {"gun_auto_reload", "Guns reload faster, with no reload limit."},
    {"battle_hints", "Tips when your attacks are blocked."},
    {"allies_keep_distance", "Allies stop further from enemies."},
    {"bigger_bag", "A seventh bag page, from the next start."},
    {"full_bag_to_storage", "Finds go to storage when the bag is full."},
    {"keep_items", "Using an item never uses it up."},
    {"always_drop", "Enemies leave every item they can."},
    {"drop_amount", "How many items each drop gives."},
    {"encounter_rate", "How often you meet enemies."},
    {"challenge_chance", "How often battles come with a Challenge."},
    {"challenges_any_level", "Challenges even when you outlevel an area."},
    {"insects_never_escape", "Every insect at a trap is caught."},
    {"battle_experience", "How much experience battles give."},
    {"battle_money", "How much money battles give."},
    {"item_drops", "How likely enemies are to drop items."},
    {"weapon_growth", "How fast weapons grow in won battles."},
    {"shop_prices", "What shops charge you."},
};

// The pages, by what they're for.
constexpr Row kDisplay[] = {
    {"widescreen", "Widescreen", Kind::Switch, ""},
    {"sixty_fps", "60 FPS (Next Start)", Kind::Switch, ""},
    {"field_of_view", "Field of View", Kind::Number, ""},
    {"draw_distance", "Draw Dist.", Kind::Number, "%"},
    {"sides", "Borders", Kind::Number, "", kSidesNames},
    {"distance_blur", "Distance Blur", Kind::Switch, ""},
    {"minimap_size", "Minimap Size", Kind::Number, "%"},
    {"map_relief", "3D Maps", Kind::Switch, ""},
    {"compass_size", "Compass Size", Kind::Number, "%"},
};
constexpr Row kControls[] = {
    {"input_prompts", "Prompts", Kind::Number, "", kPromptNames},
    {"mouse_control", "Mouse Control", Kind::Switch, ""},
    {"mouse_speed", "Mouse Speed", Kind::Number, "%"},
    {"camera_distance", "Camera Dist.", Kind::Number, "%"},
    {"walk_mode", "[l2] Walk", Kind::Number, "", kWalkNames},
    {"smooth_turning", "Smooth Turning", Kind::Switch, ""},
    {"auto_relock", "Next Lock-On", Kind::Switch, ""},
    {"rumble", "Rumble", Kind::Switch, ""},
    {"sword_gun_chain", "Sword into Gun", Kind::Switch, ""},
};
constexpr Row kBattleFeel[] = {
    {"closer_switch", "Nearer Lock-On", Kind::Switch, ""},
    {"lock_reticle", "Lock-On Marker", Kind::Switch, ""},
    {"more_combos", "More Combos", Kind::Switch, ""},
    {"roaming", "Roaming Battles", Kind::Switch, ""},
    {"hit_stop", "Hit Impact", Kind::Switch, ""},
    {"snappy_moves", "Snappy Moves", Kind::Switch, ""},
    {"dodge_step", "Dodge", Kind::Switch, ""},
};
constexpr Row kGameplay[] = {
    {"map_stairs", "Map Stairs", Kind::Switch, ""},
    {"instant_text", "Instant Text", Kind::Switch, ""},
    {"skip_ability_scene", "Skip Spell Scenes", Kind::Switch, ""},
    {"skip_opening", "Skip the Opening", Kind::Switch, ""},
    {"instant_loading_recap", "Quick Loading Recap", Kind::Switch, ""},
    {"insect_care", "Easy Insector Care", Kind::Switch, ""},
    {"insects_never_escape", "Insects Never Escape", Kind::Switch, ""},
    {"factory_autobuild", "Factory Autobuild", Kind::Switch, ""},
    {"calm_completed", "Calm Completed Planets", Kind::Switch, ""},
};
constexpr Row kExtrasBattle[] = {
    {"action_gauge", "Action Gauge", Kind::Number, "%"},
    {"full_action_gauge", "Full Action Gauge", Kind::Switch, ""},
    {"allies_keep_distance", "Allies Keep Distance", Kind::Switch, ""},
    {"save_anywhere", "Save Anywhere", Kind::Switch, ""},
    {"encounter_rate", "Encounters", Kind::Number, "%"},
    {"challenge_chance", "Challenges", Kind::Number, "%"},
    {"battle_experience", "Experience", Kind::Number, "%"},
    {"battle_money", "Money", Kind::Number, "%"},
    {"weapon_growth", "Weapon Growth", Kind::Number, "%"},
};
constexpr Row kExtrasItems[] = {
    {"item_drops", "Item Drops", Kind::Number, "%"},
    {"shop_prices", "Shop Prices", Kind::Number, "%"},
    {"keep_items", "Items Never Run Out", Kind::Switch, ""},
    {"always_drop", "Always Drop Items", Kind::Switch, ""},
    {"drop_amount", "Items per Drop", Kind::Number, "x"},
    {"challenges_any_level", "Any-Level Challenges", Kind::Switch, ""},
    {"bigger_bag", "Bag Page 7 (Next Start)", Kind::Switch, ""},
};

struct Page
{
    const Row *rows;
    int count;
    const char *name;
};
template <size_t Count>
constexpr Page page(const Row (&rows)[Count], const char *name)
{
    return {rows, static_cast<int>(Count), name};
}
// Page 0 is the game's.
constexpr Page kPages[] = {
    {nullptr, kRows, "Game"},
    page(kDisplay, "Display"),
    page(kControls, "Controls"),
    page(kBattleFeel, "Feel"),
    page(kGameplay, "Gameplay"),
    page(kExtrasBattle, "Extras 1"),
    page(kExtrasItems, "Extras 2"),
};
constexpr int kPageCount = static_cast<int>(std::size(kPages));
// The last row's two buttons are the description's box and its text.
static_assert(std::size(kDisplay) < kRows && std::size(kControls) < kRows && std::size(kBattleFeel) < kRows && std::size(kGameplay) < kRows &&
                  std::size(kExtrasBattle) < kRows && std::size(kExtrasItems) < kRows,
              "a page shows kRows - 1 rows at most");

struct Range
{
    int minimum = 0;
    int maximum = 0;
    int step = 1;
};

PS2Runtime::RecompiledFunction g_setItem = nullptr;
PS2Runtime::RecompiledFunction g_refresh = nullptr;
PS2Runtime::RecompiledFunction g_closeState = nullptr;
PS2Runtime::RecompiledFunction g_selectState = nullptr;
PS2Runtime::RecompiledFunction g_openState = nullptr;
PS2Runtime::RecompiledFunction g_loadValue = nullptr;
PS2Runtime::RecompiledFunction g_titleToggle = nullptr;
PS2Runtime::RecompiledFunction g_titleRefreshAll = nullptr;
PS2Runtime::RecompiledFunction g_titleCursorMove = nullptr;
PS2Runtime::RecompiledFunction g_titleClose = nullptr;
PS2Runtime::RecompiledFunction g_titleTick = nullptr;
PS2Runtime::RecompiledFunction g_titleOpen = nullptr;

// The F1 menu is up: what the pages show and keep is its.
std::atomic<bool> g_enabled{false};
// When the screen last read the cursor (selectState runs each frame it is up),
// for the menu to say how its pages turn.
std::atomic<int64_t> g_selectedAt{0};
std::mutex g_valuesMutex;
std::map<std::string, int> g_values;
std::map<std::string, Range> g_ranges;
std::mutex g_changesMutex;
std::deque<Change> g_changes;

// Our strings in guest memory: a row's name each, and an empty one.
uint32_t g_text = 0u;
// Text on a button: an entry (and the -1 that ends its list) and its string,
// for each button.
uint32_t g_choiceText = 0u;
uint32_t g_choiceString = 0u;
constexpr uint32_t kChoiceStringBytes = 16u;
// The hint for turning the pages: a copy of the row names' list with it added.
uint32_t g_hintList = 0u;
uint32_t g_hintEntry = 0u;
uint32_t g_hintString = 0u;
uint32_t g_describeString = 0u;
constexpr uint32_t kDescribeBytes = 64u;
constexpr int kBoxChoice = (kRows - 1) * 2;
constexpr int kBoxTextChoice = kBoxChoice + 1;
// How far left of the row's first button the box begins.
constexpr int kBoxLeft = 172;
constexpr uint32_t kPagesHintBytes = 48u;
constexpr int kPagesHintX = 332;
constexpr int kPagesHintY = 18;
// A widget's flag that centres its texts on their x.
constexpr int16_t kCentreText = 0x1000;

// The screen's widgets and grid, as found in guest memory.
struct Screen
{
    uint32_t labels = 0u;
    uint32_t texts = 0u;
    uint32_t rowBar = 0u;
    uint32_t hand = 0u;
    uint32_t grid = 0u;
    uint32_t choices[kChoices] = {};
    uint32_t sprites[kChoices] = {};
};

// The game's page as it was, while one of ours is up (the game thread's
// alone, as is the page).
struct Saved
{
    bool valid = false;
    Screen screen;
    uint32_t strings[kRows] = {};
    uint8_t words[kChoices][kSpriteBytes] = {};
    int16_t flags[kChoices] = {};
    float colours[kChoices][4] = {};
    int16_t v[kChoices] = {};
    // Each button's sprite as the game laid it out: x, y, w, h, u, v, ...
    int16_t buttons[kChoices][8] = {};
    // Each button's own texts (none on the game's page).
    uint32_t choiceTexts[kChoices] = {};
    int16_t lastRow = 0;
};
Saved g_saved;
int g_page = 0;

template <typename T>
bool readGuest(const uint8_t *rdram, uint32_t address, T &out)
{
    address &= 0x1FFFFFFFu;
    if (address == 0u || address + sizeof(T) > PS2_RAM_SIZE)
    {
        return false;
    }
    std::memcpy(&out, rdram + address, sizeof(T));
    return true;
}

template <typename T>
void writeGuest(uint8_t *rdram, uint32_t address, const T &value)
{
    address &= 0x1FFFFFFFu;
    if (address != 0u && address + sizeof(T) <= PS2_RAM_SIZE)
    {
        std::memcpy(rdram + address, &value, sizeof(T));
    }
}

uint32_t findWidget(const uint8_t *rdram, uint32_t layout, uint16_t id)
{
    uint32_t node = 0u;
    if (!readGuest(rdram, layout, node))
    {
        return 0u;
    }
    for (int guard = 0; node != 0u && guard < 4096; ++guard)
    {
        uint32_t widget = 0u;
        uint16_t widgetId = 0u;
        if (!readGuest(rdram, node, widget) || widget == 0u || !readGuest(rdram, widget, widgetId))
        {
            return 0u;
        }
        if (widgetId == id)
        {
            return widget;
        }
        if (!readGuest(rdram, node + 8u, node))
        {
            return 0u;
        }
    }
    return 0u;
}

uint32_t findGrid(const uint8_t *rdram)
{
    uint32_t list = 0u, entry = 0u;
    if (!readGuest(rdram, g_ui->grids, list) || !readGuest(rdram, list + 4u, entry))
    {
        return 0u;
    }
    for (int guard = 0; guard < 256; ++guard, entry += 0x20u)
    {
        uint32_t node = 0u;
        uint16_t tag = 0u;
        if (!readGuest(rdram, entry, node) || node == 0u || !readGuest(rdram, node, tag))
        {
            return 0u;
        }
        if (tag == g_ui->gridTag)
        {
            return entry;
        }
    }
    return 0u;
}

bool findScreen(const uint8_t *rdram, Screen &screen)
{
    uint32_t layout = 0u;
    if (!readGuest(rdram, g_ui->layout, layout))
    {
        return false;
    }
    const uint32_t labels = findWidget(rdram, layout, g_ui->labels);
    screen.labels = labels;
    screen.rowBar = findWidget(rdram, layout, g_ui->rowBar);
    screen.hand = findWidget(rdram, layout, g_ui->hand);
    screen.grid = findGrid(rdram);
    if (!labels || !screen.rowBar || !screen.hand || !screen.grid ||
        !readGuest(rdram, labels + kWidgetTexts, screen.texts) || screen.texts == 0u)
    {
        return false;
    }
    for (int choice = 0; choice < kChoices; ++choice)
    {
        screen.choices[choice] = findWidget(rdram, layout, static_cast<uint16_t>(g_ui->firstChoice + choice));
        int16_t wordX = -1, endX = 0;
        if (!screen.choices[choice] ||
            !readGuest(rdram, screen.choices[choice] + kWidgetSprites, screen.sprites[choice]) ||
            !readGuest(rdram, screen.sprites[choice] + kSpriteBytes, wordX) ||
            !readGuest(rdram, screen.sprites[choice] + 2u * kSpriteBytes, endX) || wordX == -1 || endX != -1)
        {
            return false;
        }
    }
    return true;
}

bool sameScreen(const Screen &a, const Screen &b)
{
    return a.texts == b.texts && a.grid == b.grid && std::equal(std::begin(a.choices), std::end(a.choices), b.choices);
}

int storedValue(const char *key)
{
    std::lock_guard lock(g_valuesMutex);
    const auto found = g_values.find(key);
    return found != g_values.end() ? found->second : 0;
}

int value(const Row &row)
{
    if (std::strcmp(row.key, "free_camera") == 0)
    {
        return rg::freecamera::enabled() ? 1 : 0;
    }
    std::lock_guard lock(g_valuesMutex);
    const auto found = g_values.find(row.key);
    return found != g_values.end() ? found->second : 0;
}

void change(const Row &row, int newValue)
{
    {
        std::lock_guard lock(g_valuesMutex);
        g_values[row.key] = newValue;
    }
    if (std::strcmp(row.key, "free_camera") == 0)
    {
        // Shown from the free camera itself, so it changes now.
        rg::freecamera::setEnabled(newValue != 0);
    }
    std::lock_guard lock(g_changesMutex);
    g_changes.push_back(Change{row.key, row.kind == Kind::Number, newValue});
}

void writeString(uint8_t *rdram, uint32_t address, const char *text)
{
    char buffer[kTextBytes] = {};
    std::snprintf(buffer, sizeof(buffer), "%s", text);
    std::memcpy(rdram + (address & 0x1FFFFFFFu), buffer, sizeof(buffer));
}

int nameCount(const Row &row);

void writeLabel(uint8_t *rdram, const Screen &screen, int index, const Row &row)
{
    const uint32_t string = g_text + static_cast<uint32_t>(index) * kTextBytes;
    char text[kTextBytes];
    if (row.names && nameCount(row) == 2)
    {
        // The two names are on the buttons.
        std::snprintf(text, sizeof(text), "%s", row.label);
    }
    else if (row.names)
    {
        std::snprintf(text, sizeof(text), "%s <%s>", row.label, row.names[value(row)]);
    }
    else if (row.kind == Kind::Number)
    {
        // The buttons beside it lower and raise it, as the arrows say.
        std::snprintf(text, sizeof(text), "%s <%d%s>", row.label, value(row), row.suffix);
    }
    else
    {
        std::snprintf(text, sizeof(text), "%s", row.label);
    }
    writeString(rdram, string, text);
    writeGuest(rdram, screen.texts + static_cast<uint32_t>(index) * kTextStride + kTextString, string);
}

void shade(uint8_t *rdram, const Screen &screen, int choice, bool picked)
{
    float dim = 0.6f;
    readGuest(rdram, kDimShade, dim);
    const float level = picked ? 1.0f : dim;
    const float colour[4] = {level, level, level, 1.0f};
    std::memcpy(rdram + (screen.choices[choice] & 0x1FFFFFFFu) + kWidgetColour, colour, sizeof(colour));
    writeGuest(rdram, screen.sprites[choice] + kSpriteV, static_cast<int16_t>(picked ? 0 : kLowerHalf));
}

// A number's two buttons as one slider: the first stretched over both as its
// track, the second over it as far as the value goes.
void drawBar(uint8_t *rdram, const Screen &screen, int index, const Row &row)
{
    Range range;
    {
        std::lock_guard lock(g_valuesMutex);
        range = g_ranges[row.key];
    }
    const int16_t *first = g_saved.buttons[index * 2];
    const int16_t *second = g_saved.buttons[index * 2 + 1];
    const int width = second[0] + second[2] - first[0];
    const float fraction = range.maximum > range.minimum
                               ? std::clamp(static_cast<float>(value(row) - range.minimum) /
                                                static_cast<float>(range.maximum - range.minimum),
                                            0.0f, 1.0f)
                               : 0.0f;
    int16_t track[8], fill[8];
    std::memcpy(track, first, sizeof(track));
    std::memcpy(fill, first, sizeof(fill));
    track[2] = static_cast<int16_t>(width);
    fill[2] = static_cast<int16_t>(std::max(first[3] / 2, static_cast<int>(fraction * static_cast<float>(width))));
    writeGuest(rdram, screen.sprites[index * 2], track);
    writeGuest(rdram, screen.sprites[index * 2 + 1], fill);
    shade(rdram, screen, index * 2, false);
    shade(rdram, screen, index * 2 + 1, true);
}

void highlight(uint8_t *rdram, const Screen &screen, int index, const Row &row)
{
    if (row.kind == Kind::Number && row.names)
    {
        // Two names: the one chosen lit. More: both, as Back and Next.
        const bool two = nameCount(row) == 2;
        shade(rdram, screen, index * 2, !two || value(row) == 0);
        shade(rdram, screen, index * 2 + 1, !two || value(row) != 0);
        return;
    }
    if (row.kind == Kind::Number)
    {
        drawBar(rdram, screen, index, row);
        return;
    }
    const bool on = value(row) != 0;
    const bool off = value(row) == 0;
    shade(rdram, screen, index * 2, on);
    shade(rdram, screen, index * 2 + 1, off);
}

void setHidden(uint8_t *rdram, const Screen &screen, int choice, bool hidden)
{
    int16_t flags = 0;
    if (readGuest(rdram, screen.choices[choice] + kWidgetFlags, flags))
    {
        flags = static_cast<int16_t>(hidden ? (flags | 1) : (flags & ~1));
        writeGuest(rdram, screen.choices[choice] + kWidgetFlags, flags);
    }
}

void save(const uint8_t *rdram, const Screen &screen)
{
    g_saved = Saved{};
    g_saved.screen = screen;
    for (int index = 0; index < kRows; ++index)
    {
        readGuest(rdram, screen.texts + static_cast<uint32_t>(index) * kTextStride + kTextString,
                  g_saved.strings[index]);
    }
    for (int choice = 0; choice < kChoices; ++choice)
    {
        readGuest(rdram, screen.sprites[choice] + kSpriteBytes, g_saved.words[choice]);
        readGuest(rdram, screen.choices[choice] + kWidgetFlags, g_saved.flags[choice]);
        readGuest(rdram, screen.choices[choice] + kWidgetColour, g_saved.colours[choice]);
        readGuest(rdram, screen.sprites[choice] + kSpriteV, g_saved.v[choice]);
        readGuest(rdram, screen.sprites[choice], g_saved.buttons[choice]);
        readGuest(rdram, screen.choices[choice] + kWidgetTexts, g_saved.choiceTexts[choice]);
    }
    readGuest(rdram, screen.grid + 0xEu, g_saved.lastRow);
    g_saved.valid = true;
}

void restore(uint8_t *rdram, const Screen &screen)
{
    for (int index = 0; index < kRows; ++index)
    {
        writeGuest(rdram, screen.texts + static_cast<uint32_t>(index) * kTextStride + kTextString,
                   g_saved.strings[index]);
    }
    for (int choice = 0; choice < kChoices; ++choice)
    {
        writeGuest(rdram, screen.sprites[choice] + kSpriteBytes, g_saved.words[choice]);
        writeGuest(rdram, screen.choices[choice] + kWidgetFlags, g_saved.flags[choice]);
        writeGuest(rdram, screen.choices[choice] + kWidgetColour, g_saved.colours[choice]);
        writeGuest(rdram, screen.sprites[choice] + kSpriteV, g_saved.v[choice]);
        writeGuest(rdram, screen.sprites[choice], g_saved.buttons[choice]);
        writeGuest(rdram, screen.choices[choice] + kWidgetTexts, g_saved.choiceTexts[choice]);
    }
    writeGuest(rdram, screen.grid + 0xEu, g_saved.lastRow);
}

// The game's word for `from` (a choice of its page) on choice `to`: its
// piece of the words' picture, placed on `to`'s button as on `from`'s.
void copyWord(uint8_t *rdram, const Screen &screen, int from, int to)
{
    int16_t word[kSpriteBytes / 2];
    std::memcpy(word, g_saved.words[from], sizeof(word));
    // Both buttons as the game laid them out: a slider on the page before
    // may have stretched either.
    const int16_t *fromButton = g_saved.buttons[from];
    const int16_t *toButton = g_saved.buttons[to];
    word[0] = static_cast<int16_t>(toButton[0] + word[0] - fromButton[0]);
    word[1] = static_cast<int16_t>(toButton[1] + word[1] - fromButton[1]);
    writeGuest(rdram, screen.sprites[to] + kSpriteBytes, word);
}

// How many names a named number has (its range from 0).
int nameCount(const Row &row)
{
    std::lock_guard lock(g_valuesMutex);
    return g_ranges[row.key].maximum + 1;
}

// Text on a button, in the row name's font and colour, centred on it; or none.
void labelButton(uint8_t *rdram, const Screen &screen, int index, int choice, const char *text)
{
    int16_t flags = 0;
    readGuest(rdram, screen.choices[choice] + kWidgetFlags, flags);
    if (!text || g_choiceText == 0u)
    {
        writeGuest(rdram, screen.choices[choice] + kWidgetTexts, g_saved.choiceTexts[choice]);
        writeGuest(rdram, screen.choices[choice] + kWidgetFlags, static_cast<int16_t>(flags & ~kCentreText));
        return;
    }
    const uint32_t entry = g_choiceText + static_cast<uint32_t>(choice) * 2u * kTextStride;
    const uint32_t string = g_choiceString + static_cast<uint32_t>(choice) * kChoiceStringBytes;
    char copy[kChoiceStringBytes] = {};
    std::snprintf(copy, sizeof(copy), "%s", text);
    std::memcpy(rdram + (string & 0x1FFFFFFFu), copy, sizeof(copy));
    // The row name's entry: its y, its wrap flags and its colour.
    const uint32_t name = screen.texts + static_cast<uint32_t>(index) * kTextStride;
    int16_t nameY = 0;
    uint16_t nameFlags = 0;
    uint32_t colour = 0xFFFFFFFFu;
    readGuest(rdram, name + 2u, nameY);
    readGuest(rdram, name + 8u, nameFlags);
    readGuest(rdram, name + 0xCu, colour);
    float labelsAt[2] = {}, buttonAt[2] = {};
    readGuest(rdram, screen.labels + kWidgetPos, labelsAt);
    readGuest(rdram, screen.choices[choice] + kWidgetPos, buttonAt);
    const int16_t *button = g_saved.buttons[choice];
    uint8_t item[kTextStride] = {};
    const int16_t x = static_cast<int16_t>(button[0] + button[2] / 2);
    const int16_t y = static_cast<int16_t>(nameY + static_cast<int>(labelsAt[1] - buttonAt[1]));
    std::memcpy(item + 0, &x, 2);
    std::memcpy(item + 2, &y, 2);
    std::memcpy(item + 4, &string, 4);
    std::memcpy(item + 8, &nameFlags, 2);
    std::memcpy(item + 0xC, &colour, 4);
    std::memcpy(rdram + (entry & 0x1FFFFFFFu), item, sizeof(item));
    const int16_t end = -1;
    std::memcpy(rdram + ((entry + kTextStride) & 0x1FFFFFFFu), &end, sizeof(end));
    writeGuest(rdram, screen.choices[choice] + kWidgetTexts, entry);
    writeGuest(rdram, screen.choices[choice] + kWidgetFlags, static_cast<int16_t>(flags | kCentreText));
}

// A choice's button alone: its word in place (the screen is known by it)
// but drawn at no size, on screen or from the picture.
void clearWord(uint8_t *rdram, const Screen &screen, int choice)
{
    copyWord(rdram, screen, kOnChoice, choice);
    int16_t word[kSpriteBytes / 2];
    if (readGuest(rdram, screen.sprites[choice] + kSpriteBytes, word))
    {
        word[2] = word[3] = word[6] = word[7] = 0;
        writeGuest(rdram, screen.sprites[choice] + kSpriteBytes, word);
    }
}

void showPage(uint8_t *rdram, const Screen &screen, int page)
{
    const Page &shown = kPages[page];
    const uint32_t empty = g_text + kRows * kTextBytes;
    for (int index = 0; index < kRows; ++index)
    {
        if (index >= shown.count)
        {
            writeGuest(rdram, screen.texts + static_cast<uint32_t>(index) * kTextStride + kTextString, empty);
            setHidden(rdram, screen, index * 2, true);
            setHidden(rdram, screen, index * 2 + 1, true);
            labelButton(rdram, screen, index, index * 2, nullptr);
            labelButton(rdram, screen, index, index * 2 + 1, nullptr);
            continue;
        }
        const Row &row = shown.rows[index];
        const bool number = row.kind == Kind::Number;
        writeLabel(rdram, screen, index, row);
        if (number)
        {
            writeGuest(rdram, screen.sprites[index * 2], g_saved.buttons[index * 2]);
            writeGuest(rdram, screen.sprites[index * 2 + 1], g_saved.buttons[index * 2 + 1]);
            // No word: Low and High read as a quality setting.
            clearWord(rdram, screen, index * 2);
            clearWord(rdram, screen, index * 2 + 1);
        }
        else
        {
            // The buttons back to their own shape first: a word is placed
            // from its button, which a slider before may have stretched.
            writeGuest(rdram, screen.sprites[index * 2], g_saved.buttons[index * 2]);
            writeGuest(rdram, screen.sprites[index * 2 + 1], g_saved.buttons[index * 2 + 1]);
            copyWord(rdram, screen, kOnChoice, index * 2);
            copyWord(rdram, screen, kOnChoice + 1, index * 2 + 1);
        }
        setHidden(rdram, screen, index * 2, false);
        setHidden(rdram, screen, index * 2 + 1, false);
        const bool named = number && row.names;
        const bool two = named && nameCount(row) == 2;
        labelButton(rdram, screen, index, index * 2, two ? row.names[0] : named ? kBackWord : nullptr);
        labelButton(rdram, screen, index, index * 2 + 1, two ? row.names[1] : named ? kNextWord : nullptr);
        highlight(rdram, screen, index, row);
    }
    writeGuest(rdram, screen.grid + 0xEu, static_cast<int16_t>(shown.count - 1));
}

void placeCursor(uint8_t *rdram, const Screen &screen, int16_t column, int16_t row)
{
    int16_t grid[0x10] = {};
    std::memcpy(grid, rdram + (screen.grid & 0x1FFFFFFFu), sizeof(grid));
    writeGuest(rdram, screen.grid + 0x14u, column);
    writeGuest(rdram, screen.grid + 0x16u, row);
    writeGuest(rdram, g_ui->lastColumn, column);
    writeGuest(rdram, g_ui->lastRow, row);
    // Where MenuOptionsOpenState puts them: grid +4/+6 the first cell, +8/+A
    // a cell's size.
    const float hand[2] = {static_cast<float>(grid[2] + column * grid[4]), static_cast<float>(grid[3] + row * grid[5])};
    const float bar[2] = {0.0f, static_cast<float>(row * kRowHeight)};
    std::memcpy(rdram + (screen.hand & 0x1FFFFFFFu) + kWidgetPos, hand, sizeof(hand));
    std::memcpy(rdram + (screen.hand & 0x1FFFFFFFu) + kWidgetPosTarget, hand, sizeof(hand));
    std::memcpy(rdram + (screen.rowBar & 0x1FFFFFFFu) + kWidgetPos, bar, sizeof(bar));
    std::memcpy(rdram + (screen.rowBar & 0x1FFFFFFFu) + kWidgetPosTarget, bar, sizeof(bar));
}

// The column MenuOptionLoadValue would put the cursor in on a row: a
// switch's setting; elsewhere where it is.
int16_t settingColumn(int page, int16_t row, int16_t column)
{
    const Page &shown = kPages[page];
    if (row < 0 || row >= shown.count || shown.rows[row].kind != Kind::Switch)
    {
        return column;
    }
    return value(shown.rows[row]) != 0 ? 0 : 1;
}

void turnPage(uint8_t *rdram, int direction)
{
    Screen screen;
    if (!findScreen(rdram, screen) || g_text == 0u)
    {
        return;
    }
    if (g_page == 0)
    {
        save(rdram, screen);
    }
    else if (!g_saved.valid || !sameScreen(g_saved.screen, screen))
    {
        // Not the screen we changed: leave it to the game.
        g_page = 0;
        g_saved.valid = false;
        return;
    }
    g_page = (g_page + direction + kPageCount) % kPageCount;
    if (g_page == 0)
    {
        restore(rdram, screen);
        g_saved.valid = false;
    }
    else
    {
        showPage(rdram, screen, g_page);
    }
    int16_t column = 0, row = 0;
    readGuest(rdram, screen.grid + 0x14u, column);
    readGuest(rdram, screen.grid + 0x16u, row);
    row = std::min<int16_t>(row, static_cast<int16_t>(kPages[g_page].count - 1));
    if (g_page != 0)
    {
        column = settingColumn(g_page, row, column);
    }
    else
    {
        // On the game's page, the picked one: its button's upper half.
        int16_t v = 0;
        readGuest(rdram, screen.sprites[row * 2] + kSpriteV, v);
        column = v == 0 ? 0 : 1;
    }
    placeCursor(rdram, screen, column, row);
}

// Back to the game's page, if one of ours is up on this screen.
void backToGame(uint8_t *rdram)
{
    if (g_page != 0 && g_saved.valid)
    {
        Screen screen;
        if (findScreen(rdram, screen) && sameScreen(g_saved.screen, screen))
        {
            restore(rdram, screen);
        }
    }
    g_page = 0;
    g_saved.valid = false;
}

void returnOne(R5900Context *ctx)
{
    setReturnS32(ctx, 1);
    ctx->pc = getRegU32(ctx, 31);
}

// A slider's left and right: a step each press, and on while held.
void stepRow(uint8_t *rdram, uint32_t buttons, uint32_t fresh)
{
    using Clock = std::chrono::steady_clock;
    static Clock::time_point heldSince, lastStep;
    const uint32_t direction = buttons & (kButtonLeft | kButtonRight);
    Screen screen;
    int16_t row = 0;
    if (g_page == 0 || direction == 0u || !findScreen(rdram, screen) || !readGuest(rdram, screen.grid + 0x16u, row) ||
        row < 0 || row >= kPages[g_page].count || kPages[g_page].rows[row].kind != Kind::Number ||
        kPages[g_page].rows[row].names)
    {
        return;
    }
    const Clock::time_point now = Clock::now();
    if (fresh & direction)
    {
        heldSince = now;
    }
    else if (now - heldSince < kRepeatDelay || now - lastStep < kRepeatEvery)
    {
        return;
    }
    lastStep = now;
    const Row &shown = kPages[g_page].rows[row];
    Range range;
    {
        std::lock_guard lock(g_valuesMutex);
        range = g_ranges[shown.key];
    }
    const int next = std::clamp(value(shown) + ((direction & kButtonLeft) ? -range.step : range.step),
                                range.minimum, range.maximum);
    if (next != value(shown))
    {
        change(shown, next);
        writeLabel(rdram, screen, row, shown);
        highlight(rdram, screen, row, shown);
    }
}

// On a slider the cursor stays at its start: left and right move the value.
void keepCursorOnSlider(uint8_t *rdram)
{
    Screen screen;
    int16_t row = 0, column = 0;
    if (g_page != 0 && findScreen(rdram, screen) && readGuest(rdram, screen.grid + 0x16u, row) &&
        readGuest(rdram, screen.grid + 0x14u, column) && column != 0 && row >= 0 && row < kPages[g_page].count &&
        kPages[g_page].rows[row].kind == Kind::Number && !kPages[g_page].rows[row].names)
    {
        placeCursor(rdram, screen, 0, row);
    }
}

// What the selected setting does, in a box of the game's own just under its row: the
// last row's buttons, drawn after the others, the first stretched as a slider's track
// and the second holding the text. No page of ours uses that row.
void showDescription(uint8_t *rdram, const Screen &screen, int row)
{
    const char *line = nullptr;
    const Page &shown = kPages[g_page];
    if (g_page != 0 && g_saved.valid && shown.rows != nullptr && row >= 0 && row < shown.count)
    {
        for (const Description &description : kDescriptions)
        {
            if (std::strcmp(description.key, shown.rows[row].key) == 0)
            {
                line = description.text;
                break;
            }
        }
    }
    if (g_page == 0)
    {
        return;
    }
    setHidden(rdram, screen, kBoxChoice, line == nullptr);
    setHidden(rdram, screen, kBoxTextChoice, line == nullptr);
    if (line == nullptr)
    {
        return;
    }
    // Each description in a string of its own: the game keeps a string's laid-out letters
    // by its address, so one shared string kept the tail of a longer one shown before
    // (Camera Dist.'s "...behind you" with "...toggle" over it).
    size_t which = 0u;
    for (size_t i = 0; i < std::size(kDescriptions); ++i)
    {
        if (kDescriptions[i].text == line)
            which = i;
    }
    const uint32_t string = g_describeString + static_cast<uint32_t>(which) * kDescribeBytes;
    char text[kDescribeBytes] = {};
    std::snprintf(text, sizeof(text), "%s", line);
    std::memcpy(rdram + (string & 0x1FFFFFFFu), text, sizeof(text));
    clearWord(rdram, screen, kBoxChoice);
    clearWord(rdram, screen, kBoxTextChoice);
    const int16_t *first = g_saved.buttons[kBoxChoice];
    const int16_t *second = g_saved.buttons[kBoxTextChoice];
    int16_t box[8];
    std::memcpy(box, first, sizeof(box));
    const int boxRow = row + 1;
    // The row names are drawn over the buttons: the one under the box steps aside.
    for (int index = 0; index < shown.count; ++index)
    {
        const uint32_t string = g_text + static_cast<uint32_t>(index == boxRow ? kRows : index) * kTextBytes;
        writeGuest(rdram, screen.texts + static_cast<uint32_t>(index) * kTextStride + kTextString, string);
    }
    box[0] = static_cast<int16_t>(first[0] - kBoxLeft);
    box[1] = static_cast<int16_t>(first[1] + (boxRow - (kRows - 1)) * kRowHeight);
    box[2] = static_cast<int16_t>(second[0] + second[2] - first[0] + kBoxLeft);
    writeGuest(rdram, screen.sprites[kBoxChoice], box);
    shade(rdram, screen, kBoxChoice, false);
    int16_t none[8];
    std::memcpy(none, second, sizeof(none));
    none[2] = none[3] = none[6] = none[7] = 0;
    writeGuest(rdram, screen.sprites[kBoxTextChoice], none);
    shade(rdram, screen, kBoxTextChoice, true);
    writeGuest(rdram, screen.sprites[kBoxTextChoice], none);
    // The next row name's y, wrap flags and colour.
    const uint32_t name = screen.texts + static_cast<uint32_t>(boxRow) * kTextStride;
    int16_t nameY = 0;
    uint16_t nameFlags = 0;
    uint32_t colour = 0xFFFFFFFFu;
    readGuest(rdram, name + 2u, nameY);
    readGuest(rdram, name + 8u, nameFlags);
    readGuest(rdram, name + 0xCu, colour);
    float labelsAt[2] = {}, buttonAt[2] = {};
    readGuest(rdram, screen.labels + kWidgetPos, labelsAt);
    readGuest(rdram, screen.choices[kBoxTextChoice] + kWidgetPos, buttonAt);
    const uint32_t entry = g_choiceText + static_cast<uint32_t>(kBoxTextChoice) * 2u * kTextStride;
    uint8_t item[kTextStride] = {};
    const int16_t x = static_cast<int16_t>(box[0] + box[2] / 2);
    const int16_t y = static_cast<int16_t>(nameY + static_cast<int>(labelsAt[1] - buttonAt[1]));
    std::memcpy(item + 0, &x, 2);
    std::memcpy(item + 2, &y, 2);
    std::memcpy(item + 4, &string, 4);
    std::memcpy(item + 8, &nameFlags, 2);
    std::memcpy(item + 0xC, &colour, 4);
    std::memcpy(rdram + (entry & 0x1FFFFFFFu), item, sizeof(item));
    const int16_t end = -1;
    std::memcpy(rdram + ((entry + kTextStride) & 0x1FFFFFFFu), &end, sizeof(end));
    writeGuest(rdram, screen.choices[kBoxTextChoice] + kWidgetTexts, entry);
    int16_t flags = 0;
    readGuest(rdram, screen.choices[kBoxTextChoice] + kWidgetFlags, flags);
    writeGuest(rdram, screen.choices[kBoxTextChoice] + kWidgetFlags, static_cast<int16_t>(flags | kCentreText));
}

// "L1 R1: More settings" at the top of the screen, whichever screen this is: an
// entry added to the row names' list, in a copy of that list. The screen slides
// in, so the entry is placed again each frame.
void showPagesHint(uint8_t *rdram)
{
    Screen screen;
    if (!g_enabled.load(std::memory_order_relaxed) || g_hintList == 0u || g_hintString == 0u ||
        g_describeString == 0u ||
        !findScreen(rdram, screen))
    {
        return;
    }
    if (screen.texts != g_hintList)
    {
        int count = 0;
        for (; count <= kRows; ++count)
        {
            int16_t x = -1;
            if (!readGuest(rdram, screen.texts + static_cast<uint32_t>(count) * kTextStride, x) || x == -1)
            {
                break;
            }
        }
        if (count == 0 || count > kRows)
        {
            return;
        }
        std::memcpy(rdram + (g_hintList & 0x1FFFFFFFu), rdram + (screen.texts & 0x1FFFFFFFu),
                    static_cast<size_t>(count) * kTextStride);
        std::memcpy(rdram + ((g_hintList + static_cast<uint32_t>(count) * kTextStride) & 0x1FFFFFFFu),
                    rdram + (screen.texts & 0x1FFFFFFFu), kTextStride);
        writeGuest(rdram, g_hintList + static_cast<uint32_t>(count) * kTextStride + kTextString, g_hintString);
        const int16_t end = -1;
        writeGuest(rdram, g_hintList + static_cast<uint32_t>(count + 1) * kTextStride, end);
        g_hintEntry = g_hintList + static_cast<uint32_t>(count) * kTextStride;
        writeGuest(rdram, screen.labels + kWidgetTexts, g_hintList);
        if (g_saved.valid && g_saved.screen.texts == screen.texts)
        {
            g_saved.screen.texts = g_hintList;
        }
    }
    // Where the row names' widget is on the screen, through its parents.
    uint32_t layout = 0u;
    readGuest(rdram, g_ui->layout, layout);
    float atX = 0.0f, atY = 0.0f;
    uint32_t widget = screen.labels;
    for (int guard = 0; widget != 0u && guard < 16; ++guard)
    {
        float position[2] = {};
        uint16_t parent = 0u;
        readGuest(rdram, widget + kWidgetPos, position);
        readGuest(rdram, widget + 2u, parent);
        atX += position[0];
        atY += position[1];
        widget = parent != 0u ? findWidget(rdram, layout, parent) : 0u;
    }
    const int16_t x = static_cast<int16_t>(kPagesHintX - static_cast<int>(atX));
    const int16_t y = static_cast<int16_t>(kPagesHintY - static_cast<int>(atY));
    writeGuest(rdram, g_hintEntry, x);
    writeGuest(rdram, g_hintEntry + 2u, y);
    // Which page this is, between the buttons that turn them.
    char words[kPagesHintBytes] = {};
    std::snprintf(words, sizeof(words), "[l1] %s %d/%d [r1]", kPages[g_page].name, g_page + 1, kPageCount);
    std::memcpy(rdram + (g_hintString & 0x1FFFFFFFu), words, sizeof(words));
    int16_t row = 0;
    readGuest(rdram, screen.grid + 0x16u, row);
    showDescription(rdram, screen, row);
}

// What each screen does each frame before reading its cursor.
void readPad(uint8_t *rdram)
{
    g_selectedAt.store(std::chrono::steady_clock::now().time_since_epoch().count(), std::memory_order_relaxed);
    uint32_t buttons = 0u, locked = 0u;
    readGuest(rdram, kPad1 + kPadButtons, buttons);
    readGuest(rdram, kPad1 + kPadLock, locked);
    // Pressed since our last look, not the pad's last frame: at 60 fps the
    // screen steps twice on one read, and a press would turn two pages.
    static uint32_t last = 0u;
    const uint32_t fresh = buttons & ~last;
    last = buttons;
    // Without the F1 menu the screen stays the game's: nothing would read
    // the options' values in, or take a change out.
    const uint32_t pressed = locked != 0u || !g_enabled.load(std::memory_order_relaxed) ? 0u : fresh;
    if (pressed & kButtonR1)
    {
        turnPage(rdram, 1);
    }
    else if (pressed & kButtonL1)
    {
        turnPage(rdram, -1);
    }
    else if (locked == 0u && g_enabled.load(std::memory_order_relaxed))
    {
        stepRow(rdram, buttons, fresh);
    }
    showPagesHint(rdram);
}

void selectState(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_ui = &kMenuUi;
    readPad(rdram);
    g_selectState(rdram, ctx, runtime);
    keepCursorOnSlider(rdram);
}

// Cross on a page of ours; a0 the column, a1 the row.
void setItemOnPage(uint8_t *rdram, R5900Context *ctx)
{
    const int column = static_cast<int>(getRegU32(ctx, 4));
    const int index = static_cast<int>(getRegU32(ctx, 5));
    const Page &shown = kPages[g_page];
    Screen screen;
    if (index >= 0 && index < shown.count && findScreen(rdram, screen))
    {
        const Row &row = shown.rows[index];
        if (row.kind == Kind::Switch)
        {
            change(row, column == 0 ? 1 : 0);
        }
        else if (row.names && nameCount(row) == 2)
        {
            // Two names: Cross picks the one under the cursor.
            change(row, column == 0 ? 0 : 1);
        }
        else if (row.names)
        {
            // More: Back and Next, round and round, so that every name can be reached.
            const int names = nameCount(row);
            change(row, (value(row) + (column == 0 ? names - 1 : 1)) % names);
            writeLabel(rdram, screen, index, row);
        }
        // A slider moves with left and right (stepRow), not Cross.
        highlight(rdram, screen, index, row);
    }
    returnOne(ctx);
}

void setItem(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_ui = &kMenuUi;
    if (g_page == 0)
    {
        g_setItem(rdram, ctx, runtime);
        return;
    }
    setItemOnPage(rdram, ctx);
}

void loadValue(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_page == 0)
    {
        g_loadValue(rdram, ctx, runtime);
        return;
    }
    // Its argument is the grid entry's +4: +0x10 the column, +0x12 the row.
    const uint32_t cursor = getRegU32(ctx, 4);
    int16_t column = 0, row = 0;
    if (readGuest(rdram, cursor + 0x10u, column) && readGuest(rdram, cursor + 0x12u, row))
    {
        writeGuest(rdram, cursor + 0x10u, settingColumn(g_page, row, column));
    }
    returnOne(ctx);
}

void refreshOnPage(uint8_t *rdram, R5900Context *ctx)
{
    Screen screen;
    if (findScreen(rdram, screen))
    {
        const Page &shown = kPages[g_page];
        for (int index = 0; index < shown.count; ++index)
        {
            highlight(rdram, screen, index, shown.rows[index]);
        }
    }
    returnOne(ctx);
}

void refresh(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_ui = &kMenuUi;
    if (g_page == 0)
    {
        g_refresh(rdram, ctx, runtime);
        return;
    }
    refreshOnPage(rdram, ctx);
}

void openState(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_ui = &kMenuUi;
    if (getRegU32(ctx, 5) != 0u)
    {
        backToGame(rdram);
    }
    g_openState(rdram, ctx, runtime);
}

void closeState(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_ui = &kMenuUi;
    backToGame(rdram);
    g_closeState(rdram, ctx, runtime);
}

// The title screen's Options, the same again.
void titleTick(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_ui = &kTitleUi;
    readPad(rdram);
    g_titleTick(rdram, ctx, runtime);
    keepCursorOnSlider(rdram);
}

void titleToggle(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_ui = &kTitleUi;
    if (g_page == 0)
    {
        g_titleToggle(rdram, ctx, runtime);
        return;
    }
    setItemOnPage(rdram, ctx);
}

void titleRefreshAll(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_ui = &kTitleUi;
    if (g_page == 0)
    {
        g_titleRefreshAll(rdram, ctx, runtime);
        return;
    }
    refreshOnPage(rdram, ctx);
}

// The game's callback, on a new row, takes the column from the game's setting
// and moves the row's bar; on a page of ours, from the page's. a0 the grid
// entry's +4: +0x10 the column, +0x12 the row.
void titleCursorMove(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_ui = &kTitleUi;
    if (g_page == 0)
    {
        g_titleCursorMove(rdram, ctx, runtime);
        return;
    }
    const uint32_t cursor = getRegU32(ctx, 4);
    int16_t column = 0, row = 0, lastRow = 0;
    Screen screen;
    if (readGuest(rdram, cursor + 0x10u, column) && readGuest(rdram, cursor + 0x12u, row) &&
        readGuest(rdram, g_ui->lastRow, lastRow) && findScreen(rdram, screen))
    {
        if (row != lastRow)
        {
            column = settingColumn(g_page, row, column);
            writeGuest(rdram, cursor + 0x10u, column);
            const float bar[2] = {0.0f, static_cast<float>(row * kRowHeight)};
            writeGuest(rdram, screen.rowBar + kWidgetPos, bar);
            writeGuest(rdram, screen.rowBar + kWidgetPosTarget, bar);
        }
        writeGuest(rdram, g_ui->lastColumn, column);
        writeGuest(rdram, g_ui->lastRow, row);
    }
    returnOne(ctx);
}

void titleOpen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_ui = &kTitleUi;
    if (getRegU32(ctx, 5) != 0u)
    {
        backToGame(rdram);
    }
    g_titleOpen(rdram, ctx, runtime);
}

void titleClose(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_ui = &kTitleUi;
    backToGame(rdram);
    g_titleClose(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_hintList = runtime.guestCalloc(kRows + 3, kTextStride);
    g_describeString = runtime.guestCalloc(std::size(kDescriptions), kDescribeBytes);
    g_hintString = runtime.guestCalloc(1, kPagesHintBytes);
    g_text = runtime.guestCalloc(kRows + 1, kTextBytes);
    g_choiceText = runtime.guestCalloc(kChoices * 2, kTextStride);
    g_choiceString = runtime.guestCalloc(kChoices, kChoiceStringBytes);
    const bool complete =
        g_text != 0u && rg::timing::hookFunction(runtime, kOptionsSetItem, &setItem, g_setItem) &&
        rg::timing::hookFunction(runtime, kOptionsRefresh, &refresh, g_refresh) &&
        rg::timing::hookFunction(runtime, kOptionsCloseState, &closeState, g_closeState) &&
        rg::timing::hookFunction(runtime, kOptionsSelectState, &selectState, g_selectState) &&
        rg::timing::hookFunction(runtime, kOptionsOpenState, &openState, g_openState) &&
        rg::timing::hookFunction(runtime, kOptionLoadValue, &loadValue, g_loadValue);
    if (!complete)
    {
        std::fprintf(stderr, "[rg] settings pages: some hooks are missing, see above\n");
    }
    const bool title = g_text != 0u && rg::overlay::hookFunction("title", kTitleToggle, &titleToggle, g_titleToggle) &&
                       rg::overlay::hookFunction("title", kTitleRefreshAll, &titleRefreshAll, g_titleRefreshAll) &&
                       rg::overlay::hookFunction("title", kTitleCursorMove, &titleCursorMove, g_titleCursorMove) &&
                       rg::overlay::hookFunction("title", kTitleClose, &titleClose, g_titleClose) &&
                       rg::overlay::hookFunction("title", kTitleTick, &titleTick, g_titleTick) &&
                       rg::overlay::hookFunction("title", kTitleOpen, &titleOpen, g_titleOpen);
    if (!title)
    {
        std::fprintf(stderr, "[rg] settings pages: the title screen's Options may not turn\n");
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

void noteOption(const std::string &key, bool on)
{
    std::lock_guard lock(g_valuesMutex);
    g_values[key] = on ? 1 : 0;
}

void noteNumber(const std::string &key, int value)
{
    std::lock_guard lock(g_valuesMutex);
    g_values[key] = value;
}

void setRange(const std::string &key, int minimum, int maximum, int step, int defaultValue)
{
    std::lock_guard lock(g_valuesMutex);
    g_ranges[key] = Range{minimum, maximum, std::max(step, 1)};
    g_values.emplace(key, defaultValue);
}

bool takeChange(Change &change)
{
    std::lock_guard lock(g_changesMutex);
    if (g_changes.empty())
    {
        return false;
    }
    change = std::move(g_changes.front());
    g_changes.pop_front();
    return true;
}

void requestChange(const std::string &key, bool on)
{
    noteOption(key, on);
    std::lock_guard lock(g_changesMutex);
    g_changes.push_back(Change{key, false, on ? 1 : 0});
}

bool screenUp()
{
    const auto at = std::chrono::steady_clock::duration(g_selectedAt.load(std::memory_order_relaxed));
    return g_enabled.load(std::memory_order_relaxed) &&
           std::chrono::steady_clock::now().time_since_epoch() - at < std::chrono::milliseconds(250);
}

} // namespace rg::settingspages
