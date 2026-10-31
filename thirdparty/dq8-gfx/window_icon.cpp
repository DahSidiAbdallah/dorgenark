// Replaces DQ8-Recompiled's sdlgpu_window_icon.cpp, which embeds that
// project's icon. On Windows the window takes the executable's own icon,
// resource 1 (the launcher's ringed planet, src/CMakeLists.txt), for its title
// bar and the taskbar; elsewhere no icon is set.

#include "gfx/backends/sdlgpu/sdlgpu_window.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace dq8::gfx
{

void setWindowIcon(SDL_Window *window)
{
#ifdef _WIN32
    const auto hwnd = static_cast<HWND>(
        SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (!hwnd)
    {
        return;
    }
    const HINSTANCE module = GetModuleHandleW(nullptr);
    const auto load = [module](int metricX, int metricY) {
        return static_cast<HICON>(LoadImageW(module, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(metricX),
                                             GetSystemMetrics(metricY), LR_DEFAULTCOLOR));
    };
    if (const HICON bigIcon = load(SM_CXICON, SM_CYICON))
    {
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(bigIcon));
    }
    if (const HICON smallIcon = load(SM_CXSMICON, SM_CYSMICON))
    {
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(smallIcon));
    }
#else
    (void)window;
#endif
}

} // namespace dq8::gfx
