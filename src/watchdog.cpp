#include "watchdog.h"
#include "gfx/backends/sdlgpu/sdlgpu_backend.h"
#include "gfx/present_stages.h"
#include "stutter_watch.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "loading_screen.h"
#include "overlay/overlay_manager.h"
#include "ps2_runtime.h"
#include "revelation_storage.h"
#include "runtime/ee_scheduler.h"
#include "scene_timing.h"
#include "watchdog_logic.h"

namespace rg::watchdog
{
namespace
{

using Clock = std::chrono::steady_clock;

constexpr char kReport[] = "build/watchdog-report.txt";
constexpr char kPreviousReport[] = "build/watchdog-report.prev.txt";
constexpr char kLog[] = "build/last-run.log";
constexpr char kPreviousLog[] = "build/last-run.prev.log";
// Stutters and log messages told in full; past these, only counted.
constexpr int kMostStutters = 15;
constexpr int kMostLogKinds = 40;
// Frame-rate dips and F5 marks told in full; past these, only counted. The performance
// section at the end lists up to kMostPerfLines of them, one line each.
constexpr int kMostDips = 12;
constexpr int kMostGlitches = 30;
constexpr size_t kMostPerfLines = 40u;
// A log line longer than this is cut in the report.
constexpr size_t kLongestLine = 240u;
// A piece of the log with no newline in it for this long is dropped.
constexpr size_t kLongestPending = 64u * 1024u;

std::atomic<bool> g_enabled{true};
PS2Runtime *g_runtime = nullptr;
const Clock::time_point g_start = Clock::now();

double secondsSinceStart()
{
    return std::chrono::duration<double>(Clock::now() - g_start).count();
}

// ---- Shared with the writer thread (g_mutex) ----

struct Counts
{
    int items = 0, money = 0, borrows = 0, mapMarks = 0, stutters = 0, logKinds = 0, logLines = 0;
    double worstStutter = 0.0;
    std::string worstStutterWhere;
    int dips = 0, glitches = 0, flickers = 0;
    double dipSeconds = 0.0;
    double slowestDip = 0.0; // the longest average frame of a dip, in ms
    std::string slowestDipText;
    std::vector<std::string> perfLines; // the performance section's lines
};

// A glitch mark (F5) waiting for the game's thread: the clock time, and a screenshot or not.
struct GlitchMark
{
    std::string clock;
    bool screenshot = false;
};

std::mutex g_mutex;
std::condition_variable g_wake;
std::vector<std::string> g_queue;
Counts g_counts;
bool g_stop = false;
// Never destroyed: a run that ends without shutdown() (an exception) must not end in
// std::terminate from a thread still joinable.
std::thread *g_writer = nullptr;
std::once_flag g_started;
std::atomic<bool> g_running{false};
// Set by the writer thread when it saw the window paused (pause_background, the menu):
// the next frame's time is the pause's, not a stutter.
std::atomic<bool> g_pausedSeen{false};
// When an ability last ran and a voice line last played (seconds since the start).
std::atomic<double> g_abilityAt{-100.0};
std::atomic<double> g_voiceAt{-100.0};
// F5 presses waiting for the next frame (g_mutex).
std::vector<GlitchMark> g_glitchMarks;
std::atomic<bool> g_glitchWaiting{false};
// Flicker found in the pictures, waiting for the game's thread to add the place (g_mutex).
std::vector<std::pair<std::string, std::string>> g_flickers;
std::atomic<bool> g_flickerWaiting{false};

// ---- The writer thread's own ----

// The game's log, opened once and kept: opened anew at each look, every two
// seconds, an antivirus may read the whole of it each time (issue 53: a stop of
// 40 ms about every two seconds on a player's PC, cause not proven).
std::ifstream g_log;
uint64_t g_logOffset = 0u;
std::string g_logPending;
std::map<std::string, int> g_logShapes;

void append(const std::string &text)
{
    if (FILE *file = std::fopen(kReport, "ab"))
    {
        std::fwrite(text.data(), 1u, text.size(), file);
        std::fclose(file);
    }
}

// New lines of the game's log that say something failed, each kind told once.
void scanLog()
{
    std::ifstream &file = g_log;
    if (!file.is_open())
    {
        file.open(kLog, std::ios::binary);
    }
    file.clear(); // the last look ended at the end of the file
    if (!file.is_open())
    {
        return;
    }
    file.seekg(0, std::ios::end);
    const auto size = static_cast<uint64_t>(file.tellg());
    if (size < g_logOffset)
    {
        g_logOffset = 0u; // a new log
        g_logPending.clear();
    }
    if (size == g_logOffset)
    {
        return;
    }
    file.seekg(static_cast<std::streamoff>(g_logOffset));
    std::string piece(static_cast<size_t>(size - g_logOffset), '\0');
    file.read(piece.data(), static_cast<std::streamsize>(piece.size()));
    piece.resize(static_cast<size_t>(file.gcount()));
    g_logOffset += piece.size();
    g_logPending += piece;

    std::string text;
    int kinds = 0, lines = 0;
    for (const std::string &line : logic::takeLines(g_logPending))
    {
        if (!logic::problemLine(line))
        {
            continue;
        }
        ++lines;
        const std::string shape = logic::lineShape(line);
        if (++g_logShapes[shape] > 1)
        {
            continue;
        }
        ++kinds;
        if (static_cast<int>(g_logShapes.size()) <= kMostLogKinds)
        {
            const std::string shown = line.size() > kLongestLine ? line.substr(0u, kLongestLine) + "..." : line;
            text += logic::entry(secondsSinceStart(), "LOG: the game wrote that something went wrong",
                                 "the game's log (build\\last-run.log) has no failure messages", shown, "");
        }
    }
    if (g_logPending.size() > kLongestPending)
    {
        g_logPending.clear();
    }
    if (!text.empty())
    {
        append(text);
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    g_counts.logKinds += kinds;
    g_counts.logLines += lines;
}

void flushQueue()
{
    std::vector<std::string> taken;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        taken.swap(g_queue);
    }
    std::string text;
    for (const std::string &entry : taken)
    {
        text += entry;
    }
    if (!text.empty())
    {
        append(text);
    }
}

void writerLoop()
{
    int ticks = 0;
    std::unique_lock<std::mutex> lock(g_mutex);
    while (!g_stop)
    {
        g_wake.wait_for(lock, std::chrono::milliseconds(100));
        if (g_runtime && g_runtime->eeScheduler().hostPaused())
        {
            g_pausedSeen.store(true, std::memory_order_relaxed);
        }
        if (++ticks % 20 != 0 || g_stop)
        {
            continue;
        }
        lock.unlock();
        const dq8::gfx::stages::JobScope job(dq8::gfx::stages::Job::LogCheck);
        flushQueue();
        scanLog();
        lock.lock();
    }
}

// The last lines of the run before when it ended with a crash ([crash] lines).
std::string crashBefore()
{
    std::ifstream file(kPreviousLog, std::ios::binary);
    if (!file)
    {
        return {};
    }
    std::string all((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    all += '\n';
    std::string out;
    int shown = 0;
    for (const std::string &line : logic::takeLines(all))
    {
        if (line.rfind("[crash]", 0u) == 0u && shown < 8)
        {
            out += "  " + line.substr(0u, kLongestLine) + "\n";
            ++shown;
        }
    }
    return out;
}

void start()
{
    std::error_code error;
    std::filesystem::create_directories("build", error);
    if (std::filesystem::exists(kReport, error))
    {
        std::filesystem::copy_file(kReport, kPreviousReport, std::filesystem::copy_options::overwrite_existing,
                                   error);
    }
    char started[32] = "?";
    const std::time_t now = std::time(nullptr);
    if (const std::tm *local = std::localtime(&now))
    {
        std::strftime(started, sizeof(started), "%Y-%m-%d %H:%M", local);
    }
    std::string header = "Dorgenark watchdog report\n";
    header += std::string("Started ") + started + ", Dorgenark " RG_APP_VERSION "\n\n";
    header += "While you play, this checks the bag and the storage, your Zehn, items Revelation Flow\n"
              "borrows from the storage, people shown twice on the corner map, stutters, frame-rate dips\n"
              "(PERFORMANCE) and the game's log. Each entry says what was checked, what was wrong and\n"
              "where you were. Times are minutes:seconds since the game started.\n"
              "Saw a graphics glitch? Press F5: it writes a GLITCH MARK here with the time, the place and\n"
              "what was on screen, and saves a screenshot like F12 does.\n"
              "It only reads the game: it changes nothing. Attach this file when you report a bug.\n\n";
    if (const std::string crash = crashBefore(); !crash.empty())
    {
        header += "The game crashed the time before. The crash report's first lines:\n" + crash + "\n";
    }
    if (!std::filesystem::exists(kLog, error))
    {
        header += "The game's log (build\\last-run.log) was not found, so its errors are not checked:\n"
                  "start the game with Dorgenark.exe or the desktop shortcut for that.\n\n";
    }
    if (FILE *file = std::fopen(kReport, "wb"))
    {
        std::fwrite(header.data(), 1u, header.size(), file);
        std::fclose(file);
    }
    else
    {
        std::fprintf(stderr, "[watch] cannot write %s; the watchdog is off\n", kReport);
        g_enabled.store(false, std::memory_order_relaxed);
        return;
    }
    std::fprintf(stderr, "[watch] on: problems go to %s\n", kReport);
    g_running.store(true);
    g_writer = new std::thread(writerLoop);
}

// ---- The game's thread ----

void tell(const std::string &title, const std::string &checked, const std::string &wrong,
          const std::string &where)
{
    std::fprintf(stderr, "[watch] %s: %s\n", title.c_str(), wrong.c_str());
    const std::string text = logic::entry(secondsSinceStart(), title, checked, wrong, where);
    std::lock_guard<std::mutex> lock(g_mutex);
    g_queue.push_back(text);
}

struct Was
{
    logic::Place place;
    double left = 0.0;
};

struct Game
{
    bool haveFlip = false;
    Clock::time_point lastFlip{};
    uint64_t frame = 0u;
    logic::Place place;
    std::deque<Was> before;
    std::array<logic::Place, 64> frames{};
    uint32_t overlayLoads = 0u;
    double nextCheck = 0.0;
    logic::Confirm items{3, 3.0};
    logic::Confirm money{3, 3.0};
    logic::Confirm borrow{3, 3.0};
    logic::Confirm mapMarks{3, 3.0};
    logic::StutterDetector stutters;
    logic::DipDetector dips;
    std::string dipWhere; // where the party was when the dip now going on began
    int scene = -1;       // what was on screen at the last frame
    // The corner map's people: the pass being drawn, the last one done and when.
    std::vector<logic::MapPerson> mapPass;
    std::vector<logic::MapPerson> mapDone;
    double mapDoneAt = -1.0;
};
Game g_game;

std::string whereText(const logic::Place &at, double now)
{
    std::string text = logic::placeText(at);
    if (!g_game.before.empty())
    {
        const Was &last = g_game.before.back();
        const long ago = static_cast<long>(now - last.left + 0.5);
        text += "; before that " + logic::placeText(last.place) + ", until " + std::to_string(ago) + " s earlier";
    }
    return text;
}

void checkItems(const uint8_t *rdram, double now)
{
    const std::vector<logic::ItemProblem> problems = logic::scanItems(rdram);
    std::vector<std::string> keys;
    std::map<std::string, logic::ItemProblem> byKey;
    for (const logic::ItemProblem &problem : problems)
    {
        keys.push_back(problem.key());
        byKey.emplace(problem.key(), problem);
    }
    for (const std::string &key : g_game.items.update(now, keys))
    {
        const logic::ItemProblem &problem = byKey.at(key);
        const std::string at = logic::placeText(problem.inBag, problem.place);
        if (problem.kind == logic::ItemProblem::Kind::SharedPlace)
        {
            tell("ITEMS: two items in one square", "each square of the bag and the storage holds one item",
                 at + " holds both " + logic::itemName(rdram, problem.item) + " and " +
                     logic::itemName(rdram, problem.other),
                 whereText(g_game.place, now));
        }
        else
        {
            tell("ITEMS: a count out of range", "items that stack hold from 1 up to their limit in the bag",
                 logic::itemName(rdram, problem.item) + " at " + at + " holds " + std::to_string(problem.count) +
                     " (the most is " + std::to_string(problem.limit) + ")",
                 whereText(g_game.place, now));
        }
        std::lock_guard<std::mutex> lock(g_mutex);
        ++g_counts.items;
    }
}

void checkMoney(const uint8_t *rdram, double now)
{
    int64_t money = 0, limit = 0;
    std::vector<std::string> keys;
    if (logic::moneyOutOfRange(rdram, money, limit))
    {
        keys.push_back("money");
    }
    if (!g_game.money.update(now, keys).empty())
    {
        tell("ZEHN: out of range", "the party's Zehn stays from 0 up to the game's limit",
             "the party has " + std::to_string(money) + " Zehn (the limit is " + std::to_string(limit) + ")",
             whereText(g_game.place, now));
        std::lock_guard<std::mutex> lock(g_mutex);
        ++g_counts.money;
    }
}

void checkBorrow(const uint8_t *rdram, double now)
{
    const uint32_t stack = rg::revelationstorage::borrowedStack();
    const bool away = g_game.place.mode == logic::kModeField || g_game.place.mode == logic::kModeBattle;
    std::vector<std::string> keys;
    if (stack != 0u && away)
    {
        keys.push_back("borrow:" + std::to_string(stack));
    }
    if (!g_game.borrow.update(now, keys).empty())
    {
        uint32_t item = 0u;
        logic::read(rdram, stack + logic::kStackItem, item);
        tell("REVELATION FLOW: a borrowed item was not put back",
             "an item Revelation Flow brings from the storage goes back once the chart is closed",
             logic::itemName(rdram, item) + " is still out of the storage after leaving the menu",
             whereText(g_game.place, now));
        std::lock_guard<std::mutex> lock(g_mutex);
        ++g_counts.borrows;
    }
}

void checkMapMarks(double now)
{
    std::vector<std::string> keys;
    std::map<std::string, logic::DoubleMark> byKey;
    // Only a corner map drawn in the last half second, in the field (its people are live).
    if (g_game.place.mode == logic::kModeField && g_game.mapDoneAt >= 0.0 && now - g_game.mapDoneAt < 0.5)
    {
        for (const logic::DoubleMark &mark : logic::doubleMarks(g_game.mapDone))
        {
            keys.push_back(mark.key());
            byKey.emplace(mark.key(), mark);
        }
    }
    for (const std::string &key : g_game.mapMarks.update(now, keys))
    {
        tell("MAP: one person shown twice", "each person on the corner map has one mark",
             logic::doubleMarkText(byKey.at(key)), whereText(g_game.place, now));
        std::lock_guard<std::mutex> lock(g_mutex);
        ++g_counts.mapMarks;
    }
}

// Adds a line to the performance section at the end (g_mutex held).
void perfLine(const std::string &line)
{
    if (g_counts.perfLines.size() < kMostPerfLines)
    {
        g_counts.perfLines.push_back(line);
    }
}

void tellDip(const logic::Dip &dip, double now)
{
    const std::string scenes = logic::dipScenes(dip);
    const std::string where = "on screen: " + scenes + "; " + g_game.dipWhere;
    char seconds[16];
    std::snprintf(seconds, sizeof(seconds), "%.1f", dip.seconds);
    const std::string fps = "about " + logic::fpsText(dip.averageMs) + " for " + seconds + " s";
    int told = 0;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        told = ++g_counts.dips;
        g_counts.dipSeconds += dip.seconds;
        if (dip.averageMs > g_counts.slowestDip)
        {
            g_counts.slowestDip = dip.averageMs;
            g_counts.slowestDipText = fps + ", " + logic::sceneText(dip.scene);
        }
        const long worst = static_cast<long>(dip.worstMs + 0.5);
        perfLine("[" + logic::playTime(now - dip.seconds) + "] " + fps + " (the game aims at " +
                 logic::fpsText(dip.aimMs) + ", slowest frame " + std::to_string(worst) + " ms); " + where);
    }
    if (told <= kMostDips)
    {
        tell("PERFORMANCE: " + fps + "; on screen: " + logic::sceneText(dip.scene),
             "the frame rate stays above 80% of what the game aims at; loading, warps and pauses are left out",
             logic::dipText(dip), where);
    }
}

void tellFlickers(uint8_t *rdram, double now)
{
    if (!g_flickerWaiting.exchange(false, std::memory_order_relaxed))
    {
        return;
    }
    std::vector<std::pair<std::string, std::string>> found;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        found.swap(g_flickers);
    }
    const logic::Place here = logic::place(rdram);
    const bool movie = g_game.scene == logic::kSceneMovie || rg::timing::moviePlaying();
    for (const auto &[place, wrong] : found)
    {
        dq8::gfx::logLater("[flicker] " + place + ": " + wrong + (movie ? " (in a movie: may be its own flashes)" : ""));
        if (movie)
        {
            continue; // a movie's lightning and quick cuts look the same
        }
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (++g_counts.flickers > kMostGlitches)
            {
                continue;
            }
        }
        tell("FLICKER: " + place, "a spot of the picture does not change for one frame and back, again and again", wrong,
             "on screen: " + logic::sceneText(g_game.scene >= 0 ? g_game.scene : here.mode) + "; " + whereText(here, now));
    }
}

void tellGlitches(uint8_t *rdram, double now)
{
    if (!g_glitchWaiting.exchange(false, std::memory_order_relaxed))
    {
        return;
    }
    std::vector<GlitchMark> marks;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        marks.swap(g_glitchMarks);
    }
    const logic::Place here = logic::place(rdram);
    const double recent = g_game.dips.recentMs(), aim = g_game.dips.recentAimMs();
    for (const GlitchMark &mark : marks)
    {
        std::string wrong = "you marked a graphics glitch at " + mark.clock;
        if (recent > 0.0 && aim > 0.0)
        {
            wrong += "; the frame rate just before was about " + logic::fpsText(recent) + " (the game aims at " +
                     logic::fpsText(aim) + ")";
        }
        if (mark.screenshot)
        {
            wrong += "; a screenshot was saved in the screenshots folder, like F12's, named by that time "
                     "(or a second later)";
        }
        const std::string where =
            "on screen: " + logic::sceneText(g_game.scene >= 0 ? g_game.scene : here.mode) + "; " + whereText(here, now);
        int told = 0;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            told = ++g_counts.glitches;
            perfLine("[" + logic::playTime(now) + "] F5 glitch mark at " + mark.clock + "; " + where);
        }
        if (told <= kMostGlitches)
        {
            tell("GLITCH MARK (F5): you saw something wrong on screen", "nothing by itself: you pressed F5", wrong,
                 where);
        }
    }
}

void checkFrame(uint8_t *rdram, PS2Runtime *runtime, double now)
{
    Game &game = g_game;
    const Clock::time_point flip = Clock::now();
    const logic::Place here = logic::place(rdram);
    const uint32_t loads = rg::overlay::loadCount();
    const bool paused = g_pausedSeen.exchange(false, std::memory_order_relaxed) ||
                        (runtime && runtime->eeScheduler().hostPaused());
    const bool calm = game.haveFlip && !paused && here == game.place && logic::steadyMode(here.mode) &&
                      loads == game.overlayLoads && !rg::loading::active();
    // For the dips: every frame but a pause, a load and a warp (which loads the place it goes to).
    const bool measurable = game.haveFlip && !paused && loads == game.overlayLoads && !rg::loading::active() &&
                            here.mode != logic::kModeWarp;
    game.scene = logic::sceneOf(here.mode, rg::timing::moviePlaying(),
                                now - g_abilityAt.load(std::memory_order_relaxed) < 0.5,
                                now - g_voiceAt.load(std::memory_order_relaxed) < 3.0);
    if (here != game.place)
    {
        if (game.haveFlip)
        {
            game.before.push_back({game.place, now});
        }
        if (game.before.size() > 3u)
        {
            game.before.pop_front();
        }
        game.place = here;
    }
    game.overlayLoads = loads;
    ++game.frame;
    game.frames[game.frame % game.frames.size()] = here;
    if (game.haveFlip)
    {
        const double ms = std::chrono::duration<double, std::milli>(flip - game.lastFlip).count();
        if (const std::optional<logic::Stutter> stutter = game.stutters.push(game.frame, ms, calm))
        {
            const std::string where = whereText(game.frames[stutter->frame % game.frames.size()], now);
            const long ms0 = static_cast<long>(stutter->ms + 0.5), usual = static_cast<long>(stutter->usual + 0.5);
            int told = 0;
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                told = ++g_counts.stutters;
                if (stutter->ms > g_counts.worstStutter)
                {
                    g_counts.worstStutter = stutter->ms;
                    g_counts.worstStutterWhere = where;
                }
            }
            if (told <= kMostStutters)
            {
                tell("STUTTER: one frame took " + std::to_string(ms0) + " ms",
                     "frames in calm play (field, battle or menu; no loading, no change of scene) take about the same time",
                     "one frame took " + std::to_string(ms0) + " ms where the frames around it took about " +
                         std::to_string(usual) + " ms",
                     where);
            }
        }
        if (measurable)
        {
            const bool wasOpen = game.dips.open();
            const double aim = static_cast<double>(rg::timing::flipVblanks()) * logic::kVblankMs;
            const std::optional<logic::Dip> dip = game.dips.push(game.frame, ms, aim, game.scene);
            if (!wasOpen && game.dips.open())
            {
                game.dipWhere = whereText(here, now);
            }
            if (dip)
            {
                tellDip(*dip, now);
            }
        }
    }
    game.lastFlip = flip;
    game.haveFlip = true;
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_runtime = &runtime;
    if (const char *value = std::getenv("RG_WATCHDOG"); value && *value)
    {
        setEnabled(*value != '0');
    }
    if (g_enabled.load(std::memory_order_relaxed))
    {
        std::call_once(g_started, start);
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

void onFrame(uint8_t *rdram, PS2Runtime *runtime)
{
    if (!g_enabled.load(std::memory_order_relaxed))
    {
        g_game.haveFlip = false;
        return;
    }
    std::call_once(g_started, start);
    if (!g_running.load(std::memory_order_relaxed))
    {
        return;
    }
    const double now = secondsSinceStart();
    checkFrame(rdram, runtime, now);
    tellFlickers(rdram, now);
    tellGlitches(rdram, now);
    if (now >= g_game.nextCheck)
    {
        g_game.nextCheck = now + 1.0;
        checkItems(rdram, now);
        checkMoney(rdram, now);
        checkBorrow(rdram, now);
        checkMapMarks(now);
    }
}

void noteMapPerson(const uint8_t *rdram, uint32_t record, bool copy)
{
    if (!g_enabled.load(std::memory_order_relaxed) || !g_running.load(std::memory_order_relaxed) ||
        g_game.mapPass.size() >= 512u)
    {
        return;
    }
    logic::MapPerson person;
    if (logic::mapPerson(rdram, record, copy, person))
    {
        g_game.mapPass.push_back(person);
    }
}

void noteAbility()
{
    if (g_enabled.load(std::memory_order_relaxed))
    {
        g_abilityAt.store(secondsSinceStart(), std::memory_order_relaxed);
    }
}

void noteVoiceLine()
{
    if (g_enabled.load(std::memory_order_relaxed))
    {
        g_voiceAt.store(secondsSinceStart(), std::memory_order_relaxed);
    }
}

bool on()
{
    return g_enabled.load(std::memory_order_relaxed) && g_running.load(std::memory_order_relaxed);
}

void noteFlicker(int across, int down, int times, int change, bool whole)
{
    constexpr const char *kAcross[] = {"far left", "left", "left", "middle", "middle", "right", "right", "far right"};
    constexpr const char *kDown[] = {"top", "upper", "middle", "lower", "bottom"};
    const std::string place = whole ? "most of the picture"
                                    : std::string(kDown[std::clamp(down, 0, 4)]) + ", " + kAcross[std::clamp(across, 0, 7)];
    const std::string wrong = "it changed for one frame and back " + std::to_string(times) +
                              " times within two seconds, by up to " + std::to_string(change * 100 / 255) + "%";
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_flickers.size() < 8u)
    {
        g_flickers.push_back({place, wrong});
        g_flickerWaiting.store(true, std::memory_order_relaxed);
    }
}

bool markGlitch(bool screenshot)
{
    if (!g_enabled.load(std::memory_order_relaxed) || !g_running.load(std::memory_order_relaxed))
    {
        return false;
    }
    char clock[16] = "?";
    const std::time_t now = std::time(nullptr);
    if (const std::tm *local = std::localtime(&now))
    {
        std::strftime(clock, sizeof(clock), "%H:%M:%S", local);
    }
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_glitchMarks.size() < 64u)
        {
            g_glitchMarks.push_back({clock, screenshot});
        }
    }
    g_glitchWaiting.store(true, std::memory_order_relaxed);
    return true;
}

void endMapPass()
{
    if (!g_enabled.load(std::memory_order_relaxed) || !g_running.load(std::memory_order_relaxed))
    {
        g_game.mapPass.clear();
        return;
    }
    g_game.mapDone.swap(g_game.mapPass);
    g_game.mapPass.clear();
    g_game.mapDoneAt = secondsSinceStart();
}

void shutdown()
{
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (!g_running.load())
        {
            return;
        }
        g_stop = true;
    }
    g_wake.notify_all();
    if (g_writer && g_writer->joinable())
    {
        g_writer->join();
    }
    // A dip still going on when the game was closed.
    if (const std::optional<logic::Dip> dip = g_game.dips.finish())
    {
        tellDip(*dip, secondsSinceStart());
    }
    flushQueue();
    scanLog();
    Counts counts;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        counts = g_counts;
    }
    std::string summary = "---- Summary after " + logic::playTime(secondsSinceStart()) + " of play ----\n";
    summary += "Items: " + std::to_string(counts.items) + ", Zehn: " + std::to_string(counts.money) +
               ", Revelation Flow: " + std::to_string(counts.borrows) + ", Map: " + std::to_string(counts.mapMarks) + "\n";
    summary += "Stutters: " + std::to_string(counts.stutters);
    if (counts.stutters > 0)
    {
        summary += " (the worst " + std::to_string(static_cast<long>(counts.worstStutter + 0.5)) + " ms, " +
                   counts.worstStutterWhere + ")";
        if (counts.stutters > kMostStutters)
        {
            summary += "; only the first " + std::to_string(kMostStutters) + " are written above";
        }
    }
    // What held them, from the presenting thread's own clock (every long frame, in calm play or not).
    if (const std::string held = rg::stutter::summary(); !held.empty())
    {
        summary += "\nLong frames on the screen, by what held them:\n" + held;
    }
    summary += "\nLog problems: " + std::to_string(counts.logKinds) + " kinds in " +
               std::to_string(counts.logLines) + " lines\n";
    summary += "Frame-rate dips: " + std::to_string(counts.dips);
    if (counts.dips > 0)
    {
        char seconds[16];
        std::snprintf(seconds, sizeof(seconds), "%.0f", counts.dipSeconds);
        summary += " (" + std::string(seconds) + " s in all; the slowest " + counts.slowestDipText + ")";
        if (counts.dips > kMostDips)
        {
            summary += "; only the first " + std::to_string(kMostDips) + " are written above";
        }
    }
    summary += "\nFlicker found in the picture: " + std::to_string(counts.flickers);
    summary += "\nGlitch marks (F5): " + std::to_string(counts.glitches) + "\n";
    if (counts.items + counts.money + counts.borrows + counts.mapMarks + counts.stutters + counts.logKinds +
            counts.dips + counts.flickers ==
        0)
    {
        summary += "Nothing odd was found.\n";
    }
    summary += "If the game froze or crashed, send build\\last-run.log with this file.\n";
    if (!counts.perfLines.empty())
    {
        summary += "\n---- Performance: frame-rate dips and glitch marks ----\n";
        for (const std::string &line : counts.perfLines)
        {
            summary += line + "\n";
        }
        if (static_cast<int>(counts.perfLines.size()) < counts.dips + counts.glitches)
        {
            summary += "(and " + std::to_string(counts.dips + counts.glitches - static_cast<int>(counts.perfLines.size())) +
                       " more)\n";
        }
    }
    append(summary);
    std::fprintf(stderr, "[watch] report written to %s\n", kReport);
}

} // namespace rg::watchdog
