#include "stutter_watch.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <vector>

#include "gfx/backends/sdlgpu/sdlgpu_backend.h"
#include "gfx/present_stages.h"
#include "loading_screen.h"
#include "stutter_logic.h"

namespace rg::stutter
{
namespace
{
namespace stages = dq8::gfx::stages;

constexpr const char *kNames[stages::kStages] = {
    "waiting for the game's next frame", "keys and window messages", "our own work each frame", "achievements",
    "the game reading the picture back", "waiting for another thread's drawing", "waiting for the graphics card",
    "the log's report", "drawing", "waiting for the screen", "the menu", "handing the picture to the driver"};
constexpr const char *kAway = "the PC gave the game no time (another program, or the driver)";
constexpr const char *kJobNames[stages::kJobs] = {"writing the log", "reading the log", "badge pictures"};
constexpr int kMostLines = 300;
constexpr double kStart = 5.0; // seconds

struct Count
{
    int times = 0;
    double worst = 0.0;
};

std::mutex g_mutex; // the counts, for summary()
std::array<Count, stages::kStages + 1u> g_counts;
int g_loading = 0;
double g_beat = 0.0;
int g_beatRow = 0;

} // namespace

void frame(double seconds)
{
    static logic::Usual usual;
    static logic::Rhythm rhythm;
    static int lines = 0;
    static const auto begun = std::chrono::steady_clock::now();
    const stages::Taken taken = stages::take();
    const double ms = seconds * 1e3, normal = usual.value();
    const bool loading = rg::loading::active();
    if (!loading)
    {
        usual.push(ms); // loading has frames of 2 ms between long ones
    }
    const double at = std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count();
    // The first seconds are the start: windows, shaders, the first pictures.
    if (at < kStart || !logic::isStutter(ms, normal))
    {
        return;
    }
    const std::vector<double> parts(taken.ms.begin(), taken.ms.end());
    const int cause = logic::cause(parts, taken.awayMs, ms - normal);
    if (!loading)
    {
        rhythm.push(at);
    }
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (loading)
        {
            ++g_loading;
        }
        else
        {
            Count &count = g_counts[static_cast<size_t>(cause + 1)];
            ++count.times;
            count.worst = std::max(count.worst, ms);
            if (rhythm.steady() && rhythm.row() > g_beatRow)
            {
                g_beatRow = rhythm.row();
                g_beat = rhythm.beat();
            }
        }
    }
    if (loading || ++lines > kMostLines)
    {
        return;
    }
    std::string text = "[stutter] " + logic::msText(ms) + " at " + logic::secondsText(at) + " (usual " +
                       logic::msText(normal) + "): " + (cause < 0 ? kAway : kNames[cause]);
    for (size_t i = 0u; i < parts.size(); ++i)
    {
        if (parts[i] >= 1.0)
        {
            text += std::string(i == 0u || text.find(" | ") == std::string::npos ? " | " : ", ") + kNames[i] + " " +
                    logic::msText(parts[i]);
        }
    }
    if (taken.awayMs >= 3.0)
    {
        text += ", longest away " + logic::msText(taken.awayMs);
    }
    for (size_t i = 0u; i < stages::kJobs; ++i)
    {
        if (const double ran = stages::jobMs(static_cast<stages::Job>(i), static_cast<int64_t>(ms * 1e6)); ran > 0.0)
        {
            text += std::string(" | meanwhile ") + kJobNames[i] + " " + logic::msText(ran);
        }
    }
    if (rhythm.steady())
    {
        char beat[64];
        std::snprintf(beat, sizeof(beat), " | one every %.2f s, %d in a row", rhythm.beat(), rhythm.row() + 1);
        text += beat;
    }
    dq8::gfx::logLater(text);
}

std::string summary()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    std::string text;
    std::array<Count, stages::kStages + 1u> counts = g_counts;
    for (;;)
    {
        size_t most = 0u;
        for (size_t i = 1u; i < counts.size(); ++i)
        {
            most = counts[i].times > counts[most].times ? i : most;
        }
        if (counts[most].times == 0)
        {
            break;
        }
        text += "  " + std::to_string(counts[most].times) + " x " + (most == 0u ? kAway : kNames[most - 1u]) +
                " (the worst " + logic::msText(counts[most].worst) + ")\n";
        counts[most].times = 0;
    }
    if (g_beatRow > 0)
    {
        char beat[80];
        std::snprintf(beat, sizeof(beat), "  at a steady beat: one every %.2f s, %d in a row\n", g_beat, g_beatRow + 1);
        text += beat;
    }
    if (g_loading > 0)
    {
        text += "  " + std::to_string(g_loading) + " more while loading\n";
    }
    return text;
}

} // namespace rg::stutter
