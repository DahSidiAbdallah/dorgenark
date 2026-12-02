// RG_RENDERDOC_AT=S[,S...]: under RenderDoc (renderdoccmd capture), a frame is
// captured S seconds after start, each listed time once, for timing the GPU's
// work draw by draw without anyone at the keyboard. Without RenderDoc loaded,
// or without the variable, nothing happens. With DQ8_GFX_GPU_TIMES=1 the
// backend labels its batches, which the capture keeps.
#include "debug/renderdoc_trigger.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace rg::debug
{

namespace
{
#if defined(_WIN32)
// RENDERDOC_GetAPI(eRENDERDOC_API_Version_1_0_0 = 10000): the API is a table of
// function pointers; TriggerCapture is its sixteenth (renderdoc_app.h).
void **renderdocApi()
{
    HMODULE module = GetModuleHandleA("renderdoc.dll");
    if (!module)
        return nullptr;
    using GetApi = int (*)(int, void **);
    const auto getApi = reinterpret_cast<GetApi>(GetProcAddress(module, "RENDERDOC_GetAPI"));
    void **api = nullptr;
    if (!getApi || getApi(10000, reinterpret_cast<void **>(&api)) != 1)
        return nullptr;
    return api;
}
#endif
} // namespace

bool renderdocCaptureNow()
{
#if defined(_WIN32)
    if (void **api = renderdocApi())
    {
        reinterpret_cast<void (*)()>(api[15])();
        std::fprintf(stderr, "[renderdoc] F8: capture of the next frame\n");
        return true;
    }
#endif
    return false;
}

void renderdocTick()
{
#if defined(_WIN32)
    static const std::vector<double> times = [] {
        std::vector<double> list;
        const char *value = std::getenv("RG_RENDERDOC_AT");
        if (!value)
            return list;
        std::string text(value);
        size_t at = 0;
        while (at < text.size())
        {
            const size_t comma = text.find(',', at);
            list.push_back(std::atof(text.substr(at, comma == std::string::npos ? std::string::npos : comma - at).c_str()));
            if (comma == std::string::npos)
                break;
            at = comma + 1;
        }
        return list;
    }();
    if (times.empty())
        return;
    static const auto start = std::chrono::steady_clock::now();
    static size_t next = 0;
    if (next >= times.size())
        return;
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (seconds < times[next])
        return;
    ++next;
    // RENDERDOC_GetAPI(eRENDERDOC_API_Version_1_0_0 = 10000): the API is a table
    // of function pointers; TriggerCapture is its sixteenth (renderdoc_app.h).
    HMODULE module = GetModuleHandleA("renderdoc.dll");
    if (!module)
    {
        std::fprintf(stderr, "[renderdoc] not loaded; no capture at %.0f s\n", seconds);
        return;
    }
    using GetApi = int (*)(int, void **);
    const auto getApi = reinterpret_cast<GetApi>(GetProcAddress(module, "RENDERDOC_GetAPI"));
    void **api = nullptr;
    if (!getApi || getApi(10000, reinterpret_cast<void **>(&api)) != 1 || !api)
    {
        std::fprintf(stderr, "[renderdoc] no API; no capture at %.0f s\n", seconds);
        return;
    }
    reinterpret_cast<void (*)()>(api[15])();
    std::fprintf(stderr, "[renderdoc] capture of the next frame at %.1f s\n", seconds);
#endif
}

} // namespace rg::debug
