#include "gfx/native/scene_record.h"

#include "gfx/native/scene_record_logic.h"

#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <deque>
#include <filesystem>
#include <mutex>
#include <thread>
#include <unordered_set>

namespace dq8::gfx::record
{
namespace
{

struct Picture
{
    std::string path;
    std::vector<uint8_t> rgba;
    uint32_t width = 0, height = 0;
};

// The render thread alone touches these, but for the folder's name and the saver's queue.
bool g_recording = false;
uint32_t g_frame = 0u, g_seenToggles = 0u;
std::FILE *g_files[4] = {};
std::unordered_set<uint64_t> g_firsts;
std::mutex g_folderMutex;
std::string g_folder;

std::mutex g_queueMutex;
std::condition_variable g_queueReady;
std::deque<Picture> g_queue;
bool g_saverStop = false;
std::thread g_saver;

void save()
{
    for (;;)
    {
        Picture p;
        {
            std::unique_lock lock(g_queueMutex);
            g_queueReady.wait(lock, [] { return g_saverStop || !g_queue.empty(); });
            if (g_queue.empty())
                return;
            p = std::move(g_queue.front());
            g_queue.pop_front();
        }
        uint32_t w = 0, h = 0;
        const std::vector<uint8_t> small = logic::shrink(p.rgba.data(), p.width, p.height, logic::shrinkStep(p.width), w, h);
        const std::vector<uint8_t> file = logic::bmp(small.data(), w, h);
        if (std::FILE *out = std::fopen(p.path.c_str(), "wb"))
        {
            std::fwrite(file.data(), 1, file.size(), out);
            std::fclose(out);
        }
    }
}

void start()
{
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char name[64];
    std::strftime(name, sizeof(name), "rec-%Y%m%d-%H%M%S", &local);
    const std::filesystem::path dir = std::filesystem::path("build") / "recordings" / name;
    std::error_code error;
    std::filesystem::create_directories(dir / "pictures", error);
    if (error)
    {
        std::fprintf(stderr, "[record] could not make %s: %s\n", dir.string().c_str(), error.message().c_str());
        g_failures.fetch_add(1u, std::memory_order_relaxed);
        return;
    }
    const char *files[4] = {"frames.jsonl", "finish.jsonl", "geometry.bin", "textures.bin"};
    for (int i = 0; i < 4; ++i)
        g_files[i] = std::fopen((dir / files[i]).string().c_str(), "wb");
    if (std::FILE *readme = std::fopen((dir / "README.txt").string().c_str(), "wb"))
    {
        std::fputs("Dorgenark scene recording, format 1. Read with tools/scene-replay/replay.py.\n"
                   "Send this whole folder, zipped. It holds no save data and no game files, only what one\n"
                   "short stretch of play drew.\n",
                   readme);
        std::fclose(readme);
    }
    {
        std::lock_guard lock(g_folderMutex);
        g_folder = dir.string();
    }
    g_firsts.clear();
    g_frame = 0u;
    g_recording = true;
    g_saverStop = false;
    g_saver = std::thread(save);
    g_on.store(true, std::memory_order_relaxed);
    std::fprintf(stderr, "[record] recording to %s\n", dir.string().c_str());
}

void stop()
{
    if (!g_recording)
        return;
    g_recording = false;
    for (std::FILE *&file : g_files)
        if (file)
        {
            std::fclose(file);
            file = nullptr;
        }
    {
        std::lock_guard lock(g_queueMutex);
        g_saverStop = true;
    }
    g_queueReady.notify_all();
    if (g_saver.joinable())
        g_saver.join();
    g_firsts.clear();
    g_on.store(false, std::memory_order_relaxed);
    g_finished.fetch_add(1u, std::memory_order_relaxed);
    std::fprintf(stderr, "[record] %u frames saved in %s\n", g_frame, folder().c_str());
}

} // namespace

bool allowed()
{
    static const bool yes = [] {
        const char *value = std::getenv("RG_RECORD");
        const bool on = value && *value && *value != '0';
        if (on)
            std::fprintf(stderr, "[record] scene recording is on: Home, End or keypad 7 starts and stops one\n");
        return on;
    }();
    return yes;
}

bool step()
{
    if (!allowed())
        return false;
    if (g_recording)
        ++g_frame;
    const uint32_t toggles = g_toggles.load(std::memory_order_relaxed);
    if (toggles != g_seenToggles)
    {
        g_seenToggles = toggles;
        if (g_recording)
            stop();
        else
            start();
    }
    else if (g_recording && g_frame >= logic::kMostFrames)
    {
        stop();
    }
    return g_recording;
}

bool on()
{
    return g_recording;
}

uint32_t frame()
{
    return g_frame;
}

bool pictureFrame()
{
    return g_recording && logic::pictureDue(g_frame);
}

void line(Stream stream, const std::string &text)
{
    if (std::FILE *file = g_recording ? g_files[int(stream)] : nullptr)
    {
        std::fwrite(text.data(), 1, text.size(), file);
        std::fputc('\n', file);
    }
}

void write(Stream stream, const void *data, size_t bytes)
{
    if (std::FILE *file = g_recording ? g_files[int(stream)] : nullptr)
        std::fwrite(data, 1, bytes, file);
}

bool first(uint64_t hash)
{
    return g_recording && g_firsts.insert(hash).second;
}

void picture(const std::string &name, std::vector<uint8_t> rgba, uint32_t width, uint32_t height)
{
    if (!g_recording || rgba.size() < size_t(width) * height * 4u)
        return;
    Picture p{(std::filesystem::path(folder()) / "pictures" / (name + ".bmp")).string(), std::move(rgba),
              width, height};
    {
        std::lock_guard lock(g_queueMutex);
        g_queue.push_back(std::move(p));
    }
    g_queueReady.notify_one();
}

std::string folder()
{
    std::lock_guard lock(g_folderMutex);
    return g_folder;
}

} // namespace dq8::gfx::record
