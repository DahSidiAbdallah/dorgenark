#pragma once

#include <string>

// The one list of settings, for both places that show them: the launcher (F1, the
// overlay's ui_game_menu.cpp) and the game's own System > Settings
// (settings_pages.cpp). A row added here shows in both, in the same order, under the same
// name and line of help; there is nowhere else to add one.
//
// What a key switches is the game's own option of that key (graphics.cpp's gameOptions,
// where its default and range are) or one the overlay keeps itself
// (Overlay::ownSetting: the window, the picture, the sound, the sticks).
namespace rg::settingslist
{

enum class Kind
{
    Switch,
    Number,
    // Opens a page only the launcher has room for (the bindings, the bestiary): not in the
    // game's Settings.
    Open,
};

struct Row
{
    const char *key;
    const char *label;
    Kind kind;
    // After a number's value.
    const char *suffix;
    // The line under the selected row: the game's box holds about 43 letters. [l2], (A) and
    // the like are the game's buttons in its text.
    const char *hint;
    // A number that names a choice: its value's name, from 0.
    const char *const *names = nullptr;
    int nameCount = 0;
    // Changed, it waits for the next start.
    bool restart = false;
    // Not proven yet on every place and graphics card: shown with kExperimental after its name in
    // the launcher; the game's own Settings has room for a star there and says it before the hint.
    bool experimental = false;
};
inline constexpr const char kExperimental[] = " (Experimental)";
inline constexpr const char kExperimentalStar[] = "*";
inline constexpr const char kExperimentalHint[] = "Experimental: ";

struct Page
{
    const char *name;
    const Row *rows;
    // All of them, and those the game's own Settings shows (the Open rows come last).
    int count;
    int shared;
};

const Page *pages(int &count);

// A switch only this run knows of (one for each texture pack found), at the end of the page
// of that name. Before the first pages().
void addSwitch(const char *page, const std::string &key, const std::string &label, const std::string &hint);

} // namespace rg::settingslist
