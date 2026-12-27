// RG_UI_SCRIPT drives the menu as RG_INPUT drives the pad: a file or text of
// "<guest-frame> <command> [arguments]", '#' comments, ';' between entries.
// "<seconds>s" times an entry by the wall clock, which pauses do not stop.
// The commands are the names runStep() matches below.
#include "ui/ui_overlay.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace dq8::ui {
namespace {
std::string joined(const std::vector<std::string> &words) {
    std::string text;
    for (const auto &word : words)
        text += (text.empty() ? "" : " ") + word;
    return text;
}

template <typename T, size_t N>
bool pick(const std::string &name, const char *const (&names)[N], const T (&values)[N], T &out) {
    for (size_t index = 0; index < N; ++index)
        if (name == names[index]) {
            out = values[index];
            return true;
        }
    return false;
}
} // namespace

void Overlay::loadScript() {
    const char *value = std::getenv("RG_UI_SCRIPT");
    if (!value || !*value)
        return;
    std::string text = value;
    if (std::ifstream file(value); file) {
        std::ostringstream contents;
        contents << file.rdbuf();
        text = contents.str();
    }
    std::replace(text.begin(), text.end(), ';', '\n');
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);) {
        line = line.substr(0, line.find('#'));
        std::istringstream words(line);
        std::string when;
        ScriptStep step;
        if (!(words >> when >> step.command))
            continue;
        if (when.back() == 's')
            step.seconds = std::atof(when.c_str());
        else
            step.frame = std::strtoull(when.c_str(), nullptr, 10);
        for (std::string word; words >> word;)
            step.arguments.push_back(word);
        m_script.push_back(std::move(step));
    }
    m_scriptStart = now();
    std::fprintf(stderr, "[ui] RG_UI_SCRIPT: %zu steps\n", m_script.size());
}

void Overlay::runScript() {
    // RG_UI_LIVE=file: its lines, commands without a time, are run and the file removed, as
    // often as it appears: a test that goes by what it sees (test aid).
    static const char *live = std::getenv("RG_UI_LIVE");
    static unsigned polls = 0;
    if (live && ++polls % 4u == 0u) {
        std::string text;
        if (std::ifstream file(live); file) {
            std::ostringstream contents;
            contents << file.rdbuf();
            text = contents.str();
        }
        if (!text.empty() && std::remove(live) == 0) {
            std::istringstream lines(text);
            for (std::string line; std::getline(lines, line);) {
                std::istringstream words(line);
                ScriptStep step;
                if (!(words >> step.command))
                    continue;
                for (std::string word; words >> word;)
                    step.arguments.push_back(word);
                const uint64_t frame = m_host.guestFrame ? m_host.guestFrame() : m_presents;
                // "after 20 ...": so many frames of the game from now, to the frame.
                if (step.command == "after" && step.arguments.size() > 1u) {
                    step.frame = frame + std::strtoull(step.arguments[0].c_str(), nullptr, 10);
                    step.command = step.arguments[1];
                    step.arguments.erase(step.arguments.begin(), step.arguments.begin() + 2);
                    m_script.push_back(std::move(step));
                    continue;
                }
                runStep(step, frame);
            }
        }
    }
    if (m_script.empty())
        return;
    const uint64_t frame = m_host.guestFrame ? m_host.guestFrame() : m_presents;
    const double seconds = now() - m_scriptStart;
    // In written order among those due, so a script reads top to bottom.
    for (ScriptStep &step : m_script) {
        if (step.done || (step.seconds >= 0.0 ? step.seconds > seconds : step.frame > frame))
            continue;
        step.done = true;
        runStep(step, frame);
    }
    if (live)
        std::erase_if(m_script, [](const ScriptStep &step) { return step.done; });
}

void Overlay::runStep(const ScriptStep &step, uint64_t frame) {
    const std::string &command = step.command;
    const std::string first = step.arguments.empty() ? std::string() : step.arguments.front();
    const bool on = first != "off";
    std::fprintf(stderr, "[ui] script frame %llu, %.1f s: %s %s\n", static_cast<unsigned long long>(frame),
                 now() - m_scriptStart, command.c_str(), joined(step.arguments).c_str());
    static constexpr const char *kViews[] = {"bindings", "achievements", "bestiary", "shortcuts", "about"};
    static constexpr View kViewValues[] = {View::Bindings, View::Achievements, View::Bestiary, View::Shortcuts, View::About};
    static constexpr const char *kAspects[] = {"auto", "4:3", "16:9", "native", "stretch"};
    static constexpr gfx::SdlGpuAspect kAspectValues[] = {gfx::SdlGpuAspect::Auto, gfx::SdlGpuAspect::Standard,
                                                          gfx::SdlGpuAspect::Wide, gfx::SdlGpuAspect::Native,
                                                          gfx::SdlGpuAspect::Stretch};
    static constexpr const char *kFilters[] = {"sharp", "smooth", "nearest", "fsr"};
    static constexpr gfx::SdlGpuFilter kFilterValues[] = {gfx::SdlGpuFilter::Sharp, gfx::SdlGpuFilter::Smooth,
                                                          gfx::SdlGpuFilter::Nearest, gfx::SdlGpuFilter::Fsr};
    static constexpr const char *kSides[] = {"black", "blurred", "image"};
    static constexpr gfx::SdlGpuSides kSidesValues[] = {gfx::SdlGpuSides::Black, gfx::SdlGpuSides::Blurred,
                                                        gfx::SdlGpuSides::Image};
    View view{};
    // Settings the script changes are saved as the menu's own changes are.
    static constexpr const char *kSaved[] = {"aspect", "filter", "sides", "integer", "scale", "fps", "speed"};
    if (std::find(std::begin(kSaved), std::end(kSaved), command) != std::end(kSaved))
        markDirty();
    if (command == "menu") {
        setMenuOpen(on);
    } else if (command == "settings") {
        // The launcher's page of that name, and the row there, from 1.
        for (size_t page = 0; page < m_host.menuPages.size(); ++page) {
            std::string name = m_host.menuPages[page].name;
            std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
            if (name == first) {
                setMenuOpen(true);
                showPage(static_cast<int>(page));
                m_rowIndex = step.arguments.size() > 1 ? std::atoi(step.arguments[1].c_str()) - 1 : 0;
            }
        }
    } else if (command == "set" && step.arguments.size() > 1) {
        setSettingValue(first, std::atoi(step.arguments[1].c_str()));
    } else if (command == "view" && pick(first, kViews, kViewValues, view)) {
        openView(view);
    } else if (command == "bindings") {
        showBindings(first == "keyboard");
    } else if (command == "stats") {
        m_statsOpen = on;
    } else if (command == "pad") {
        // The menu as a controller player sees it, hints and all.
        m_lastInputPad = on;
    } else if (command == "capture") {
        for (size_t input = 0; input < gfx::kPadInputCount; ++input)
            if (first == gfx::padInputKey(static_cast<gfx::PadInput>(input)))
                beginBindingCapture(static_cast<gfx::PadInput>(input),
                                    step.arguments.size() > 1 && step.arguments[1] == "keyboard", 0);
    } else if (command == "aspect" && pick(first, kAspects, kAspectValues, m_settings.display.aspect)) {
        m_backend.setDisplayOptions(m_settings.display);
    } else if (command == "filter" && pick(first, kFilters, kFilterValues, m_settings.display.filter)) {
        m_backend.setDisplayOptions(m_settings.display);
    } else if (command == "sides" && pick(first, kSides, kSidesValues, m_settings.display.sides)) {
        m_backend.setDisplayOptions(m_settings.display);
    } else if (command == "watermirror") {
        // effects_water_mirror, which has no row, for looking at both in one place.
        m_settings.display.waterMirror = on;
        m_backend.setDisplayOptions(m_settings.display);
    } else if (command == "placescan") { // effects_place_scan, the same way
        m_settings.display.placeScan = on;
        m_backend.setDisplayOptions(m_settings.display);
    } else if (command == "opensky") { // effects_open_sky
        m_settings.display.openSky = on;
        m_backend.setDisplayOptions(m_settings.display);
    } else if (command == "watershade") { // effects_water_shade
        m_settings.display.waterShade = on;
        m_backend.setDisplayOptions(m_settings.display);
    } else if (command == "smalldepth") { // effects_small_depth
        m_settings.display.smallDepth = on;
        m_backend.setDisplayOptions(m_settings.display);
    } else if (command == "wateredges") { // effects_water_edges
        m_settings.display.waterEdges = on;
        m_backend.setDisplayOptions(m_settings.display);
    } else if (command == "detailtune" && step.arguments.size() > 1) {
        // Surface Detail's numbers (g_detailTune), tried in the running game: "detailtune bumps 2.5".
        static constexpr const char *kNumbers[] = {"grain", "bumps", "cells", "finest", "wide", "grooves"};
        for (size_t i = 0; i < std::size(kNumbers); ++i)
            if (first == kNumbers[i])
                gfx::g_detailTune[i].store(std::strtof(step.arguments[1].c_str(), nullptr), std::memory_order_relaxed);
    } else if (command == "looktune" && step.arguments.size() > 1) {
        // The new look's numbers (g_lookTune), the same way: "looktune grassheight 9".
        for (int i = 0; i < int(gfx::LookTune::Count); ++i)
            if (first == gfx::lookTuneName(i))
                gfx::g_lookTune[i].store(std::strtof(step.arguments[1].c_str(), nullptr), std::memory_order_relaxed);
    } else if (command == "mipmaps") { // effects_mipmaps
        m_settings.display.mipmaps = on;
        m_backend.setDisplayOptions(m_settings.display);
    } else if (command == "highcloths") { // effects_cloth_shadow
        m_settings.display.highCloths = on;
        m_backend.setDisplayOptions(m_settings.display);
    } else if (command == "integer") {
        m_settings.display.integerScale = on;
        m_backend.setDisplayOptions(m_settings.display);
    } else if (command == "scale") {
        requestScale(static_cast<uint32_t>(std::clamp(std::atoi(first.c_str()), 1, 8)));
    } else if (command == "fps") {
        m_settings.showFps = on;
    } else if (command == "pause") {
        setUserPaused(on);
    } else if (command == "fastforward") {
        setFastForward(on);
    } else if (command == "speed") {
        m_settings.fastForwardSpeed = static_cast<float>(std::atof(first.c_str()));
        if (m_fastForward && m_host.setSpeed)
            m_host.setSpeed(m_settings.fastForwardSpeed);
    } else if (command == "fullscreen") {
        setFullscreen(on);
    } else if (command == "key") {
        const SDL_Scancode scancode = SDL_GetScancodeFromName(joined(step.arguments).c_str());
        for (const bool down : {true, false}) {
            SDL_Event event{};
            event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            event.key.windowID = m_window ? SDL_GetWindowID(m_window) : 0;
            event.key.scancode = scancode;
            event.key.key = SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false);
            event.key.down = down;
            SDL_PushEvent(&event);
        }
    } else if (command == "vpad") {
        // A controller that isn't there, of a kind: "vpad xbox", "vpad ps5", "vpad ps4".
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1"); // the test's window is hidden
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.vendor_id = first == "xbox" ? 0x045E : 0x054C;
        desc.product_id = first == "xbox" ? 0x02EA : first == "ps4" ? 0x09CC : 0x0CE6;
        m_scriptPad = SDL_OpenJoystick(SDL_AttachVirtualJoystick(&desc));
    } else if (command == "press" || command == "release") {
        // Its buttons: "press start back".
        for (const std::string &name : step.arguments)
            SDL_SetJoystickVirtualButton(m_scriptPad, SDL_GetGamepadButtonFromString(name.c_str()), command == "press");
    } else if (command == "trigger" && step.arguments.size() > 1) {
        // "trigger right 1" holds it until "trigger right 0".
        SDL_SetJoystickVirtualAxis(m_scriptPad, first == "left" ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,
                                   (Sint16)(std::strtof(step.arguments[1].c_str(), nullptr) > 0.5f ? 32767 : -32768));
    } else if (command == "stick" && step.arguments.size() > 2) {
        // "stick left 0 -1" pushes it forward until the next one.
        const bool left = first == "left";
        const auto push = [&](SDL_GamepadAxis axis, const std::string &to) {
            SDL_SetJoystickVirtualAxis(m_scriptPad, axis, (Sint16)(std::clamp(std::strtof(to.c_str(), nullptr), -1.0f, 1.0f) * 32767.0f));
        };
        push(left ? SDL_GAMEPAD_AXIS_LEFTX : SDL_GAMEPAD_AXIS_RIGHTX, step.arguments[1]);
        push(left ? SDL_GAMEPAD_AXIS_LEFTY : SDL_GAMEPAD_AXIS_RIGHTY, step.arguments[2]);
    } else if (command == "view") {
        // "view shadow": one effect by itself (EffectsView), "view off" the picture again.
        for (int i = 0; i < int(gfx::EffectsView::Count); ++i)
            if (first == gfx::effectsViewName(i))
                gfx::g_effectsView.store(i, std::memory_order_relaxed);
    } else if (command == "screenshot") {
        takeScreenshot(first == "menu");
    } else if (command == "burst" && step.arguments.size() > 1) {
        // "burst 60 run": the next 60 frames in a row, as Burst_run.raw (tools/flicker).
        takeBurst(std::atoi(first.c_str()), step.arguments[1]);
    } else if (command == "notify") {
        notify(joined(step.arguments));
    } else if (command == "quit") {
        SDL_Event quit{};
        quit.type = SDL_EVENT_QUIT;
        SDL_PushEvent(&quit);
    } else {
        std::fprintf(stderr, "[ui] RG_UI_SCRIPT: cannot do '%s %s'\n", command.c_str(), joined(step.arguments).c_str());
    }
}

} // namespace dq8::ui
