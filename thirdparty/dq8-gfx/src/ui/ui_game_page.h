// The pages the game's main menu opens over itself, Insectron's and Toady's (Rogue Galaxy:
// added). The game side fills one in and takes the buttons; the overlay only draws it
// (ui_game_page.cpp), in the launcher's frame.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace dq8::ui {

enum class Tone : unsigned char { Plain, Dim, Good, Gold, Bad };

struct GamePageLine {
    std::string text; // the game's buttons in it as (X), [l1]
    Tone tone = Tone::Plain;
    float meter = -1.0f; // 0 to 1: a bar at the line's end
};
// An item with its picture: a row of the list, or one of the weapons of a fusion.
struct GamePageItem {
    int icon = -1; // -1 a question mark, -2 no picture, -3 the beetle of Insectron's row
    bool shadow = false; // only its shape
    std::string name;
    std::string note;
    Tone tone = Tone::Plain; // the note's
    float meter = -1.0f;
    std::string model = {}; // a creature's, drawn instead of an item's picture (bestiaryMonsterIcon)
};
struct GamePage {
    std::string title;
    int picture = 0; // 0 Insectron's, 1 Toady's
    std::vector<std::string> tabs;
    int tab = 0;
    std::vector<GamePageItem> rows;
    int row = 0;
    std::vector<GamePageLine> empty; // in the list's place while it has no rows
    // What the selected row is, beside the list.
    std::string heading;
    std::vector<GamePageItem> parts; // two and what they make, or one
    std::vector<GamePageLine> lines;
    bool closing = false; // on its way out: it slides away
    bool covering = false; // it stays over the way to another screen, the buttons' column too
    // A question over it all.
    std::string ask;
    std::vector<std::string> answers;
    int answer = 0;
    std::string said; // what just happened
    Tone saidTone = Tone::Good;
};

// What of a page the mouse is on.
enum class GamePagePart : unsigned char { None, Tab, Row, Answer };

} // namespace dq8::ui
