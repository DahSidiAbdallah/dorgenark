#pragma once

#include <cstdio>
#include <string>

// Which save a game belongs to, told from what the save manager does, so that what is kept
// beside the memory card for the maps (map-marks) goes with its save. Pure: the hooks are
// pc_saves.cpp's, the files square_minimap.cpp's; tests/test_save_marks.cpp.
namespace rg::savemarks::logic
{

constexpr int kModeWrite = 4; // SaveMgrSetMode's: a file written
constexpr int kModeLoad = 5;  // and read (TitleLoadConfirmCb)

enum class Event
{
    None,
    Saved,
    Loaded,
};

// The manager is given a mode, and its result is asked for once that mode is done (0: well).
class SaveWatch
{
public:
    void modeSet(int mode, int folder)
    {
        m_mode = mode == kModeWrite || mode == kModeLoad ? mode : -1;
        m_folder = folder;
    }

    // The result asked for: what it tells, once for each mode set.
    Event result(int status, int &folder)
    {
        const int mode = m_mode;
        m_mode = -1;
        if (mode < 0 || status != 0)
            return Event::None;
        folder = m_folder;
        return mode == kModeWrite ? Event::Saved : Event::Loaded;
    }

private:
    int m_mode = -1;
    int m_folder = -1;
};

// A game's loading screen came up: a new game, unless a save was loaded for it.
class SessionWatch
{
public:
    void loaded()
    {
        m_loaded = true;
    }

    // `sessions`: how many have come up so far. True when a new game has begun.
    bool newGame(unsigned sessions)
    {
        if (sessions == m_seen)
            return false;
        m_seen = sessions;
        const bool fromSave = m_loaded;
        m_loaded = false;
        return !fromSave;
    }

private:
    unsigned m_seen = 0u;
    bool m_loaded = false;
};

// The marks' file of the save in this folder of the card (0 to 49: its name's number).
inline std::string marksName(int folder)
{
    char name[32];
    std::snprintf(name, sizeof(name), "map-marks-%02d.txt", folder);
    return name;
}

} // namespace rg::savemarks::logic
