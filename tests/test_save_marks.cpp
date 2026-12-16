// The maps' marks kept with their own save (src/save_marks_logic.h), and a target the player
// chose kept (src/lock_on_logic.h).
#include "check.h"
#include "lock_on_logic.h"
#include "save_marks_logic.h"

namespace saves = rg::savemarks::logic;
namespace lock = rg::lockon::logic;

TEST(save_marks_saved_and_loaded_told_once)
{
    saves::SaveWatch watch;
    int folder = -1;
    CHECK(watch.result(0, folder) == saves::Event::None);
    watch.modeSet(saves::kModeWrite, 49);
    CHECK(watch.result(0, folder) == saves::Event::Saved);
    CHECK_EQ(folder, 49);
    CHECK(watch.result(0, folder) == saves::Event::None);
    watch.modeSet(saves::kModeLoad, 0);
    CHECK(watch.result(0, folder) == saves::Event::Loaded);
    CHECK_EQ(folder, 0);
}

TEST(save_marks_failed_or_other_modes_tell_nothing)
{
    saves::SaveWatch watch;
    int folder = -1;
    watch.modeSet(saves::kModeWrite, 3);
    CHECK(watch.result(6, folder) == saves::Event::None);
    CHECK(watch.result(0, folder) == saves::Event::None);
    // A folder made (2) or the card looked through (3) before the write.
    watch.modeSet(2, 3);
    CHECK(watch.result(0, folder) == saves::Event::None);
    watch.modeSet(saves::kModeWrite, 3);
    watch.modeSet(3, 3);
    CHECK(watch.result(0, folder) == saves::Event::None);
    CHECK_EQ(folder, -1);
}

TEST(save_marks_new_game_only_without_a_load)
{
    saves::SessionWatch watch;
    CHECK(!watch.newGame(0u));
    watch.loaded();
    CHECK(!watch.newGame(1u)); // the loaded save's own loading screen
    CHECK(!watch.newGame(1u));
    CHECK(watch.newGame(2u)); // back to the title, New Game
    CHECK(!watch.newGame(2u));
}

TEST(save_marks_file_names)
{
    CHECK_EQ(saves::marksName(0), std::string("map-marks-00.txt"));
    CHECK_EQ(saves::marksName(49), std::string("map-marks-49.txt"));
}

TEST(lock_on_chosen_target_is_kept)
{
    lock::Chosen chosen;
    // Locked with the button: the game's pick, a nearer enemy may take over.
    CHECK(chosen.mayMove(7));
    // The player went to another: it stays.
    chosen.picked(9);
    CHECK(!chosen.mayMove(9));
    CHECK(!chosen.mayMove(9));
    // It fell, and the lock moved on by itself.
    CHECK(chosen.mayMove(7));
    // The same enemy locked again later is no longer a choice.
    CHECK(chosen.mayMove(9));
}

TEST(lock_on_choice_ends_with_the_lock)
{
    lock::Chosen chosen;
    chosen.picked(9);
    CHECK(!chosen.mayMove(9));
    CHECK(!chosen.mayMove(-1)); // no lock: nothing to move
    CHECK(chosen.mayMove(9));
    // Nothing to go to: no lock, no choice.
    chosen.picked(-1);
    CHECK(chosen.mayMove(9));
}
