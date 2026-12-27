#include "ui/ui_overlay.h"

#include "gfx/backends/sdlgpu/sdlgpu_input.h"
#include "gfx/native/scene_record.h"
#include "ui/ui_style.h"
#include "ui/ui_widgets.h"

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlgpu3.h>
#include <imgui_internal.h>

#include <algorithm>
#include <initializer_list>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>

namespace dq8::ui {
namespace {
constexpr double kCaptureSeconds = 6.0;
constexpr Uint64 kPairTogetherNs = 250u * SDL_NS_PER_MS;
// Keys the menu owns (Esc opens and closes it), and F6, the game's free camera (Rogue Galaxy:
// added); binding one would fight the shortcut.
bool reservedKey(SDL_Scancode scancode) {
    return scancode == SDL_SCANCODE_F1 || scancode == SDL_SCANCODE_F2 || scancode == SDL_SCANCODE_F3 ||
           scancode == SDL_SCANCODE_F4 || scancode == SDL_SCANCODE_F6 || scancode == SDL_SCANCODE_F11 ||
           scancode == SDL_SCANCODE_F12 || scancode == SDL_SCANCODE_ESCAPE;
}

std::string timestamp() {
    const std::time_t time = std::time(nullptr);
    char text[32] = {};
    std::strftime(text, sizeof(text), "%Y-%m-%d_%H-%M-%S", std::localtime(&time));
    return text;
}

} // namespace

Overlay::Overlay(gfx::SdlGpuBackend &backend, Settings settings, std::string settingsPath, HostServices host)
    : m_backend(backend), m_settings(std::move(settings)), m_settingsPath(std::move(settingsPath)),
      m_host(std::move(host)) {}

Overlay::~Overlay() {
    for (auto &saver : m_savers)
        saver.thread.join();
    saveIfDirty(true);
    if (!m_context)
        return;
    ImGui::SetCurrentContext(m_context);
    if (m_preview)
        SDL_ReleaseGPUTexture(m_backend.gpuDevice(), m_preview);
    if (m_rendererReady)
        ImGui_ImplSDLGPU3_Shutdown();
    if (m_platformReady)
        ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext(m_context);
}

double Overlay::now() const {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

bool Overlay::initialize(SDL_Window *window, SDL_GPUTextureFormat format, std::string &error) {
    m_window = window;
    IMGUI_CHECKVERSION();
    m_context = ImGui::CreateContext();
    ImGui::SetCurrentContext(m_context);
    ImGuiIO &io = ImGui::GetIO();
    // Settings are ours; ImGui keeps no files.
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    // Back never leaves the cursor nowhere: a controller has no mouse to
    // find it again with.
    io.ConfigNavEscapeClearFocusItem = false;
    // Holding X would bring up ImGui's window switcher.
    m_context->ConfigNavWindowingWithGamepad = false;
    m_plainFont = loadFonts();
    if (!ImGui_ImplSDL3_InitForSDLGPU(window)) {
        error = "Dear ImGui could not attach to the window";
        return false;
    }
    m_platformReady = true;
    // No controllers for the backend: feedGamepad() reads them instead.
    ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual, nullptr, 0);
    ImGui_ImplSDLGPU3_InitInfo info;
    info.Device = m_backend.gpuDevice();
    info.ColorTargetFormat = format;
    info.MSAASamples = SDL_GPU_SAMPLECOUNT_1;
    if (!ImGui_ImplSDLGPU3_Init(&info)) {
        error = "Dear ImGui could not create its GPU resources";
        return false;
    }
    m_rendererReady = true;
    updateScale();
    loadScript();
    // Which buttons open it, as the player's own, once.
    m_lastInputPad = SDL_HasGamepad();
    notify("Settings", Icon::Info, 18.0); // still there when the title comes up
    if (!m_toasts.empty())
        m_toasts.back().menuKeys = true;
    return true;
}

void Overlay::applySettings() {
    m_backend.setDisplayOptions(m_settings.display);
    // Esc, Circle's second key until the launcher took it, in settings saved before.
    for (size_t input = 0; input < gfx::kPadInputCount; ++input)
        for (gfx::PadBinding &binding : m_settings.pad.slots(static_cast<gfx::PadInput>(input), true))
            if (binding == gfx::PadBinding::key(SDL_SCANCODE_ESCAPE))
                binding = static_cast<gfx::PadInput>(input) == gfx::PadInput::Circle
                              ? gfx::PadBinding::key(SDL_SCANCODE_BACKSPACE) : gfx::PadBinding{};
    m_backend.padInput().setConfig(m_settings.pad);
    if (m_window && m_window == m_backend.window() && m_settings.fullscreen)
        SDL_SetWindowFullscreen(m_window, true);
    applyVolume();
    applyPause();
    for (const GameOption &option : m_host.gameOptions) {
        if (option.number()) {
            if (m_host.setGameNumber)
                m_host.setGameNumber(option.key, gameNumber(option));
        } else if (m_host.setGameOption && option.remembered) {
            m_host.setGameOption(option.key, gameOption(option));
        }
        if (!m_startCaptured && !option.number())
            m_startOptions[option.key] = gameOption(option);
        if (!m_startCaptured && option.number())
            m_startNumbers[option.key] = gameNumber(option);
    }
    m_startCaptured = true;
}

bool Overlay::waitsForRestart(const GameOption &option) const {
    if (option.number()) {
        const auto found = m_startNumbers.find(option.key);
        return option.restart && found != m_startNumbers.end() && found->second != gameNumber(option);
    }
    const auto found = m_startOptions.find(option.key);
    return option.restart && found != m_startOptions.end() && found->second != gameOption(option);
}

bool Overlay::gameOption(const GameOption &option) const {
    if (!option.remembered)
        return m_host.gameOptionState ? m_host.gameOptionState(option.key) : option.defaultValue;
    const auto found = m_settings.gameOptions.find(option.key);
    return found != m_settings.gameOptions.end() ? found->second : option.defaultValue;
}

void Overlay::setGameOptionValue(const std::string &key, bool on) {
    for (const GameOption &option : m_host.gameOptions) {
        if (option.key != key || option.number())
            continue;
        if (option.remembered) {
            m_settings.gameOptions[key] = on;
            m_settings.gameNumbers.erase(key);
            // Saved now: the menu, closed, draws no frame to save it in.
            markDirty();
            saveIfDirty(true);
        }
        if (m_host.setGameOption)
            m_host.setGameOption(key, on);
    }
}

void Overlay::setGameNumberValue(const std::string &key, int value) {
    for (const GameOption &option : m_host.gameOptions) {
        if (option.key != key || !option.number())
            continue;
        value = option.fit(value);
        m_settings.gameNumbers[key] = value;
        m_settings.gameOptions.erase(key);
        markDirty();
        saveIfDirty(true);
        if (m_host.setGameNumber)
            m_host.setGameNumber(key, value);
    }
}

int Overlay::gameNumber(const GameOption &option) const {
    const auto found = m_settings.gameNumbers.find(option.key);
    return option.fit(found != m_settings.gameNumbers.end() ? found->second : option.defaultNumber);
}

bool Overlay::capturesInput() const { return m_menuOpen || m_capture.active; }

bool Overlay::wantsFrames() {
    if (!m_context)
        return false;
    // Queued input has to be consumed by a frame, or it replays later.
    const bool scriptWaiting = std::any_of(m_script.begin(), m_script.end(),
                                           [](const ScriptStep &step) { return !step.done && step.seconds >= 0.0; });
    return m_menuOpen || m_gamePage || (m_host.gamePage && m_host.gamePage()) || m_capture.active || !m_toasts.empty() || m_settings.showFps || m_statsOpen ||
           pausing() || scriptWaiting || !m_context->InputEventsQueue.empty();
}

void Overlay::setMenuOpen(bool open) {
    if (m_menuOpen == open)
        return;
    m_menuOpen = open;
    m_dragging = -1;
    m_mouseUsed = false;
    m_handX = m_handY = m_rowShown = -1.0f;
    if (!open) {
        m_view = View::Rows;
        m_capture.active = false;
        m_closePopups = true;
    }
    applyPause();
}

void Overlay::showBindings(bool keyboard) { m_selectBindings = keyboard ? 1 : 0; }

void Overlay::toggleMenu(bool fromController) {
    if (m_menuOpen) {
        setMenuOpen(false);
        return;
    }
    setMenuOpen(true);
    // The buttons that opened it are still down.
    m_gamepadNavHeld = fromController;
}

void Overlay::notify(std::string text, Icon kind, double seconds) {
    if (!m_settings.notifications)
        return;
    for (Toast &toast : m_toasts)
        if (toast.text == text) {
            toast.startedAt = std::max(toast.startedAt, now() - 0.2);
            toast.duration = seconds;
            return;
        }
    if (m_toasts.size() >= 4u)
        m_toasts.erase(m_toasts.begin());
    m_toasts.push_back({std::move(text), kind, now(), seconds});
}

void Overlay::beginBindingCapture(gfx::PadInput input, bool keyboard, int slot) {
    m_capture = {true, input, keyboard, slot, now()};
}

void Overlay::setUserPaused(bool paused) {
    if (!canPause())
        return;
    m_userPaused = paused;
    applyPause();
}

std::string Overlay::speedLabel(float speed) const {
    if (speed <= 0.0f)
        return "Unlimited";
    char text[16];
    std::snprintf(text, sizeof(text), "%g\xC3\x97", static_cast<double>(speed));
    return text;
}

void Overlay::setFastForward(bool on) {
    if (!canChangeSpeed() || m_fastForward == on)
        return;
    m_fastForward = on;
    m_host.setSpeed(on ? m_settings.fastForwardSpeed : 1.0);
    notify(on ? "Fast-forward: " + speedLabel(m_settings.fastForwardSpeed) : std::string("Normal speed"),
           on ? Icon::Speed : Icon::Play, 1.5);
}

bool Overlay::handleEvent(const SDL_Event &event) {
    if (!m_context)
        return false;
    ImGui::SetCurrentContext(m_context);
    if (m_capture.active && captureEvent(event))
        return true;
    switch (event.type) {
    case SDL_EVENT_GAMEPAD_ADDED: {
        const char *name = SDL_GetGamepadNameForID(event.gdevice.which);
        m_controllerNames.emplace_back(event.gdevice.which, name ? name : "Controller");
        notify(std::string("Connected: ") + m_controllerNames.back().second, Icon::Controls);
        break;
    }
    case SDL_EVENT_GAMEPAD_REMOVED: {
        const auto it = std::find_if(m_controllerNames.begin(), m_controllerNames.end(),
                                     [&](const auto &entry) { return entry.first == event.gdevice.which; });
        if (it != m_controllerNames.end()) {
            notify("Disconnected: " + it->second, Icon::Warning);
            m_controllerNames.erase(it);
        }
        break;
    }
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        m_windowFocused = event.type == SDL_EVENT_WINDOW_FOCUS_GAINED;
        applyVolume();
        applyPause();
        break;
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_MOVED:
    case SDL_EVENT_WINDOW_MAXIMIZED:
    case SDL_EVENT_WINDOW_RESTORED:
        if (m_window && event.window.windowID == SDL_GetWindowID(m_window))
            rememberWindow(event.window);
        break;
    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN: {
        const bool fullscreen = event.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN;
        if (m_settings.fullscreen != fullscreen) {
            m_settings.fullscreen = fullscreen;
            markDirty();
        }
        break;
    }
    case SDL_EVENT_MOUSE_MOTION:
        m_lastMouseMotion = now();
        m_lastInputPad = false;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        m_lastInputPad = false;
        break;
    // Back (Esc, B) reaches ImGui like any key, and drawFrame() takes it
    // from there, knowing where the cursor was.
    case SDL_EVENT_KEY_DOWN:
        m_lastInputPad = false;
        if (!event.key.repeat && hotkey(event.key))
            return true;
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        m_lastInputPad = true;
        m_lastPad = event.gbutton.which;
        if (gamepadShortcut(event.gbutton))
            return true;
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (std::abs(static_cast<int>(event.gaxis.value)) > 16000)
            m_lastInputPad = true;
        break;
    default:
        break;
    }
    ImGui_ImplSDL3_ProcessEvent(&event);
    return false;
}

bool Overlay::hotkey(const SDL_KeyboardEvent &key) {
    const bool shift = (key.mod & SDL_KMOD_SHIFT) != 0;
    const bool alt = (key.mod & SDL_KMOD_ALT) != 0;
    switch (key.scancode) {
    case SDL_SCANCODE_F1: {
        const Uint64 at = SDL_GetTicksNS();
        if (pairRecentlyToggled(at)) {
            std::fprintf(stderr, "[launcher] F1 ignored right after Start + Select\n");
            return true;
        }
        toggleMenu(false);
        m_shortcutToggledAt = at;
        std::fprintf(stderr, "[launcher] F1: %s\n", m_menuOpen ? "opened" : "closed");
        return true;
    }
    case SDL_SCANCODE_ESCAPE: {
        const Uint64 at = SDL_GetTicksNS();
        if (pairRecentlyToggled(at)) {
            std::fprintf(stderr, "[launcher] Esc ignored right after Start + Select\n");
            return true;
        }
        // Open, it goes back a step at a time (backOut()), and closes from the first.
        if (m_menuOpen)
            return false;
        toggleMenu(false);
        m_shortcutToggledAt = at;
        std::fprintf(stderr, "[launcher] Esc: opened\n");
        return true;
    }
    case SDL_SCANCODE_F2:
        if (!canPause())
            return false;
        setUserPaused(!m_userPaused);
        return true;
    case SDL_SCANCODE_F4:
        if (!canChangeSpeed())
            return false;
        setFastForward(!m_fastForward);
        return true;
    case SDL_SCANCODE_F3:
        if (shift) {
            m_statsOpen = !m_statsOpen;
            return true;
        }
        m_settings.showFps = !m_settings.showFps;
        markDirty();
        return true;
    case SDL_SCANCODE_F11:
        setFullscreen(!m_settings.fullscreen);
        return true;
    case SDL_SCANCODE_F12:
        takeScreenshot(shift);
        return true;
    case SDL_SCANCODE_RETURN:
        if (!alt)
            return false;
        // Enter is Start in game; keep the held key from reaching it.
        m_backend.padInput().suppressHeld();
        setFullscreen(!m_settings.fullscreen);
        return true;
    default:
        return false;
    }
}

bool Overlay::gamepadShortcut(const SDL_GamepadButtonEvent &event) {
    const auto button = static_cast<SDL_GamepadButton>(event.button);
    if (button == SDL_GAMEPAD_BUTTON_GUIDE) {
        const Uint64 at = SDL_GetTicksNS();
        if (pairRecentlyToggled(at)) {
            std::fprintf(stderr, "[launcher] Guide ignored right after Start + Select\n");
            return true;
        }
        toggleMenu(true);
        m_shortcutToggledAt = at;
        std::fprintf(stderr, "[launcher] Guide: %s\n", m_menuOpen ? "opened" : "closed");
        return true;
    }
    if (button != SDL_GAMEPAD_BUTTON_BACK && button != SDL_GAMEPAD_BUTTON_START)
        return false;
    const bool start = button == SDL_GAMEPAD_BUTTON_START;
    const char *name = SDL_GetGamepadNameForID(event.which);
    std::fprintf(stderr, "[launcher] %s pressed on %s\n", start ? "Start" : "Select (Back)", name ? name : "a controller");
    // Whether the pair opens or closes the launcher is afterEvents()'s to say, from what
    // every controller holds once all of this pump's events are in: deciding here, one event
    // at a time, missed or doubled the pair. Here only: one of the pair pressed while the
    // other is held, or while the pair is still down from its last toggle, isn't the game's.
    return m_pairLatched || pairButtonHeld(start ? SDL_GAMEPAD_BUTTON_BACK : SDL_GAMEPAD_BUTTON_START);
}

// On any controller: Steam can show one pad as two.
bool Overlay::pairButtonHeld(SDL_GamepadButton button) const {
    for (const auto &controller : m_backend.padInput().controllers())
        if (SDL_Gamepad *gamepad = SDL_GetGamepadFromID(controller.id))
            if (SDL_GetGamepadButton(gamepad, button))
                return true;
    return false;
}

bool Overlay::pairRecentlyToggled(Uint64 at) const {
    return (m_pairLatched && m_pairHeld[0] && m_pairHeld[1]) ||
           (m_pairToggledAt != 0u && at - m_pairToggledAt < kPairTogetherNs);
}

// Start and Select together open the launcher, and again close it. Two thumbs seldom land
// at once, so the pair is both held, or the second pressed within a moment of the first
// (one tapped and let go before the other lands). Once it has toggled, nothing more until
// both are let go. Each change is logged ([launcher] in build\last-run.log), to tell a
// controller whose buttons never arrive from a pair that isn't recognised.
void Overlay::afterEvents() {
    if (!m_context)
        return;
    static constexpr SDL_GamepadButton kPair[2] = {SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_BACK};
    static constexpr const char *kNames[2] = {"Start", "Select (Back)"};
    const Uint64 at = SDL_GetTicksNS();
    bool held[2], pressedNow[2];
    for (int i = 0; i < 2; ++i) {
        held[i] = pairButtonHeld(kPair[i]);
        pressedNow[i] = held[i] && !m_pairHeld[i];
        if (held[i] != m_pairHeld[i])
            std::fprintf(stderr, "[launcher] %s %s\n", kNames[i], held[i] ? "held" : "let go");
        if (pressedNow[i])
            m_pairPressedAt[i] = at;
        m_pairHeld[i] = held[i];
    }
    if (m_pairLatched) {
        if (!held[0] && !held[1])
            m_pairLatched = false;
        return;
    }
    if (m_capture.active)
        return;
    bool together = held[0] && held[1];
    for (int i = 0; i < 2 && !together; ++i)
        together = pressedNow[i] && m_pairPressedAt[1 - i] != 0u && at - m_pairPressedAt[1 - i] < kPairTogetherNs;
    if (!together)
        return;
    m_pairLatched = true;
    m_pairPressedAt[0] = m_pairPressedAt[1] = 0u;
    m_pairToggledAt = at;
    if (m_shortcutToggledAt != 0u && at - m_shortcutToggledAt < kPairTogetherNs) {
        std::fprintf(stderr, "[launcher] Start + Select: %s (already toggled)\n", m_menuOpen ? "opened" : "closed");
        return;
    }
    toggleMenu(true);
    std::fprintf(stderr, "[launcher] Start + Select: %s\n", m_menuOpen ? "opened" : "closed");
}

bool Overlay::captureEvent(const SDL_Event &event) {
    const auto finish = [&](gfx::PadBinding binding) {
        gfx::PadConfig config = m_settings.pad;
        config.slots(m_capture.input, m_capture.keyboard)[m_capture.slot] = binding;
        setPadConfig(config);
        m_capture.active = false;
        m_gamepadNavHeld = true;
    };
    if (m_capture.keyboard) {
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
            if (reservedKey(event.key.scancode)) {
                notify(std::string(SDL_GetScancodeName(event.key.scancode)) + " is kept for the menu",
                       Icon::Warning);
                return true;
            }
            finish(gfx::PadBinding::key(event.key.scancode));
            return true;
        }
        return event.type == SDL_EVENT_KEY_UP;
    }
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        if (event.key.scancode == SDL_SCANCODE_ESCAPE)
            m_capture.active = false;
        return true;
    case SDL_EVENT_KEY_UP:
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        // A tap of B binds it; a hold cancels (drawCapturePrompt()).
        if (event.gbutton.button == SDL_GAMEPAD_BUTTON_EAST && m_capture.backDownAt >= 0.0) {
            m_capture.backDownAt = -1.0;
            finish(gfx::PadBinding::button(SDL_GAMEPAD_BUTTON_EAST));
        }
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        if (event.gbutton.button == SDL_GAMEPAD_BUTTON_EAST)
            m_capture.backDownAt = now();
        else if (event.gbutton.button != SDL_GAMEPAD_BUTTON_GUIDE)
            finish(gfx::PadBinding::button(static_cast<SDL_GamepadButton>(event.gbutton.button)));
        return true;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        const auto axis = static_cast<SDL_GamepadAxis>(event.gaxis.axis);
        const bool trigger = axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
        // A deliberate push, well past drift and resting triggers.
        if (std::abs(static_cast<int>(event.gaxis.value)) > (trigger ? 16000 : 22000))
            finish(gfx::PadBinding::axis(axis, event.gaxis.value < 0 ? -1 : 1));
        return true;
    }
    default:
        return false;
    }
}

// ImGui has already done its part of Back by now (ended a slider's
// adjustment, closed a combo); this is the rest, judged by where the cursor
// was before it: out of a page a row opened, then back to the game.
void Overlay::backOut() {
    const NavBefore &before = m_navBefore;
    if (before.itemActive)
        return;
    if (before.modalOpen) {
        m_cancelQuit = true; // the only modal Back reaches: the capture prompt takes its own input
        return;
    }
    if (before.popupOpen)
        return;
    if (m_view != View::Rows) {
        m_view = View::Rows;
        m_handX = m_handY = -1.0f;
        return;
    }
    setMenuOpen(false);
    std::fprintf(stderr, "[launcher] Back: closed\n");
}

void Overlay::rememberNavigation() {
    const ImGuiContext &g = *m_context;
    m_navBefore.window = g.NavWindow;
    m_navBefore.itemActive = g.ActiveId != 0;
    m_navBefore.popupOpen = !g.OpenPopupStack.empty();
    m_navBefore.modalOpen = false;
    for (const ImGuiPopupData &popup : g.OpenPopupStack)
        if (popup.Window && (popup.Window->Flags & ImGuiWindowFlags_Modal))
            m_navBefore.modalOpen = true;

    // Past a slider and a list, Back is backOut()'s alone.
    // ImGui's own, inside a child window, puts the cursor on the child as a
    // whole for a frame (a bright frame around the page or the list) before
    // backOut() moves it on. Owned keys still read as pressed with
    // IsKeyPressed(key, repeat), which asks for any owner.
    if (m_menuOpen && !m_capture.active && !m_navBefore.itemActive && !m_navBefore.popupOpen) {
        static const ImGuiID kBackOwner = ImHashStr("dq8 back");
        ImGui::SetKeyOwner(ImGuiKey_Escape, kBackOwner);
        ImGui::SetKeyOwner(ImGuiKey_GamepadFaceRight, kBackOwner);
    }
}

// The same buttons as ImGui's SDL backend gives it, from every controller,
// with the left stick pressing the D-pad (past half way, let go under a
// third) and the right stick in the left stick's place, which ImGui scrolls
// with.
void Overlay::feedGamepad() {
    ImGuiIO &io = ImGui::GetIO();
    std::vector<SDL_Gamepad *> gamepads;
    for (const auto &controller : m_backend.padInput().controllers())
        if (SDL_Gamepad *gamepad = SDL_GetGamepadFromID(controller.id))
            gamepads.push_back(gamepad);
    if (gamepads.empty()) {
        io.BackendFlags &= ~ImGuiBackendFlags_HasGamepad;
        m_stickHeld = {};
        return;
    }
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    const auto button = [&](SDL_GamepadButton which) {
        return std::any_of(gamepads.begin(), gamepads.end(),
                           [&](SDL_Gamepad *gamepad) { return SDL_GetGamepadButton(gamepad, which); });
    };
    const auto axis = [&](SDL_GamepadAxis which) {
        // The one pushed furthest.
        float value = 0.0f;
        for (SDL_Gamepad *gamepad : gamepads) {
            const float v = static_cast<float>(SDL_GetGamepadAxis(gamepad, which)) / 32767.0f;
            if (std::fabs(v) > std::fabs(value))
                value = v;
        }
        return std::clamp(value, -1.0f, 1.0f);
    };
    static constexpr std::pair<ImGuiKey, SDL_GamepadButton> kButtons[] = {
        {ImGuiKey_GamepadStart, SDL_GAMEPAD_BUTTON_START},
        {ImGuiKey_GamepadBack, SDL_GAMEPAD_BUTTON_BACK},
        {ImGuiKey_GamepadFaceLeft, SDL_GAMEPAD_BUTTON_WEST},
        {ImGuiKey_GamepadFaceRight, SDL_GAMEPAD_BUTTON_EAST},
        {ImGuiKey_GamepadFaceUp, SDL_GAMEPAD_BUTTON_NORTH},
        {ImGuiKey_GamepadFaceDown, SDL_GAMEPAD_BUTTON_SOUTH},
        {ImGuiKey_GamepadL1, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
        {ImGuiKey_GamepadR1, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
        {ImGuiKey_GamepadL3, SDL_GAMEPAD_BUTTON_LEFT_STICK},
        {ImGuiKey_GamepadR3, SDL_GAMEPAD_BUTTON_RIGHT_STICK},
    };
    for (const auto &[key, which] : kButtons)
        io.AddKeyEvent(key, button(which));

    // The left stick by its larger axis, so a diagonal push moves one way.
    const float x = axis(SDL_GAMEPAD_AXIS_LEFTX), y = axis(SDL_GAMEPAD_AXIS_LEFTY);
    const bool horizontal = std::fabs(x) >= std::fabs(y);
    const float push[4] = {horizontal ? -x : 0.0f, horizontal ? x : 0.0f, horizontal ? 0.0f : -y,
                           horizontal ? 0.0f : y};
    for (size_t direction = 0; direction < 4; ++direction)
        m_stickHeld[direction] = push[direction] > (m_stickHeld[direction] ? 0.33f : 0.5f);
    static constexpr std::pair<ImGuiKey, SDL_GamepadButton> kDpad[] = {
        {ImGuiKey_GamepadDpadLeft, SDL_GAMEPAD_BUTTON_DPAD_LEFT},
        {ImGuiKey_GamepadDpadRight, SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
        {ImGuiKey_GamepadDpadUp, SDL_GAMEPAD_BUTTON_DPAD_UP},
        {ImGuiKey_GamepadDpadDown, SDL_GAMEPAD_BUTTON_DPAD_DOWN},
    };
    for (size_t direction = 0; direction < 4; ++direction)
        io.AddKeyEvent(kDpad[direction].first, button(kDpad[direction].second) || m_stickHeld[direction]);

    const auto analog = [&](ImGuiKey key, float value) {
        constexpr float kDeadZone = 0.25f;
        const float past = std::max(0.0f, value - kDeadZone) / (1.0f - kDeadZone);
        io.AddKeyAnalogEvent(key, past > 0.0f, past);
    };
    analog(ImGuiKey_GamepadL2, axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER));
    analog(ImGuiKey_GamepadR2, axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
    const float rx = axis(SDL_GAMEPAD_AXIS_RIGHTX), ry = axis(SDL_GAMEPAD_AXIS_RIGHTY);
    analog(ImGuiKey_GamepadLStickLeft, -rx);
    analog(ImGuiKey_GamepadLStickRight, rx);
    analog(ImGuiKey_GamepadLStickUp, -ry);
    analog(ImGuiKey_GamepadLStickDown, ry);
}

std::string Overlay::padButtonName(SDL_GamepadButton button) const {
    return bindingLabel(gfx::PadBinding::button(button), displayedControllerType());
}

void Overlay::render(SDL_GPUCommandBuffer *commands, SDL_GPUTexture *target, uint32_t, uint32_t) {
    if (!m_rendererReady)
        return;
    ImGui::SetCurrentContext(m_context);
    ++m_presents;
    runScript();
    loadMenuArt();
    updateScale();
    updateNavigation();
    rememberNavigation();
    ImGui_ImplSDLGPU3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    feedGamepad();
    ImGui::NewFrame();
    drawFrame();
    ImGui::Render();
    ImDrawData *data = ImGui::GetDrawData();
    // Always: this is also where the font atlas reaches the GPU.
    ImGui_ImplSDLGPU3_PrepareDrawData(data, commands);
    if (data->TotalVtxCount == 0)
        return;
    SDL_GPUColorTargetInfo info{};
    info.texture = target;
    info.load_op = SDL_GPU_LOADOP_LOAD;
    info.store_op = SDL_GPU_STOREOP_STORE;
    if (SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, &info, 1u, nullptr)) {
        ImGui_ImplSDLGPU3_RenderDrawData(data, commands, pass);
        SDL_EndGPURenderPass(pass);
    }
}

void Overlay::updateScale() {
    float display = 1.0f;
    if (m_window) {
        // Points already carry a Retina display's density; a scaled Windows or
        // Linux desktop shows up as the display scale instead.
        const float density = SDL_GetWindowPixelDensity(m_window);
        const float scale = SDL_GetWindowDisplayScale(m_window);
        if (density > 0.0f && scale > 0.0f)
            display = scale / density;
    }
    const float scale = std::clamp(display * static_cast<float>(m_settings.uiScale) / 100.0f, 0.5f, 4.0f);
    if (std::fabs(scale - m_appliedScale) < 0.001f)
        return;
    applyStyle(scale);
    m_appliedScale = scale;
}

void Overlay::updateNavigation() {
    ImGuiIO &io = ImGui::GetIO();
    if (m_gamepadNavHeld) {
        // The button that opened the menu or ended a capture is still down;
        // navigation waits for its release so it does not activate anything.
        bool down = false;
        for (const auto &controller : m_backend.padInput().controllers())
            if (SDL_Gamepad *gamepad = SDL_GetGamepadFromID(controller.id))
                for (int button = 0; button < SDL_GAMEPAD_BUTTON_COUNT && !down; ++button)
                    down = SDL_GetGamepadButton(gamepad, static_cast<SDL_GamepadButton>(button));
        m_gamepadNavHeld = down;
    }
    io.ConfigFlags &= ~(ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad);
    if (m_menuOpen && !m_capture.active) {
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        if (!m_gamepadNavHeld)
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    }
}

namespace {
// Smoothstep of t clamped to [0, 1].
float burstSmooth(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
} // namespace

// Rogue Galaxy: added. The host's burst (a skipped spell's transition): a
// white-blue flash that blooms from the centre, light streaks that shoot out
// and thin away, and dark corners that open again.
void Overlay::drawScreenBurst() {
    if (!m_host.screenBurst)
        return;
    const float p = m_host.screenBurst();
    if (p < 0.0f || p >= 1.0f)
        return;
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    const ImVec2 origin = viewport->Pos, view = viewport->Size;
    const ImVec2 corner(origin.x + view.x, origin.y + view.y);
    const ImVec2 centre(origin.x + view.x * 0.5f, origin.y + view.y * 0.5f);
    const float reach = std::sqrt(view.x * view.x + view.y * view.y) * 0.5f;
    const float unit = view.y / 720.0f;
    ImDrawList *list = ImGui::GetBackgroundDrawList();
    constexpr float kPi = 3.14159265f;

    // The flash: quick up (to p = 0.14), then a long smooth fall.
    const float rise = burstSmooth(p / 0.14f);
    const float fall = 1.0f - burstSmooth((p - 0.14f) / 0.86f);
    const float flash = std::min(rise, fall);
    const ImU32 white = IM_COL32(225, 240, 255, 255);
    list->AddRectFilled(origin, corner, withAlpha(white, 0.34f * flash));

    // The bloom: rings from the centre, brightest in the middle, growing.
    const float grow = 0.25f + 0.95f * (1.0f - (1.0f - std::min(1.0f, p * 1.8f)) * (1.0f - std::min(1.0f, p * 1.8f)));
    constexpr int kRings = 14;
    for (int ring = kRings; ring >= 1; --ring) {
        const float k = static_cast<float>(ring) / kRings;
        list->AddCircleFilled(centre, reach * grow * k, withAlpha(IM_COL32(255, 255, 255, 255), 0.045f * flash * (1.0f - k * 0.4f)), 48);
    }

    // The streaks: thin triangles, tip outwards, shot out in the first third
    // and then thinning away.
    constexpr int kStreaks = 16;
    const float shoot = 1.0f - (1.0f - std::min(1.0f, p / 0.35f)) * (1.0f - std::min(1.0f, p / 0.35f));
    const float streakAlpha = (1.0f - burstSmooth((p - 0.2f) / 0.6f)) * std::min(1.0f, p / 0.05f);
    for (int i = 0; i < kStreaks; ++i) {
        // A fixed scatter from the index: neither random nor repeating.
        const float a = static_cast<float>((i * 2654435761u) % 1000u) / 1000.0f;
        const float b = static_cast<float>((i * 40503u + 17u) % 1000u) / 1000.0f;
        const float angle = (static_cast<float>(i) + (a - 0.5f) * 0.8f) * (2.0f * kPi / kStreaks);
        const float inner = reach * (0.06f + 0.10f * b + 0.55f * (1.0f - streakAlpha) * 0.5f) ;
        const float outer = reach * (0.25f + 0.45f * (0.4f + 0.6f * a)) * shoot;
        if (outer <= inner + 2.0f)
            continue;
        const float width = (1.0f + 2.0f * b) * unit * (1.0f - 0.6f * p);
        const ImVec2 dir(std::cos(angle), std::sin(angle));
        const ImVec2 side(-dir.y, dir.x);
        const ImVec2 base(centre.x + dir.x * inner, centre.y + dir.y * inner);
        const ImVec2 tip(centre.x + dir.x * outer, centre.y + dir.y * outer);
        list->AddTriangleFilled(ImVec2(base.x + side.x * width, base.y + side.y * width),
                                ImVec2(base.x - side.x * width, base.y - side.y * width), tip,
                                withAlpha(IM_COL32(255, 255, 255, 255), streakAlpha * (0.30f + 0.25f * a)));
    }

    // The dark corners: in as the flash peaks, open again after.
    const float dark = 0.32f * std::min(burstSmooth(p / 0.3f), 1.0f - burstSmooth((p - 0.3f) / 0.7f));
    const ImU32 edge = withAlpha(IM_COL32(0, 4, 16, 255), dark);
    const ImU32 none = withAlpha(IM_COL32(0, 4, 16, 255), 0.0f);
    const float bandX = view.x * 0.28f, bandY = view.y * 0.30f;
    list->AddRectFilledMultiColor(origin, ImVec2(origin.x + bandX, corner.y), edge, none, none, edge);
    list->AddRectFilledMultiColor(ImVec2(corner.x - bandX, origin.y), corner, none, edge, edge, none);
    list->AddRectFilledMultiColor(origin, ImVec2(corner.x, origin.y + bandY), edge, edge, none, none);
    list->AddRectFilledMultiColor(ImVec2(origin.x, corner.y - bandY), corner, none, none, edge, edge);
}

void Overlay::drawFrame() {
    if (m_closePopups) {
        // All of them: a Quit question left open would stay on ImGui's
        // popup stack and take Back's next press.
        if (!ImGui::GetCurrentContext()->OpenPopupStack.empty())
            ImGui::ClosePopupToLevel(0, false);
        m_closePopups = false;
    }
    const ImGuiIO &io = ImGui::GetIO();
    if (m_menuOpen && !m_capture.active) {
        const bool padBack = (io.ConfigFlags & ImGuiConfigFlags_NavEnableGamepad) &&
                             ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false);
        const bool keyBack = (io.ConfigFlags & ImGuiConfigFlags_NavEnableKeyboard) &&
                             ImGui::IsKeyPressed(ImGuiKey_Escape, false);
        if (padBack || keyBack) {
            backOut();
            if (keyBack && !m_menuOpen)
                m_shortcutToggledAt = SDL_GetTicksNS();
        }
    }
    collectSavedScreenshots();
    noteRecording();
    sampleFrameRate();
    if (m_pendingScale != 0u) {
        // A new scale is applied as a frame is prepared, and a paused game
        // prepares none, so the wait only counts while it runs.
        if (pausing())
            m_pendingScaleSince = now();
        if (m_backend.activeResolutionScale() == m_pendingScale) {
            m_pendingScale = 0u;
        } else if (now() - m_pendingScaleSince > 3.0) {
            notify("The internal resolution could not be changed", Icon::Warning);
            m_pendingScale = 0u;
        }
    }
    drawScreenBurst();
    if (m_menuOpen)
        drawGameMenu();
    else
        drawGamePage();
    if (m_statsOpen)
        drawStats();
    drawQuitPrompt();
    drawCapturePrompt();
    drawFps();
    drawSpeedBadge();
    drawPauseBanner();
    drawToasts();
    updateCursor();
    saveIfDirty(false);
}

namespace {
// The questions over the launcher, in letters of its rows' size whatever the window's.
struct MenuLetters {
    explicit MenuLetters(bool on) : on(on) {
        if (on)
            ImGui::PushFont(nullptr, ImGui::GetMainViewport()->Size.y / 448.0f * 16.0f /
                                         std::max(ImGui::GetStyle().FontScaleMain, 0.01f));
    }
    ~MenuLetters() {
        if (on)
            ImGui::PopFont();
    }
    bool on;
};
} // namespace

// Quit, from its row, asked first: a stray press would
// lose what was not saved. B or Esc answers no.
void Overlay::drawQuitPrompt() {
    constexpr const char *kName = "Quit?##quit";
    const MenuLetters letters(m_menuOpen);
    if (m_quitAsk) {
        ImGui::OpenPopup(kName);
        m_quitAsk = false;
    }
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em(1.6f), em(1.2f)));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove;
    if (ImGui::BeginPopupModal(kName, nullptr, flags)) {
        decorateWindow();
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.3f);
        ImGui::Text("Quit %s?", m_host.name.c_str());
        ImGui::PopFont();
        mutedText("Progress since your last save is lost.");
        ImGui::Dummy(ImVec2(0.0f, em(0.6f)));
        // Cancel first: it is where the cursor starts.
        const ImVec2 buttonSize(em(7.0f), 0.0f);
        if (ImGui::Button("Cancel", buttonSize) || m_cancelQuit)
            ImGui::CloseCurrentPopup();
        ImGui::SetItemDefaultFocus();
        ImGui::SameLine();
        if (ImGui::Button("Quit", buttonSize)) {
            SDL_Event quit{};
            quit.type = SDL_EVENT_QUIT;
            SDL_PushEvent(&quit);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    m_cancelQuit = false;
    ImGui::PopStyleVar();
}

void Overlay::drawCapturePrompt() {
    constexpr const char *kName = "##capture";
    const MenuLetters letters(m_menuOpen);
    if (m_capture.active && now() - m_capture.startedAt > kCaptureSeconds)
        m_capture.active = false;
    // B held on a controller cancels; a tap binds it (captureEvent()).
    if (m_capture.active && m_capture.backDownAt >= 0.0 && now() - m_capture.backDownAt > 0.6) {
        m_capture.active = false;
        m_capture.backDownAt = -1.0;
        m_gamepadNavHeld = true;
    }
    if (m_capture.active && !ImGui::IsPopupOpen(kName))
        ImGui::OpenPopup(kName);
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x + viewport->Size.x * 0.5f, viewport->Pos.y + viewport->Size.y * 0.5f),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em(1.6f), em(1.2f)));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove;
    if (ImGui::BeginPopupModal(kName, nullptr, flags)) {
        if (!m_capture.active) {
            ImGui::CloseCurrentPopup();
        } else {
            decorateWindow();
            ImDrawList *list = ImGui::GetWindowDrawList();
            const float glyph = em(2.4f);
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(glyph, glyph));
            drawPadGlyph(list, m_capture.input, ImVec2(at.x + glyph * 0.5f, at.y + glyph * 0.5f), glyph);
            ImGui::SameLine(0.0f, em(1.0f));
            ImGui::BeginGroup();
            ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.2f);
            ImGui::Text("Press %s for %s", m_capture.keyboard ? "a key" : "a button",
                        gfx::padInputName(m_capture.input));
            ImGui::PopFont();
            if (m_capture.keyboard)
                mutedText("%s", "Any key but Esc and the F keys of the menu.");
            else
                mutedText("On the controller. Hold %s or press Esc to cancel.",
                          padButtonName(SDL_GAMEPAD_BUTTON_EAST).c_str());
            ImGui::EndGroup();

            // Time left, as a gold line draining away.
            const float left = 1.0f - static_cast<float>((now() - m_capture.startedAt) / kCaptureSeconds);
            ImGui::Dummy(ImVec2(0.0f, em(0.4f)));
            const ImVec2 bar = ImGui::GetCursorScreenPos();
            const float width = ImGui::GetContentRegionAvail().x;
            list->AddRectFilled(bar, ImVec2(bar.x + width, bar.y + 3.0f), IM_COL32(255, 255, 255, 30), 2.0f);
            list->AddRectFilled(bar, ImVec2(bar.x + width * std::max(left, 0.0f), bar.y + 3.0f), palette::kGold, 2.0f);
            ImGui::Dummy(ImVec2(width, em(0.6f)));
            if (iconButton("Clear", Icon::Close)) {
                gfx::PadConfig config = m_settings.pad;
                config.slots(m_capture.input, m_capture.keyboard)[m_capture.slot] = {};
                setPadConfig(config);
                m_capture.active = false;
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel"))
                m_capture.active = false;
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

void Overlay::sampleFrameRate() {
    const double time = now();
    const uint64_t renders = m_host.completedRenders ? m_host.completedRenders() : m_presents;
    // A paused game draws nothing; its rate is not zero, it is not running.
    if (m_rateStart == 0.0 || pausing()) {
        m_rateStart = time;
        m_rateRenders = renders;
        return;
    }
    const double elapsed = time - m_rateStart;
    if (elapsed < 0.5)
        return;
    m_fps = static_cast<float>(static_cast<double>(renders - m_rateRenders) / elapsed);
    m_rateStart = time;
    m_rateRenders = renders;
}

// The game picture in points, below the menu bar; the whole window until a
// frame has been shown.
void Overlay::pictureBounds(ImVec2 &min, ImVec2 &max) const {
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    const ImVec2 scale = ImGui::GetIO().DisplayFramebufferScale;
    min = viewport->WorkPos;
    max = ImVec2(viewport->WorkPos.x + viewport->WorkSize.x, viewport->WorkPos.y + viewport->WorkSize.y);
    const gfx::SdlGpuRect rect = m_backend.displayRect();
    if (rect.width != 0u && scale.x > 0.0f && scale.y > 0.0f) {
        min = ImVec2(std::max(min.x, rect.x / scale.x), std::max(min.y, rect.y / scale.y));
        max = ImVec2(std::min(max.x, (rect.x + rect.width) / scale.x), std::min(max.y, (rect.y + rect.height) / scale.y));
    }
}

void Overlay::updateCursor() {
    if (m_menuOpen || !m_settings.hideIdleCursor)
        return;
    if (now() - m_lastMouseMotion > 2.5)
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
}

std::string Overlay::screenshotFolder() const {
    const std::filesystem::path settings(m_settingsPath);
    return (settings.has_parent_path() ? settings.parent_path() / "screenshots"
                                       : std::filesystem::path("screenshots"))
        .string();
}

void Overlay::takeScreenshot(bool withMenu) {
    m_backend.requestCapture(withMenu, [this](gfx::SdlGpuCapture capture) {
        if (capture.rgba.empty()) {
            notify("The screenshot could not be taken", Icon::Warning);
            return;
        }
        const std::string folder = screenshotFolder();
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        std::string path = folder + "/Dorgenark_" + timestamp() + kImageExtension;
        for (int copy = 2; std::filesystem::exists(path, error); ++copy)
            path = folder + "/Dorgenark_" + timestamp() + "_" + std::to_string(copy) + kImageExtension;
        // Encoding a PNG takes longer than a frame, so it happens off thread.
        auto done = std::make_shared<std::atomic<bool>>(false);
        std::thread saver([this, capture = std::move(capture), path, done]() mutable {
            for (size_t alpha = 3u; alpha < capture.rgba.size(); alpha += 4u)
                capture.rgba[alpha] = 0xFFu;
            bool saved = false;
            if (SDL_Surface *surface = SDL_CreateSurfaceFrom(static_cast<int>(capture.width),
                                                             static_cast<int>(capture.height),
                                                             SDL_PIXELFORMAT_RGBA32, capture.rgba.data(),
                                                             static_cast<int>(capture.width * 4u))) {
                saved = saveImage(surface, path.c_str());
                SDL_DestroySurface(surface);
            }
            {
                std::lock_guard lock(m_savedMutex);
                m_saved.emplace_back(saved, path);
            }
            done->store(true, std::memory_order_release);
        });
        m_savers.push_back({std::move(saver), std::move(done)});
    });
}

// The file: a line "width height frames", a line with each frame's number in the game and its
// time in milliseconds, then the frames, three bytes a pixel. Held in memory until the last one,
// so that writing slows nothing in between, and under another name until it is whole.
void Overlay::takeBurst(int count, const std::string &tag) {
    struct Burst {
        std::vector<std::vector<uint8_t>> frames;
        std::string when;
        uint32_t width = 0u, height = 0u;
        int left = 0;
        double start = 0.0;
    };
    constexpr int kMost = 120; // of 1920 by 1080: 750 MB
    if (m_burst || tag.empty() ||
        !std::all_of(tag.begin(), tag.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_'; })) {
        std::fprintf(stderr, "[ui] burst: %s\n", m_burst ? "one is being taken" : "a name of letters and digits, please");
        return;
    }
    m_burst = true;
    auto burst = std::make_shared<Burst>();
    burst->left = std::clamp(count, 3, kMost);
    burst->start = now();
    // The backend takes one request a frame, in order.
    for (int i = burst->left; i > 0; --i)
        m_backend.requestCapture(false, [this, burst, tag](gfx::SdlGpuCapture capture) {
            if (burst->frames.empty()) {
                burst->width = capture.width;
                burst->height = capture.height;
            }
            const size_t pixels = size_t(capture.width) * capture.height;
            // A frame that failed or has another size is left out; its number is missing then.
            if (pixels != 0u && capture.rgba.size() >= pixels * 4u && capture.width == burst->width &&
                capture.height == burst->height) {
                std::vector<uint8_t> rgb(pixels * 3u);
                for (size_t p = 0; p < pixels; ++p) {
                    rgb[p * 3u] = capture.rgba[p * 4u];
                    rgb[p * 3u + 1u] = capture.rgba[p * 4u + 1u];
                    rgb[p * 3u + 2u] = capture.rgba[p * 4u + 2u];
                }
                burst->frames.push_back(std::move(rgb));
                char one[64];
                std::snprintf(one, sizeof(one), "%s%llu:%.1f", burst->when.empty() ? "" : " ",
                              static_cast<unsigned long long>(m_host.guestFrame ? m_host.guestFrame() : m_presents),
                              (now() - burst->start) * 1000.0);
                burst->when += one;
            }
            if (--burst->left > 0)
                return;
            m_burst = false;
            const std::string folder = screenshotFolder();
            auto done = std::make_shared<std::atomic<bool>>(false);
            std::thread saver([burst, folder, tag, done] {
                std::error_code error;
                std::filesystem::create_directories(folder, error);
                const std::string path = folder + "/Burst_" + tag + ".raw";
                bool saved = false;
                if (std::ofstream file(path + ".part", std::ios::binary | std::ios::trunc); file) {
                    file << burst->width << ' ' << burst->height << ' ' << burst->frames.size() << '\n' << burst->when << '\n';
                    for (const auto &frame : burst->frames)
                        file.write(reinterpret_cast<const char *>(frame.data()), static_cast<std::streamsize>(frame.size()));
                    file.close();
                    saved = file.good();
                }
                if (saved) {
                    std::filesystem::rename(path + ".part", path, error);
                    saved = !error;
                }
                std::fprintf(stderr, "[ui] burst %s: %zu frames %s\n", tag.c_str(), burst->frames.size(),
                             saved ? "saved" : "could not be saved");
                done->store(true, std::memory_order_release);
            });
            m_savers.push_back({std::move(saver), std::move(done)});
        });
}

// The scene recording (scene_record.h): a red REC in the top left corner while one runs, and a
// line there for a few seconds when it is saved, could not start, or Home was pressed without
// recording turned on. Drawn over the game whatever the notifications setting, so it is never
// missed.
void Overlay::noteRecording() {
    const bool on = gfx::record::g_on.load(std::memory_order_relaxed);
    const uint32_t finished = gfx::record::g_finished.load(std::memory_order_relaxed);
    const uint32_t presses = gfx::record::g_presses.load(std::memory_order_relaxed);
    const uint32_t failures = gfx::record::g_failures.load(std::memory_order_relaxed);
    if (finished != m_recordingsFinished)
        m_recordingLine = "Recording saved: " + std::filesystem::path(gfx::record::folder()).filename().string() +
                          ". Close the game to zip it.";
    else if (failures != m_recordingFailures)
        m_recordingLine = "The recording could not start: see build\\last-run.log";
    else if (presses != m_recordingPresses && !gfx::record::allowed())
        m_recordingLine = "Scene recording is off: start the game with Record-Scene.bat";
    else if (presses != m_recordingPresses && !on)
        m_recordingLine = "Starting the recording...";
    if (finished != m_recordingsFinished || failures != m_recordingFailures || presses != m_recordingPresses)
        m_recordingLineAt = now();
    m_recordingsFinished = finished;
    m_recordingFailures = failures;
    m_recordingPresses = presses;
    std::string text;
    if (on)
        text = "REC  (Home to stop)";
    else if (!m_recordingLine.empty() && now() - m_recordingLineAt < 6.0)
        text = m_recordingLine;
    if (text.empty())
        return;
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    const float size = viewport->Size.y / 448.0f * 14.0f;
    const ImVec2 at(viewport->Pos.x + size, viewport->Pos.y + size);
    ImDrawList *list = ImGui::GetForegroundDrawList();
    float x = at.x;
    if (on) {
        list->AddCircleFilled(ImVec2(x + size * 0.45f, at.y + size * 0.55f), size * 0.4f, IM_COL32(230, 40, 40, 255));
        x += size * 1.2f;
    }
    list->AddText(ImGui::GetFont(), size, ImVec2(x + 1.0f, at.y + 1.0f), IM_COL32(0, 0, 0, 220), text.c_str());
    list->AddText(ImGui::GetFont(), size, ImVec2(x, at.y), IM_COL32(255, 255, 255, 255), text.c_str());
}

void Overlay::collectSavedScreenshots() {
    std::vector<std::pair<bool, std::string>> saved;
    {
        std::lock_guard lock(m_savedMutex);
        saved.swap(m_saved);
    }
    for (const auto &[ok, path] : saved) {
        if (ok)
            notify("Screenshot saved: " + std::filesystem::path(path).filename().string(), Icon::Camera);
        else
            notify("The screenshot could not be saved", Icon::Warning);
    }
    for (auto it = m_savers.begin(); it != m_savers.end();) {
        if (!it->done->load(std::memory_order_acquire)) {
            ++it;
            continue;
        }
        it->thread.join();
        it = m_savers.erase(it);
    }
}

void Overlay::markDirty() {
    m_dirty = true;
    m_dirtyAt = now();
}

// What the window will open as next time: whether it is maximized, and a
// plain window's size and place, a maximized one keeping those it will be
// restored to. A fullscreen, minimized or hidden window says nothing new.
void Overlay::rememberWindow(const SDL_WindowEvent &event) {
    const SDL_WindowFlags flags = SDL_GetWindowFlags(m_window);
    if (flags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN))
        return;
    Settings &s = m_settings;
    const bool maximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;
    bool changed = s.maximized != maximized;
    s.maximized = maximized;
    if (!maximized && event.type == SDL_EVENT_WINDOW_RESIZED &&
        (s.windowWidth != event.data1 || s.windowHeight != event.data2)) {
        s.windowWidth = event.data1;
        s.windowHeight = event.data2;
        changed = true;
    } else if (!maximized && event.type == SDL_EVENT_WINDOW_MOVED &&
               (!s.windowPlaced || s.windowX != event.data1 || s.windowY != event.data2)) {
        s.windowPlaced = true;
        s.windowX = event.data1;
        s.windowY = event.data2;
        changed = true;
    }
    if (changed)
        markDirty();
}

void Overlay::saveIfDirty(bool force) {
    if (!m_dirty || (!force && now() - m_dirtyAt < 0.75))
        return;
    m_dirty = false;
    if (!saveSettings(m_settingsPath, m_settings))
        std::fprintf(stderr, "[ui] could not save settings to %s\n", m_settingsPath.c_str());
}

void Overlay::applyVolume() {
    if (!m_host.setVolume)
        return;
    const bool silent = m_settings.muted || (m_settings.muteInBackground && !m_windowFocused);
    m_host.setVolume(silent ? 0.0f : static_cast<float>(m_settings.volume) / 100.0f);
}

bool Overlay::pausing() const {
    return canPause() && (m_userPaused || (m_settings.pauseInBackground && !m_windowFocused));
}

void Overlay::applyPause() {
    const bool paused = pausing();
    if (!m_host.setPaused || paused == m_hostPaused)
        return;
    m_hostPaused = paused;
    m_host.setPaused(paused);
}

void Overlay::setFullscreen(bool fullscreen) {
    if (m_window && m_window == m_backend.window())
        SDL_SetWindowFullscreen(m_window, fullscreen);
    m_settings.fullscreen = fullscreen;
    markDirty();
}

void Overlay::setPadConfig(const gfx::PadConfig &config) {
    m_settings.pad = config;
    m_backend.padInput().setConfig(config);
    markDirty();
}

void Overlay::requestScale(uint32_t scale) {
    scale = std::clamp(scale, 1u, 8u);
    m_backend.requestResolutionScale(scale);
    m_pendingScale = scale != m_backend.activeResolutionScale() ? scale : 0u;
    m_pendingScaleSince = now();
    m_settings.resolutionScale = scale;
    markDirty();
}

// Controls > Prompts, which the game's text follows too: Automatic, Xbox, PlayStation, Keyboard.
bool Overlay::padInUse() const {
    const int prompts = settingValue("input_prompts");
    return prompts == 0 ? m_lastInputPad : prompts != 3;
}

SDL_GamepadType Overlay::displayedControllerType() const {
    const int prompts = settingValue("input_prompts");
    if (prompts == 1)
        return SDL_GAMEPAD_TYPE_XBOXONE;
    const auto controllers = m_backend.padInput().controllers();
    if (prompts == 2) {
        // The marks of the PlayStation pad there is; without one, the PS2's, as in the game.
        for (const auto &controller : controllers)
            if (controller.type == SDL_GAMEPAD_TYPE_PS4 || controller.type == SDL_GAMEPAD_TYPE_PS5)
                return controller.type;
        return SDL_GAMEPAD_TYPE_PS3;
    }
    // Of several, the one last used.
    for (const auto &controller : controllers)
        if (controller.active && controller.id == m_lastPad)
            return controller.type;
    for (const auto &controller : controllers)
        if (controller.active)
            return controller.type;
    return controllers.empty() ? SDL_GAMEPAD_TYPE_STANDARD : controllers.front().type;
}

} // namespace dq8::ui
