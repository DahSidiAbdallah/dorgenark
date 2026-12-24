#include "problem_report.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "problem_report_logic.h"

namespace rg::problemreport
{

std::string write()
{
    // The run before first: after a crash, the player starts the game again to get here.
    static constexpr struct
    {
        const char *title, *path;
    } kFiles[] = {
        {"THE RUN BEFORE THIS ONE", "build/last-run.prev.log"},
        {"THE WATCHDOG'S NOTES ON THE RUN BEFORE", "build/watchdog-report.prev.txt"},
        {"THIS RUN", "build/last-run.log"},
        {"THE WATCHDOG'S NOTES ON THIS RUN", "build/watchdog-report.txt"},
    };
    std::fflush(stdout);
    std::fflush(stderr);
    char stamp[32] = "now";
    const std::time_t now = std::time(nullptr);
    if (const std::tm *local = std::localtime(&now))
        std::strftime(stamp, sizeof(stamp), "%Y-%m-%d_%H-%M-%S", local);
    const char *home = std::getenv("USERPROFILE");
    if (!home)
        home = std::getenv("HOME");
    std::string out = std::string("Dorgenark " RG_APP_VERSION " problem report, ") + stamp +
                      "\nAttach this file to your report, with what you were doing when it happened.\n";
    bool any = false;
    for (const auto &[title, path] : kFiles)
    {
        std::ifstream in(path, std::ios::binary);
        out += std::string("\n===== ") + title + " (" + path + ") =====\n";
        if (!in)
        {
            out += "(not there)\n";
            continue;
        }
        any = true;
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        out += logic::withoutHome(logic::clipped(text, 64u << 10, 1536u << 10), home ? home : "");
    }
    std::error_code error;
    std::filesystem::create_directories("build/reports", error);
    const std::string file = std::string("build/reports/Dorgenark-report_") + stamp + ".txt";
    std::ofstream to(file, std::ios::binary);
    to << out;
    to.close();
    if (!any || !to)
    {
        std::fprintf(stderr, "[rg] problem report: %s\n", any ? "could not be written" : "no log to put in it");
        return {};
    }
    std::fprintf(stderr, "[rg] problem report: %s\n", file.c_str());
    return file;
}

} // namespace rg::problemreport
