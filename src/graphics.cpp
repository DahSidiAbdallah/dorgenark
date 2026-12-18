#include "graphics.h"

#include <algorithm>
#include <atomic>
#include <fstream>
#include <sstream>
#include <chrono>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <unordered_set>
#include <utility>

#include "debug/gs_census.h"
#include "debug/gs_timing.h"
#include "debug/renderdoc_trigger.h"
#include "debug/sampler.h"
#include "debug/stall_watch.h"
#include "depth_reads.h"
#include "flip_pacing.h"
#include "gs_tripwire.h"
#include "battle_rates.h"
#include "factory_autobuild.h"
#include "insect_care.h"
#include "menu_pages.h"
#include "menu_rows.h"
#include "battle_hints.h"
#include "gun_reload.h"
#include "landing_marker.h"
#include "play_style_logic.h"
#include "ally_sense.h"
#include "party_tactics.h"
#include "modern_controls.h"
#include "items_menu.h"
#include "control_guide_logic.h"
#include "menu_equip.h"
#include "mouse_control.h"
#include "party_tactics.h"
#include "pc_saves.h"
#include "transporter_save.h"
#include "keep_items.h"
#include "field_pace.h"
#include "smooth_move.h"
#include "lock_on.h"
#include "battle_feel.h"
#include "combo_routes.h"
#include "roaming.h"
#include "button_art.h"
#include "button_glyphs.h"
#include "modern_controls.h"
#include "scene_blur.h"
#include "square_minimap.h"
#include "prompt_regions.h"
#include "update_check.h"
#include "camera_view.h"
#include "dc_balance.h"
#include "dev_tools.h"
#include "draw_distance.h"
#include "free_camera.h"
#include "game_options.h"
#include "mouse_camera.h"
#include "instant_text.h"
#include "skip_ability_scene.h"
#include "app_name.h"
#include "bestiary.h"
#include "logo_data.h"
#include "menu_art.h"
#include "achievements.h"
#include "text_language.h"
#include "voice_language.h"
#include "map_chests.h"
#include "native_renderer.h"
#include "loading_screen.h"
#include "opening.h"
#include "process_priority.h"
#include "quick_scenes.h"
// RG_REVISION, written by the build (src/CMakeLists.txt).
#include "rg_revision.h"
#include "scene_timing.h"
#include "settings_list.h"
#include "settings_pages.h"
#include "sharp_letters.h"
#include "shop_prices.h"
#include "texture_pack.h"
#include "team_command.h"
#include "typeface_letters.h"
#include "vif1_thread.h"
#include "hud_size.h"
#include "inventory.h"
#include "save_anywhere.h"
#include "watchdog.h"
#include "widescreen.h"
#include "ps2_runtime.h"
#include "stick_response.h"
#include "runtime/gs/gs_cpu_backend.h"
#include "Stubs/Pad.h"
#include "runtime/gs/gs_frontend.h"
#include "runtime/gs/gs_threaded_backend.h"

#if defined(RG_HAS_SDLGPU)
#include <SDL3/SDL.h>

#include "gfx/backends/sdlgpu/sdlgpu_backend.h"
#include "gfx/native/native_pipeline.h"
#include "ps2_host_present.h"
#include "runtime/ee_scheduler.h"
#include "runtime/ps2_native_iop.h"
#include "runtime/ps2_pad_host.h"
#include "overlay/overlay_manager.h"
#include "ui/ui_overlay.h"

#include <cctype>
#include <cmath>
#include <filesystem>
#include <vector>

// stb_image, as the runtime's raylib builds it.
extern "C" unsigned char *stbi_load(const char *filename, int *x, int *y, int *comp, int req_comp);
extern "C" void stbi_image_free(void *retval_from_stbi_load);
#endif

namespace rg::graphics
{
namespace
{

std::string env(const char *name, const char *fallback)
{
    const char *value = std::getenv(name);
    return (value && *value) ? value : fallback;
}

// A Steam Deck: Steam sets SteamDeck=1 in Game Mode (natively and under
// Proton); desktop mode does not, but the machine says what it is.
bool onSteamDeck()
{
    if (env("SteamDeck", "0") == "1")
    {
        return true;
    }
#if defined(__linux__)
    std::FILE *file = std::fopen("/sys/class/dmi/id/product_name", "r");
    if (file)
    {
        char name[64] = {};
        std::fgets(name, sizeof name, file);
        std::fclose(file);
        return std::strncmp(name, "Jupiter", 7) == 0 || std::strncmp(name, "Galileo", 7) == 0;
    }
#endif
    return false;
}

#if defined(RG_HAS_SDLGPU)
bool g_hasMenu = false;
dq8::ui::Overlay *g_menu = nullptr;
// The menu's pause (F2, or with the window's focus lost): the mouse camera
// lets the mouse go meanwhile.
std::atomic<bool> g_hostPaused{false};
PS2Runtime *g_runtime = nullptr;

// The game's speed: the menu's (fast-forward, 0 unpaced) times a quick
// scene's (src/quick_scenes.h); the main thread's alone.
double g_menuSpeed = 1.0;
double g_sceneSpeed = 1.0;

void applySpeed()
{
    if (g_runtime)
    {
        g_runtime->eeScheduler().setHostSpeed(g_menuSpeed > 0.0 ? g_menuSpeed * g_sceneSpeed : 0.0);
    }
}

// RG_SPEED (createMenu): each speed set once its pad read comes, in order.
struct ScriptedSpeed
{
    double value;
    uint64_t from;
};
std::vector<ScriptedSpeed> g_scriptedSpeeds;
size_t g_scriptedSpeedNext = 0u;

void followQuickScenes()
{
    if (!g_runtime)
    {
        return;
    }
    // Pad reads, the clock RG_INPUT_CLOCK=pad scripts count, not vsyncs; read
    // only while a step is left, since the snapshot takes the pad's locks.
    // Checked once a present, so unpaced a step lands a few reads late.
    if (g_scriptedSpeedNext < g_scriptedSpeeds.size())
    {
        const uint64_t reads = ps2_stubs::getPadDebugSnapshot().ports[0][0].readCount;
        while (g_scriptedSpeedNext < g_scriptedSpeeds.size() && reads >= g_scriptedSpeeds[g_scriptedSpeedNext].from)
        {
            g_menuSpeed = g_scriptedSpeeds[g_scriptedSpeedNext++].value;
            applySpeed();
        }
    }
    const double scene = rg::quickscenes::speed(g_runtime->memory().getRDRAM());
    if (scene != g_sceneSpeed)
    {
        g_sceneSpeed = scene;
        applySpeed();
    }
}

// The buttons the game's text shows (the menu's "Button prompts"): 0 those of
// whatever was used last, keyboard or controller, 1 always an Xbox controller's,
// 2 always the PlayStation's, 3 always the keyboard's.
std::atomic<int> g_buttonPrompts{0};
// Whether the game's text shows an Xbox controller's buttons right now.
std::atomic<bool> g_xboxPrompts{false};

// What a controller calls the button a PlayStation button is bound to, as a
// picture the game's text can show: an Xbox pad's (or a pad SDL does not
// know, taken as one); a PlayStation or Nintendo pad keeps the game's.
rg::buttons::Glyph glyphFor(const dq8::gfx::PadBinding &binding, [[maybe_unused]] SDL_GamepadType type)
{
    using rg::buttons::Glyph;
    if (binding.kind == dq8::gfx::PadBinding::Kind::Axis)
    {
        if (binding.code == SDL_GAMEPAD_AXIS_LEFT_TRIGGER)
            return deck ? Glyph::L2 : Glyph::LT;
        if (binding.code == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
            return deck ? Glyph::R2 : Glyph::RT;
        return Glyph::PlayStation;
    }
    if (binding.kind != dq8::gfx::PadBinding::Kind::Button)
        return Glyph::PlayStation;
    const auto button = static_cast<SDL_GamepadButton>(binding.code);
    switch (button)
    {
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:
        return deck ? Glyph::L1 : Glyph::LB;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER:
        return deck ? Glyph::R1 : Glyph::RB;
    case SDL_GAMEPAD_BUTTON_SOUTH:
        return Glyph::A;
    case SDL_GAMEPAD_BUTTON_EAST:
        return Glyph::B;
    case SDL_GAMEPAD_BUTTON_WEST:
        return Glyph::X;
    case SDL_GAMEPAD_BUTTON_NORTH:
        return Glyph::Y;
    default:
        return Glyph::PlayStation;
    }
}

// What the game's text shows for a key or mouse button: a letter or digit,
// a short name (TAB, ESC...), or a picture (the mouse's buttons, the space
// bar, the arrows).
rg::buttons::KeyLabel keyLabelFor(const dq8::gfx::PadBinding &binding)
{
    using dq8::gfx::PadBinding;
    using rg::buttons::KeyIcon;
    rg::buttons::KeyLabel label;
    const auto text = [&](const char *value) { std::snprintf(label.text, sizeof(label.text), "%s", value); };
    if (binding.kind == PadBinding::Kind::Mouse)
    {
        switch (binding.code)
        {
        case SDL_BUTTON_LEFT:
            label.icon = KeyIcon::MouseLeft;
            break;
        case SDL_BUTTON_RIGHT:
            label.icon = KeyIcon::MouseRight;
            break;
        case SDL_BUTTON_MIDDLE:
            label.icon = KeyIcon::MouseMiddle;
            break;
        default:
            text(binding.code == SDL_BUTTON_X1 ? "M4" : "M5");
            break;
        }
        return label;
    }
    if (binding.kind == PadBinding::Kind::Wheel)
    {
        text("WHL");
        return label;
    }
    if (binding.kind != PadBinding::Kind::Key)
    {
        text("?");
        return label;
    }
    const auto scancode = static_cast<SDL_Scancode>(binding.code);
    switch (scancode)
    {
    case SDL_SCANCODE_SPACE:
        label.icon = KeyIcon::Space;
        return label;
    case SDL_SCANCODE_UP:
        label.icon = KeyIcon::Up;
        return label;
    case SDL_SCANCODE_DOWN:
        label.icon = KeyIcon::Down;
        return label;
    case SDL_SCANCODE_LEFT:
        label.icon = KeyIcon::Left;
        return label;
    case SDL_SCANCODE_RIGHT:
        label.icon = KeyIcon::Right;
        return label;
    case SDL_SCANCODE_TAB:
        text("TAB");
        return label;
    case SDL_SCANCODE_ESCAPE:
        text("ESC");
        return label;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
        text("ENT");
        return label;
    case SDL_SCANCODE_BACKSPACE:
        text("BSP");
        return label;
    case SDL_SCANCODE_LSHIFT:
    case SDL_SCANCODE_RSHIFT:
        text("SHF");
        return label;
    case SDL_SCANCODE_LCTRL:
    case SDL_SCANCODE_RCTRL:
        text("CTL");
        return label;
    case SDL_SCANCODE_LALT:
    case SDL_SCANCODE_RALT:
        text("ALT");
        return label;
    case SDL_SCANCODE_CAPSLOCK:
        text("CAP");
        return label;
    default:
        break;
    }
    // Otherwise the first letters and digits of what the player's keyboard
    // prints on the key (an AZERTY's A where a QWERTY has Q), or of its US
    // name when that has none (the AZERTY's &, whose key also says 1):
    // "Keypad 7" is 7, F10 is F10, up to three.
    const auto take = [&](std::string name) {
        if (name.rfind("Keypad ", 0) == 0)
            name = name.substr(7);
        size_t length = 0;
        for (const char c : name)
        {
            if (length < 3 && std::isalnum(static_cast<unsigned char>(c)))
                label.text[length++] = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        label.text[length] = '\0';
        return length > 0;
    };
    if (!take(SDL_GetKeyName(SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false))) &&
        !take(SDL_GetScancodeName(scancode)))
        text("?");
    return label;
}

bool xboxLike(SDL_GamepadType type)
{
    switch (type)
    {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
        return false;
    default:
        return true;
    }
}

// What a key says on its button: its letter on this keyboard's layout, or a short
// name; three characters at most, capitals and digits.
rg::buttons::KeyLabel keyLabelFor(SDL_Scancode scancode)
{
    const auto text = [](const char *name) {
        rg::buttons::KeyLabel label{};
        for (size_t from = 0, to = 0; name[from] != 0 && to + 1 < label.size(); ++from)
        {
            const unsigned char c = static_cast<unsigned char>(name[from]);
            if (c < 0x80u && std::isalnum(c))
            {
                label[to++] = static_cast<char>(std::toupper(c));
            }
        }
        return label;
    };
    switch (scancode)
    {
    case SDL_SCANCODE_LSHIFT:
        return text("LSH");
    case SDL_SCANCODE_RSHIFT:
        return text("RSH");
    case SDL_SCANCODE_LCTRL:
        return text("LCT");
    case SDL_SCANCODE_RCTRL:
        return text("RCT");
    case SDL_SCANCODE_SPACE:
        return text("SPC");
    case SDL_SCANCODE_ESCAPE:
        return text("ESC");
    case SDL_SCANCODE_RETURN:
        return text("ENT");
    default:
        return text(SDL_GetKeyName(SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false)));
    }
}

// Twice a second, the pictures for Cross, Circle, Square, Triangle, L1, R1,
// L2 and R2: each one's first binding on what the player last pressed, the
// keyboard and mouse or the controller driving the game, as that controller
// names it (a PlayStation or Nintendo pad keeps the game's). Before any
// press, the game's own: scripted runs with no controller keep their frames.
void updateButtonGlyphs(dq8::gfx::SdlGpuBackend &backend)
{
    static auto last = std::chrono::steady_clock::time_point{};
    const auto now = std::chrono::steady_clock::now();
    // Exploring or not: the field's menu button is Start's (modern_controls.h), shown at once.
    const bool field = rg::moderncontrols::fieldMenuOnStart();
    static bool shownField = false;
    if (now - last < std::chrono::milliseconds(500) && field == shownField)
        return;
    last = now;
    shownField = field;
    rg::buttons::Glyphs glyphs{};
    rg::buttons::KeyLabels labels{};
    const int prompts = g_buttonPrompts.load(std::memory_order_relaxed);
    using dq8::gfx::PadInput;
    constexpr PadInput kInputs[rg::buttons::kButtons] = {PadInput::Cross, PadInput::Circle, PadInput::Square,
                                                         PadInput::Triangle, PadInput::L1, PadInput::R1,
                                                         PadInput::L2, PadInput::R2};
    dq8::gfx::SdlPadInput &pad = backend.padInput();
    bool keyboard = prompts == 3;
    bool anyPad = false;
    if (prompts == 0)
    {
        for (const dq8::gfx::ControllerInfo &controller : pad.controllers())
        {
            anyPad = anyPad || controller.active;
        }
        keyboard = pad.lastDevice() == 1 || !anyPad;
    }
    static int shownChoice = -1;
    if (const int choice = (prompts & 7) | (keyboard ? 8 : 0) | (anyPad ? 16 : 0); choice != shownChoice)
    {
        shownChoice = choice;
        std::fprintf(stderr, "[rg] button prompts: setting %d, showing the %s, controller connected: %s\n", prompts,
                     keyboard ? "keyboard" : "controller", anyPad ? "yes" : "no");
    }
    if (keyboard)
    {
        for (size_t i = 0; i < rg::buttons::kButtons; ++i)
        {
            for (const dq8::gfx::PadBinding &binding : pad.config().slots(kInputs[i], true))
            {
                if (binding.kind == dq8::gfx::PadBinding::Kind::Key)
                {
                    glyphs[i] = rg::buttons::Glyph::Key;
                    labels[i] = keyLabelFor(static_cast<SDL_Scancode>(binding.code));
                    break;
                }
            }
        }
    }
    else if (prompts != 2)
    {
        bool active = false;
        SDL_GamepadType type = SDL_GAMEPAD_TYPE_UNKNOWN;
        for (const dq8::gfx::ControllerInfo &controller : pad.controllers())
        {
            if (controller.active)
            {
                active = true;
                type = controller.type;
                break;
            }
        }
        // Of several, the one last used, as in the launcher.
        if (active && g_menu)
        {
            type = g_menu->displayedControllerType();
        }
        // Always Xbox: with the keyboard or a PlayStation pad too, named as
        // an Xbox pad bound the same way.
        if (prompts == 1)
        {
            active = true;
            type = SDL_GAMEPAD_TYPE_XBOXONE;
        }
        if (active && xboxLike(type))
        {
            for (size_t i = 0; i < rg::buttons::kButtons; ++i)
            {
                for (const dq8::gfx::PadBinding &binding : pad.config().slots(kInputs[i], false))
                {
                    if (binding.bound())
                    {
                        glyphs[i] = glyphFor(binding, type, deck);
                        break;
                    }
                }
            }
        }
    }
    g_xboxPrompts.store(glyphs[4] == rg::buttons::Glyph::LB, std::memory_order_relaxed);
    // While exploring, Triangle's text is the menu's button: Start's.
    const auto firstKey = [&](PadInput input, rg::buttons::KeyLabel &label) {
        for (const dq8::gfx::PadBinding &binding : pad.config().slots(input, true))
        {
            if (binding.kind == dq8::gfx::PadBinding::Kind::Key)
            {
                label = keyLabelFor(static_cast<SDL_Scancode>(binding.code));
                return true;
            }
        }
        return false;
    };
    if (field)
    {
        if (glyphs[3] == rg::buttons::Glyph::Key)
        {
            firstKey(PadInput::Start, labels[3]);
        }
        else if (glyphs[3] != rg::buttons::Glyph::PlayStation)
        {
            glyphs[3] = rg::buttons::Glyph::Menu;
        }
    }
    rg::buttons::setGlyphs(glyphs, labels);
    // Start, Select, L3 and R3, which only the game's own pictures show (the pause's,
    // the battle's): a key, or an Xbox pad's Menu, View and sticks.
    constexpr std::pair<PadInput, int> kExtras[] = {{PadInput::Start, rg::buttons::art::kPromptStart},
                                                    {PadInput::Select, rg::buttons::art::kPromptSelect},
                                                    {PadInput::L3, rg::buttons::art::kPromptL3},
                                                    {PadInput::R3, rg::buttons::art::kPromptR3},
                                                    {PadInput::RightStickLeft, rg::buttons::art::kPromptRightStick},
                                                    {PadInput::Triangle, rg::buttons::art::kPromptTriangle}};
    const bool xbox = glyphs[0] != rg::buttons::Glyph::PlayStation && glyphs[0] != rg::buttons::Glyph::Key;
    for (const auto &[input, prompt] : kExtras)
    {
        rg::buttons::Glyph glyph = rg::buttons::Glyph::PlayStation;
        rg::buttons::KeyLabel label{};
        // The pause's Start is Select's while exploring.
        const PadInput shown = field && input == PadInput::Start ? PadInput::Select : input;
        if (keyboard)
        {
            if (firstKey(shown, label))
            {
                glyph = rg::buttons::Glyph::Key;
            }
        }
        else if (xbox)
        {
            // A: the prompt's own button; B: Select's View instead.
            glyph = shown != input ? rg::buttons::Glyph::B : rg::buttons::Glyph::A;
        }
        rg::buttons::art::setPromptLook(prompt, glyph, label);
    }
    rg::prompts::update(backend);
}

// What the menu's game options switch, and the game's Settings screen's
// pages of them too.
void applyGameOption(const std::string &key, bool on)
{
    rg::settingspages::noteOption(key, on);
    if (key == "sixty_fps")
        rg::timing::setSixtyFpsPreferred(on);
    else if (key == "widescreen")
        rg::widescreen::setEnabled(on);
    else if (key == "menus_standard")
        rg::widescreen::setMenusStandard(on);
    else if (key == "check_updates")
        rg::updates::setEnabled(on);
    else if (key == "watchdog")
        rg::watchdog::setEnabled(on);
    else if (key == "skip_opening")
        rg::opening::setSkip(on);
    else if (key == "instant_loading_recap")
        rg::loading::setInstantRecap(on);
    else if (key == "instant_text")
        rg::instanttext::setEnabled(on);
    else if (key == "challenges_any_level")
        rg::battlerates::setChallengesAnyLevel(on);
    else if (key == "insects_never_escape")
        rg::battlerates::setInsectsNeverEscape(on);
    else if (key == "skip_ability_scene")
        rg::skipabilityscene::setEnabled(on);
    else if (key == "achievements")
        rg::achievements::setEnabled(on);
    else if (key == "typeface_letters")
        rg::typeface::setEnabled(on);
    else if (key.rfind("texture_pack_", 0) == 0)
        rg::texturePack::setPackEnabled(key.substr(13), on);
    else if (key == "japanese_voices")
        rg::voicelanguage::setEnabled(on);
    else if (key == "save_anywhere")
        rg::saveanywhere::setEnabled(on);
    else if (key == "director_cut_balance")
        rg::dcbalance::setBalance(on);
    else if (key == "director_cut_enemies")
        rg::dcbalance::setEnemyBehavior(on);
    else if (key == "director_cut_party_ai")
        rg::dcbalance::setPartyAi(on);
    else if (key == "full_bag_to_storage")
        rg::inventory::setFullBagToStorage(on);
    else if (key == "bigger_bag")
        rg::inventory::setBiggerBag(on);
    else if (key == "dev_tools")
        rg::devtools::setEnabled(on);
    else if (key == "native_renderer")
        rg::nativerenderer::setPreferred(on);
    else if (key == "free_camera")
        rg::freecamera::setEnabled(on);
    else if (key == "fast_transporter")
        rg::quickscenes::setFastTransporter(on);
    else if (key == "keep_items")
        rg::keepitems::setEnabled(on);
    else if (key == "factory_autobuild")
        rg::factoryautobuild::setEnabled(on);
    else if (key == "menu_pages")
        rg::menurows::setEnabled(on);
    else if (key == "insect_care")
        rg::insectcare::setEnabled(on);
    else if (key == "battle_hints")
        rg::battlehints::setEnabled(on);
    else if (key == "distance_blur")
        rg::sceneblur::setDepthBlur(on);
    else if (key == "mouse_control")
        rg::mousecontrol::setEnabled(on);
    else if (key == rg::playstyle::logic::kAutosave)
        rg::transportersave::setEnabled(on);
    else if (key == "seamless_saving")
        rg::pcsaves::setEnabled(on);
    else if (key == "allies_keep_distance")
        rg::partytactics::setKeepDistance(on);
    else if (key == "full_action_gauge")
        rg::battlerates::setFullActionGauge(on);
    else if (key == "roaming")
        rg::roaming::setEnabled(on);
    else if (key == "more_combos")
        rg::comboroutes::setEnabled(on);
    else if (key == "lock_reticle")
        rg::lockon::setReticle(on);
    else if (key == "map_relief")
    {
        // The maps as one thing: the square corner map, the drawing, the icons, the marks
        // and the whole map shown; off, all the game's own.
        rg::squareminimap::setEnabled(on);
        rg::squareminimap::setRelief(on);
        rg::squareminimap::setReveal(on);
        rg::mapchests::setEnabled(on);
        rg::prompts::setMapIcons(on);
        rg::texturePack::setMapIcons(on);
    }
    else if (key == rg::playstyle::logic::kMenuHints)
        rg::menuequip::setHints(on);
    else if (key == rg::playstyle::logic::kModernCamera)
    {
        rg::cameraview::setModern(on);
        rg::cameraview::setLookUp(on);
    }
    else if (key == rg::playstyle::logic::kSprint)
        rg::fieldpace::setSprintEnabled(on);
    else if (key == rg::playstyle::logic::kMarkers)
    {
        rg::landingmarker::setObjectiveEnabled(on);
        rg::landingmarker::setEnabled(on);
    }
    else if (key == rg::playstyle::logic::kQuickMenus)
    {
        rg::menuequip::setQuickEquip(on);
        rg::menuequip::setFastMenus(on);
        rg::menuequip::setQuickItems(on);
        rg::itemsmenu::setEnabled(on);
    }
    else if (key == rg::playstyle::logic::kModernButtons)
        rg::moderncontrols::setEnabled(on);
    else if (key == rg::playstyle::logic::kAllies)
    {
        rg::allysense::setEnabled(on);
        rg::partytactics::setOrders(on);
    }
    else if (key == rg::playstyle::logic::kGun)
    {
        rg::gunreload::setEnabled(on);
        rg::gunreload::setSeparateGauge(on);
    }
    else if (key == "closer_switch")
        rg::lockon::setCloserSwitch(on);
    else if (key == "snappy_moves")
        rg::smoothmove::setSnappy(on);
    else if (key == "hit_stop")
        rg::battlefeel::setHitStop(on);
    else if (key == "rumble")
        rg::battlefeel::setRumble(on);
    else if (key == "sword_gun_chain")
        rg::battlefeel::setChaining(on);
    else if (key == "auto_relock")
        rg::lockon::setAutoRelock(on);
    else if (key == "smooth_turning")
        rg::smoothmove::setSmoothTurning(on);
    else if (key == "always_drop")
        rg::battlerates::setAlwaysDrop(on);
    else if (key == rg::controlguide::logic::kFieldKey)
        rg::landingmarker::setFieldGuideEnabled(on);
    else if (key == rg::controlguide::logic::kBattleKey)
        rg::landingmarker::setBattleGuideEnabled(on);
}

// Play Style as last applied, and one chosen since (-1 none). The first is the saved one
// at the start: its settings are saved as well, so nothing is set over them.
int g_playStyle = -1;
int g_styleChosen = -1;

void applyGameNumber(const std::string &key, int value)
{
    rg::settingspages::noteNumber(key, value);
    if (key == rg::playstyle::logic::kKey)
    {
        if (g_playStyle >= 0 && g_playStyle != value)
            g_styleChosen = value;
        g_playStyle = value;
    }
    if (key == "field_of_view")
        rg::cameraview::setFieldOfView(value);
    else if (key == "camera_distance")
        rg::cameraview::setDistance(value);
    else if (key == "mouse_sensitivity")
        rg::mousecamera::setSensitivity(value);
    else if (key == "draw_distance")
        rg::drawdistance::setPercent(value);
    else if (key == "minimap_size")
        rg::hudsize::setMinimapSize(value);
    else if (key == "compass_size")
        rg::hudsize::setCompassSize(value);
    else if (key == "encounter_rate")
        rg::battlerates::setEncounterRate(value);
    else if (key == "challenge_chance")
        rg::battlerates::setChallengeChance(value);
    else if (key == "battle_experience")
        rg::battlerates::setExperience(value);
    else if (key == "battle_money")
        rg::battlerates::setMoney(value);
    else if (key == "item_drops")
        rg::battlerates::setItemDrops(value);
    else if (key == "weapon_growth")
        rg::battlerates::setWeaponGrowth(value);
    else if (key == "shop_prices")
        rg::shopprices::setPercent(value);
    else if (key == "action_gauge")
        rg::battlerates::setActionGauge(value);
    else if (key == "challenge_chance")
        rg::battlerates::setChallengeChance(value);
    else if (key == "drop_amount")
        rg::battlerates::setDropAmount(value);
    else if (key == "walk_mode")
        rg::fieldpace::setWalkToggles(value == 1);
    else if (key == "mouse_speed")
        rg::mousecontrol::setSpeed(value);
    else if (key == "input_prompts")
        g_buttonPrompts.store(std::clamp(value, 0, 3), std::memory_order_relaxed);
    else if (key == "text_language")
        rg::textlanguage::setPreferred(value);
}

// The settings a chosen Play Style changes, through the menu, which keeps them.
void followPlayStyle(dq8::ui::Overlay &menu)
{
    namespace style = rg::playstyle::logic;
    if (g_styleChosen < 0)
        return;
    const int chosen = std::exchange(g_styleChosen, -1);
    const std::filesystem::path file =
        std::filesystem::path(dq8::ui::defaultSettingsPath()).parent_path() / "modern-settings.txt";
    style::Values kept;
    if (chosen == style::kClassic)
    {
        for (const style::Setting &setting : style::kSettings)
            kept[setting.key] = menu.settingValue(setting.key);
        std::ofstream out(file, std::ios::binary);
        out << style::written(kept);
        if (!out)
            std::fprintf(stderr, "[rg] play style: could not keep the Modern settings in %s\n", file.string().c_str());
    }
    else if (std::ifstream in(file, std::ios::binary); in)
    {
        std::ostringstream text;
        text << in.rdbuf();
        kept = style::parsed(text.str());
    }
    for (const style::Setting &setting : style::kSettings)
    {
        const int value = style::wanted(setting, chosen, kept);
        if (menu.settingValue(setting.key) != value)
            menu.setSettingValue(setting.key, value);
    }
    std::printf("[rg] play style: %s\n", chosen == style::kClassic ? "Classic" : "Modern");
}

// F9 and F10 presses, counted as SDL queues their key-down events. pump()
// read the keyboard state once a presented frame, and a quick tap between two
// of them went unseen, most of all in a drop, when frames are long: the
// player's marks of 2026-10-20 never reached the log.
std::atomic<unsigned> g_f9Presses{0u};
std::atomic<unsigned> g_f10Presses{0u};
std::atomic<unsigned> g_f7Presses{0u};
std::atomic<unsigned> g_f8Presses{0u};
// F6 turns the free camera on or off.
std::atomic<unsigned> g_f6Presses{0u};
// F5 drops a glitch mark in the watchdog report.
std::atomic<unsigned> g_f5Presses{0u};
// The longest gap between two pump() calls since the stats line last printed
// it. The presenter loop calls pump several times a frame, so this is not the
// frame time (the backend's "longest frame" is) but the longest the main
// thread was held up: by a wait for the GS, a present, a load.
std::atomic<int64_t> g_longestPumpGapNanos{0};

std::string mainStallReport()
{
    const int64_t longest = g_longestPumpGapNanos.exchange(0, std::memory_order_relaxed);
    char text[48];
    std::snprintf(text, sizeof(text), " | main stall %.1f ms", static_cast<double>(longest) / 1e6);
    return text;
}

bool SDLCALL countMarkKeys(void *, SDL_Event *event)
{
    if (event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat)
    {
        if (event->key.scancode == SDL_SCANCODE_F9)
        {
            g_f9Presses.fetch_add(1u, std::memory_order_relaxed);
        }
        else if (event->key.scancode == SDL_SCANCODE_F10)
        {
            g_f10Presses.fetch_add(1u, std::memory_order_relaxed);
        }
        else if (event->key.scancode == SDL_SCANCODE_F7)
        {
            g_f7Presses.fetch_add(1u, std::memory_order_relaxed);
        }
        else if (event->key.scancode == SDL_SCANCODE_F8)
        {
            g_f8Presses.fetch_add(1u, std::memory_order_relaxed);
        }
        else if (event->key.scancode == SDL_SCANCODE_F6 && !(g_menu && g_menu->capturingBinding()))
        {
            // Not while the menu waits for a key to bind, which F6 is not
            // (ui_overlay.cpp's reservedKey).
            g_f6Presses.fetch_add(1u, std::memory_order_relaxed);
        }
        else if (event->key.scancode == SDL_SCANCODE_F5 && !(g_menu && g_menu->capturingBinding()))
        {
            g_f5Presses.fetch_add(1u, std::memory_order_relaxed);
        }
    }
    return true;
}

// Start and Select together open the launcher, and a thumb is seldom on both in the same
// instant: a controller's first of the two waits a moment for the other, so that opening the
// launcher doesn't open the game's menu or its map as well. Let go meanwhile, it counts as a tap.
void holdMenuPair(dq8::gfx::SdlGpuBackend &backend, uint32_t &held, uint32_t &pressed)
{
    using Clock = std::chrono::steady_clock;
    constexpr auto kWait = std::chrono::milliseconds(120);
    struct Button
    {
        uint32_t bit; // the PS2 pad's own
        bool waiting = false, down = false;
        Clock::time_point since{};
    };
    static Button buttons[] = {{0x0008u}, {0x0001u}}; // Start, Select
    bool pad = g_menu && g_menu->padInUse();
    for (const auto &controller : backend.padInput().controllers())
    {
        SDL_Gamepad *gamepad = SDL_GetGamepadFromID(controller.id);
        pad = pad || (gamepad && (SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_START) ||
                                  SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_BACK)));
    }
    const bool menu = g_menu && g_menu->capturesInput();
    const auto now = Clock::now();
    for (Button &button : buttons)
    {
        const uint32_t bit = button.bit;
        const bool down = (held & bit) != 0u, tapped = (pressed & bit) != 0u;
        if (menu)
        {
            button.waiting = false;
        }
        else if (!button.waiting && pad && (tapped || (down && !button.down)))
        {
            button.waiting = true;
            button.since = now;
        }
        button.down = down;
        if (!button.waiting)
        {
            continue;
        }
        held &= ~bit;
        pressed &= ~bit;
        if (now - button.since >= kWait)
        {
            button.waiting = false;
            pressed |= bit;
            held |= down ? bit : 0u;
        }
    }
}

// DQ8_GFX_SCREENSHOT_DIR/_EVERY for the native present, as the GS's latch
// writes them: frame_<guest vsync>.ppm.
void writeNativeScreenshot(const PresentationFrame &frame)
{
    static const char *directory = std::getenv("DQ8_GFX_SCREENSHOT_DIR");
    static const uint64_t every = [] {
        const char *value = std::getenv("DQ8_GFX_SCREENSHOT_EVERY");
        const long long parsed = value ? std::atoll(value) : 0;
        return parsed > 0 ? static_cast<uint64_t>(parsed) : 60ull;
    }();
    if (!directory || !*directory || frame.width == 0u || frame.height == 0u)
        return;
    const uint32_t pitch = frame.rowPitchBytes ? frame.rowPitchBytes : frame.width * 4u;
    if (frame.pixels.size() < static_cast<size_t>(pitch) * frame.height)
        return;
    const uint64_t tick = ps2PadCurrentGuestFrame();
    static uint64_t lastWritten = UINT64_MAX;
    if (lastWritten != UINT64_MAX && tick < lastWritten + every)
        return;
    lastWritten = tick;
    char path[512];
    std::snprintf(path, sizeof(path), "%s/frame_%06llu.ppm", directory, static_cast<unsigned long long>(tick));
    FILE *out = std::fopen(path, "wb");
    if (!out)
        return;
    std::fprintf(out, "P6\n%u %u\n255\n", frame.width, frame.height);
    std::vector<uint8_t> rgb(static_cast<size_t>(frame.width) * 3u);
    for (uint32_t y = 0; y < frame.height; ++y)
    {
        const uint8_t *row = frame.pixels.data() + static_cast<size_t>(y) * pitch;
        for (uint32_t x = 0; x < frame.width; ++x)
            std::memcpy(rgb.data() + x * 3u, row + x * 4u, 3u);
        std::fwrite(rgb.data(), 1, rgb.size(), out);
    }
    std::fclose(out);
}

// The runtime's host present hook (ps2_host_present.h), on every pass of the
// presenter loop; newTick at a new guest vsync.
//
// On the GS display (the default), a flip that landed after the presenter's
// look at a tick is shown at once instead of at the next tick
// (flip_pacing.h, showLateFlip); at a tick the runtime's latch shows it.
//
// Under the native pipeline, step 7d of docs/NATIVE-PIPELINE.md: the
// presenting thread shows the frame each flip closed (flip_pacing.cpp
// pushes its Present record) through the backend's native present, in place
// of the GS's display (PMODE/DISPFB). It also answers the game's colour
// reads, which wait on the game's thread beside it. Without a flip for
// 200 ms (the game is not drawing frames of its own) the last frame is shown
// at every vsync, so the window and the menu keep up.
bool presentHook(void *userData, bool newTick)
{
    if (!dq8::gfx::native::enabled())
        return rg::graphics::showLateFlip(newTick);
    auto *backend = static_cast<dq8::gfx::SdlGpuBackend *>(userData);
    backend->serveNativeReads();
    // A flip returns from its vsync wait at the same tick this thread sees,
    // so looking only at the tick loses the race about one frame in nine on
    // the Steam Deck: the flip lands a moment later, waits for the next tick
    // and is replaced there, unseen. A flip is shown as soon as it lands, on
    // any pass of the presenter loop. RG_NATIVE_PRESENT_TICK=1 goes back to
    // the tick.
    static const bool onlyAtTick = [] {
        const char *value = std::getenv("RG_NATIVE_PRESENT_TICK");
        return value && *value && *value != '0';
    }();
    if (onlyAtTick && !newTick)
        return true;
    using Clock = std::chrono::steady_clock;
    static uint64_t shownFlip = 0u;
    static Clock::time_point flipAt{};
    const uint64_t flips = rg::graphics::guestFlips();
    const Clock::time_point now = Clock::now();
    if (flips != shownFlip)
    {
        shownFlip = flips;
        flipAt = now;
        dq8::gfx::notePresentationFlip(rg::graphics::lastFlipTime(), now);
    }
    // Between ticks only a new flip is shown; at a tick, a paused game's
    // last frame is shown again after 200 ms, as before.
    else if (!newTick || now - flipAt < std::chrono::milliseconds(200))
        return true;
    const PresentationFrame frame = backend->presentNativeFrame();
    if (frame.mode == GSPresentationMode::HostPixels)
        writeNativeScreenshot(frame);
    return true;
}

// Called once per frame by the runtime when the backend owns the window:
// services SDL events (the menu takes its own first) and hands the host pad
// to the runtime.
bool pump(void *userData)
{
    auto *backend = static_cast<dq8::gfx::SdlGpuBackend *>(userData);
    debug::notePresenterLoop();
    debug::renderdocTick();
    static const bool watching = SDL_AddEventWatch(&countMarkKeys, nullptr);
    (void)watching;
    {
        static auto previous = std::chrono::steady_clock::now();
        const auto now = std::chrono::steady_clock::now();
        const int64_t gap = std::chrono::duration_cast<std::chrono::nanoseconds>(now - previous).count();
        previous = now;
        int64_t longest = g_longestPumpGapNanos.load(std::memory_order_relaxed);
        while (gap > longest &&
               !g_longestPumpGapNanos.compare_exchange_weak(longest, gap, std::memory_order_relaxed))
        {
        }
    }
    // In the game's menus the right click and Esc (on Triangle) go back and
    // the wheel moves up and down; in play Esc opens the menu. Before the
    // events are read.
    backend->padInput().setInMenus(g_runtime != nullptr &&
                                     rg::mousecamera::inGameMenu(g_runtime->memory().getRDRAM()));
    if (!backend->pumpEvents())
    {
        return false;
    }
    // A step above other programs while the window has the focus (Windows).
    rg::priority::update((SDL_GetWindowFlags(backend->window()) & SDL_WINDOW_INPUT_FOCUS) != 0);
    updateButtonGlyphs(*backend);
    rg::mousecontrol::update(*backend, g_menu && g_menu->capturesInput());
    // The shape the picture takes with Widescreen on, for the game's camera:
    // under Auto the window's.
    int windowWidth = 0, windowHeight = 0;
    if (SDL_GetWindowSizeInPixels(backend->window(), &windowWidth, &windowHeight) && windowWidth > 0 &&
        windowHeight > 0)
    {
        rg::widescreen::setAspect(static_cast<float>(dq8::gfx::sdlGpuDisplayAspect(
            backend->displayOptions(), 512u, 448u, static_cast<uint32_t>(windowWidth),
            static_cast<uint32_t>(windowHeight), 1)));
        // The shape shown now, wide or not, for the letters' "+": a frame
        // pixel's, its 2D stretched with the picture.
        rg::typeface::setPixelShape(dq8::gfx::sdlGpuDisplayAspect(backend->displayOptions(), 512u, 448u,
                                                                  static_cast<uint32_t>(windowWidth),
                                                                  static_cast<uint32_t>(windowHeight),
                                                                  rg::widescreen::wide() ? 1 : 0) *
                                    448.0 / 512.0);
    }
    // The menu has F11 and Alt+Enter; without it, F11 still toggles.
    static bool f11WasDown = false;
    const bool f11Down = !g_hasMenu && SDL_GetKeyboardState(nullptr)[SDL_SCANCODE_F11];
    if (f11Down && !f11WasDown)
    {
        SDL_Window *window = backend->window();
        SDL_SetWindowFullscreen(window, (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) == 0);
    }
    f11WasDown = f11Down;
    // F9 writes "[mark] N s" to the log: pressed when a drop is felt, it
    // puts the moment next to the [gfx] lines of that second.
    static const auto markStart = std::chrono::steady_clock::now();
    for (unsigned n = g_f9Presses.exchange(0u, std::memory_order_relaxed); n > 0u; --n)
    {
        // On stderr with the stats lines, so a mark cannot cut one in two.
        std::fprintf(stderr, "[mark] %.1f s\n",
                     std::chrono::duration<double>(std::chrono::steady_clock::now() - markStart).count());
        // With the profile launcher, the mark also opens a profile window.
        debug::requestProfileWindow();
    }
    // F7 logs the next GS frame with RG_GS_CAPTURE (debug\Dorgenark-capture.bat).
    for (unsigned n = g_f7Presses.exchange(0u, std::memory_order_relaxed); n > 0u; --n)
    {
        std::fprintf(stderr, "[mark] F7: frame capture requested\n");
        rg::landingmarker::showNote("Frame saved (F7)", 2.0f);
        debug::requestFrameCapture();
        rg::timing::requestStateReport();
    }
    // F8 under RenderDoc (Capture-Run.bat): the next frame is captured, every
    // GPU step of it, for timing offline. Without RenderDoc, nothing.
    if (g_f8Presses.exchange(0u, std::memory_order_relaxed) != 0u && debug::renderdocCaptureNow())
    {
        rg::landingmarker::showNote("Frame captured (F8)", 2.0f);
    }
    // F10 writes the stall watchdog's report now (the guest threads, their
    // waits, the host stacks), for a freeze that keeps flipping.
    if (g_f10Presses.exchange(0u, std::memory_order_relaxed) != 0u)
    {
        std::fprintf(stderr, "[mark] F10: stall report requested\n");
        debug::requestStallReport();
    }
    // F5 drops a glitch mark in the watchdog's report (time, place, what is on screen),
    // with a screenshot as F12 takes, and a line in the log next to the [gfx] lines.
    for (unsigned n = g_f5Presses.exchange(0u, std::memory_order_relaxed); n > 0u; --n)
    {
        if (rg::watchdog::markGlitch(g_menu != nullptr))
        {
            std::fprintf(stderr, "[mark] F5: glitch marked\n");
            if (g_menu)
            {
                g_menu->takeScreenshot(false);
            }
            rg::landingmarker::showNote("Glitch marked (F5)", 2.0f);
        }
        else
        {
            rg::landingmarker::showNote("The watchdog is off: F5 marks nothing", 2.0f);
        }
    }
    if (g_f6Presses.exchange(0u, std::memory_order_relaxed) % 2u != 0u)
    {
        rg::freecamera::setEnabled(!rg::freecamera::enabled());
    }
    if (g_f8Presses.exchange(0u, std::memory_order_relaxed) % 2u != 0u && !boundToPad(padConfig, SDL_SCANCODE_F8))
    {
        toggleTypefaceLetters();
    }
    // Changes made on the game's Settings screen (its pages are there with
    // the menu alone), kept as the menu's own.
    for (rg::settingspages::Change change; g_menu && rg::settingspages::takeChange(change);)
    {
        g_menu->setSettingValue(change.key, change.value);
        // As it took it: a kind of VSync this PC lacks is passed over.
        rg::settingspages::noteNumber(change.key, g_menu->settingValue(change.key));
    }
    if (g_menu)
        followPlayStyle(*g_menu);
    // The overlay's own settings (the window, the picture, the sound), which the pages show
    // too, as the launcher, a key or the window's frame left them.
    if (g_menu)
    {
        static std::map<std::string, int> was;
        for (const auto &[key, setting] : dq8::ui::Overlay::ownSettings())
        {
            const int value = setting.get(*g_menu);
            const auto [at, fresh] = was.try_emplace(key, value);
            if (fresh || at->second != value)
            {
                at->second = value;
                rg::settingspages::noteNumber(key, value);
            }
        }
    }
    followQuickScenes();
    // RetroAchievements: the achievements checked against the game's memory,
    // and what they have to say as toasts.
    rg::achievements::frame(g_runtime->memory().getRDRAM(), g_runtime->eeScheduler().currentVSyncTick());
    for (rg::achievements::Toast toast; g_menu && rg::achievements::takeToast(toast);)
    {
        std::string text = toast.text;
        if (const size_t at = text.find("%s"); at != std::string::npos)
            text.replace(at, 2, toast.arg);
        g_menu->notify(text, toast.earned ? dq8::ui::Icon::Check : dq8::ui::Icon::Info, toast.earned ? 6.0 : 4.0);
    }
    // The free camera turned on or off, by F6, either menu or Start: a toast.
    static bool freeCameraWas = false;
    if (const bool freeCamera = rg::freecamera::enabled(); freeCamera != freeCameraWas)
    {
        freeCameraWas = freeCamera;
        if (g_menu)
        {
            g_menu->notify(freeCamera ? "Free camera on: Start or F6 to leave" : "Free camera off",
                           dq8::ui::Icon::Camera);
        }
    }
    // Items the bag had no room for, sent to the storage.
    if (const unsigned sent = rg::inventory::takeSentToStorage(); sent != 0u && g_menu)
    {
        g_menu->notify(sent == 1u ? "The bag is full: the item went to the transporter's item storage"
                                  : "The bag is full: " + std::to_string(sent) +
                                        " items went to the transporter's item storage",
                       dq8::ui::Icon::Info);
    }
    // A newer release found by the check of this run: a toast, once.
    static bool releaseTold = false;
    static auto releaseAsked = std::chrono::steady_clock::time_point{};
    if (!releaseTold && g_menu && std::chrono::steady_clock::now() - releaseAsked > std::chrono::seconds(1))
    {
        releaseAsked = std::chrono::steady_clock::now();
        if (const rg::updates::Release newer = rg::updates::newer(); !newer.version.empty())
        {
            releaseTold = true;
            g_menu->notify("Version " + newer.version + " is out: see System > About in the settings (F1)", dq8::ui::Icon::Info,
                           10.0);
        }
    }
    uint32_t held = 0u, pressed = 0u, sticks = 0u;
    backend->hostPadState(held, pressed, sticks);
    holdMenuPair(*backend, held, pressed);
    ps2PadPublishHostState(held, pressed, rg::pad::shapeSticks(sticks));
    return true;
}

// The saved window size, or 80% of the display's height at 4:3, the shape
// the game is shown at, so the picture fills it.
std::pair<uint32_t, uint32_t> initialWindowSize(const dq8::ui::Settings &settings)
{
    if (settings.windowWidth >= 320 && settings.windowHeight >= 240)
    {
        return {static_cast<uint32_t>(settings.windowWidth), static_cast<uint32_t>(settings.windowHeight)};
    }
    SDL_Rect usable{0, 0, 1280, 960};
    SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable);
    const uint32_t height = static_cast<uint32_t>(std::max(448.0f, static_cast<float>(usable.h) * 0.8f));
    return {height * 4u / 3u, height};
}

// The image the menu's Display > Borders > Image shows beside a 4:3 picture:
// the first PNG, JPG, BMP or TGA by name in borders\ (beside the disc
// folder, in the game's working directory). It is read each time that
// choice is made, so an image put there while the game runs is taken by
// choosing it again.
bool loadBorderImage(uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba)
{
    std::vector<std::filesystem::path> images;
    std::error_code error;
    for (const auto &entry : std::filesystem::directory_iterator("borders", error))
    {
        std::string extension = entry.path().extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (entry.is_regular_file(error) && (extension == ".png" || extension == ".jpg" || extension == ".jpeg" ||
                                             extension == ".bmp" || extension == ".tga"))
        {
            images.push_back(entry.path());
        }
    }
    std::sort(images.begin(), images.end());
    for (const std::filesystem::path &path : images)
    {
        int w = 0, h = 0, channels = 0;
        if (unsigned char *pixels = stbi_load(path.string().c_str(), &w, &h, &channels, 4))
        {
            width = static_cast<uint32_t>(w);
            height = static_cast<uint32_t>(h);
            rgba.assign(pixels, pixels + static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
            stbi_image_free(pixels);
            std::printf("[rg] sides: %s, %dx%d\n", path.string().c_str(), w, h);
            return true;
        }
        std::fprintf(stderr, "[rg] sides: could not read %s\n", path.string().c_str());
    }
    std::fprintf(stderr, "[rg] sides: no image in borders\\, the blurred picture instead\n");
    return false;
}

// The saved place and maximized state. A place whose top edge is on no
// display now (one unplugged since) opens centred instead.
dq8::gfx::SdlGpuWindowPlacement initialWindowPlacement(const dq8::ui::Settings &settings)
{
    dq8::gfx::SdlGpuWindowPlacement placement;
    placement.maximized = settings.maximized;
    if (!settings.windowPlaced)
    {
        return placement;
    }
    const SDL_Point titleBar{settings.windowX + 64, settings.windowY};
    int count = 0;
    if (SDL_DisplayID *displays = SDL_GetDisplays(&count))
    {
        for (int index = 0; index < count && !placement.placed; ++index)
        {
            SDL_Rect bounds{};
            placement.placed = SDL_GetDisplayBounds(displays[index], &bounds) && SDL_PointInRect(&titleBar, &bounds);
        }
        SDL_free(displays);
    }
    placement.x = settings.windowX;
    placement.y = settings.windowY;
    return placement;
}

// DQ8-Recompiled's in-game menu over the window: display, sound, controls
// and the frame-rate counter (thirdparty/dq8-gfx/src/ui). What it asks of
// the game goes through HostServices.
std::unique_ptr<dq8::ui::Overlay> createMenu(PS2Runtime &runtime, dq8::gfx::SdlGpuBackend &backend,
                                             dq8::ui::Settings settings, const std::string &settingsPath)
{
    dq8::ui::HostServices host;
    host.name = rg::kName;
    host.logo.assign(std::begin(rg::kLogoPng), std::end(rg::kLogoPng));
    host.version = RG_APP_VERSION " Beta";
    host.revision = RG_REVISION;
    host.steamDeck = onSteamDeck();
    // The game's own keys (countMarkKeys), kept out of Controls: F6 and F8
    // listed beside the menu's in the Shortcuts window; the diagnostics keys,
    // which act in every run, not.
    host.gameShortcuts = {{SDL_SCANCODE_F6, "Free camera"},
                          {SDL_SCANCODE_F8, "Typeface letters"},
                          {SDL_SCANCODE_F7, "Frame capture and state report", false},
                          {SDL_SCANCODE_F9, "A mark in the log", false},
                          {SDL_SCANCODE_F10, "Stall report", false}};
    // RG_MUTE=1 keeps the game silent whatever the menu's volume says.
    const bool mute = env("RG_MUTE", "0") != "0";
    host.setVolume = [mute](float volume) { ps2_native_iop::setVolume(mute ? 0.0f : volume); };
    // The sound driver runs in step with the audio device, so stopping the
    // device stops the IOP along with the EE's clock.
    host.setPaused = [&runtime](bool paused) {
        g_hostPaused.store(paused, std::memory_order_relaxed);
        runtime.eeScheduler().setHostPaused(paused);
        ps2_native_iop::setPaused(paused);
    };
    g_runtime = &runtime;
    host.setSpeed = [](double speed) {
        g_menuSpeed = speed;
        applySpeed();
    };
    // RG_SPEED=N[@READ][,N@READ...]: the game's speed, as the menu's
    // fast-forward (0 unpaced), from the start or from that pad read on, for
    // scripted runs whose window is hidden and so never runs the menu; a list
    // changes it again at later reads (0@8600,1@54000: unpaced through a long
    // stretch of scenes, then back to normal for what is measured). A
    // scripted walk keeps to its timing only at the speed it was written for:
    // start it once the input is done. A list that does not parse, or whose
    // reads do not grow, is refused whole, not taken as unpaced.
    if (const std::string speed = env("RG_SPEED", ""); !speed.empty())
    {
        std::vector<ScriptedSpeed> steps;
        const char *text = speed.c_str();
        bool ok = true;
        for (;;)
        {
            char *end = nullptr;
            const double value = std::strtod(text, &end);
            // Finite: "inf" or an overflow such as 1e999 would run unpaced.
            ok = end != text && std::isfinite(value) && value >= 0.0;
            uint64_t from = 0u;
            if (ok && *end == '@')
            {
                const char *digits = end + 1;
                ok = *digits >= '0' && *digits <= '9';
                errno = 0;
                from = std::strtoull(digits, &end, 10);
                // A read past 2^64 would come back as the largest one.
                ok = ok && errno != ERANGE;
            }
            ok = ok && (*end == '\0' || *end == ',') && (steps.empty() || from > steps.back().from);
            if (!ok)
                break;
            steps.push_back({value, from});
            if (*end == '\0')
                break;
            text = end + 1;
        }
        if (ok)
        {
            g_scriptedSpeeds = std::move(steps);
            for (const ScriptedSpeed &step : g_scriptedSpeeds)
                std::fprintf(stderr, "[speed] RG_SPEED: %g%s from pad read %llu\n", step.value,
                             step.value == 0.0 ? " (unpaced)" : "", (unsigned long long)step.from);
        }
        else
            std::fprintf(stderr,
                         "[speed] RG_SPEED=\"%s\" ignored: N or N@READ, or a list of them by growing reads, "
                         "N >= 0 (0 unpaced)\n",
                         speed.c_str());
    }
    // The game's flips: frames it finished, not presents, which go on while
    // it is paused.
    host.completedRenders = [] { return guestFlips(); };
    host.guestFrame = [] { return ps2PadCurrentGuestFrame(); };
    // The game's own switches, on the menu's Game page, in its sections.
    // Numbers against the game's own (100) show as multipliers, 1.0x.
    constexpr const char *kTimes = dq8::ui::kMultiplierFormat;
    host.gameOptions = {
        {"sixty_fps", "60 frames per second",
         "The game runs at 60 frames a second instead of its own 30, its logic still at the PS2's pace; movies, "
         "the loading screen and the Factory keep 30. Takes effect the next time the game starts.",
         true, 0, 0, 0, "", 1, true, true},
        {"widescreen", "Widescreen",
         "The game draws a wider view, and the HUD over the scene and the movies fit it; with Display > Aspect "
         "ratio on Auto the picture fills the window, whatever its shape, once a game is loaded.",
         true},
        {"field_of_view", "Field of view",
         "How wide the camera sees, in degrees (the game's is 52). Scenes keep their own camera.",
         false, 40, 90, 52, "%d degrees", 2},
        {"draw_distance", "Draw distance",
         "How far scenery and objects are drawn (1.0x is the game's). Applies from the next map.",
         false, 100, 400, 100, kTimes, 25},
        {"distance_blur", "Distance blur",
         "The game's depth of field: what is far from the camera is drawn from a half-size copy of the frame, "
         "so distant scenery and people look soft, as on the PS2. Off keeps them as sharp as the rest.",
         true},
        {"minimap_size", "Minimap size",
         "The map in the field's corner, against the game's size (1.0x), smaller toward its corner. The "
         "transporter menu's map stays as it is.",
         false, 50, 100, 100, kTimes, 5},
        {rg::playstyle::logic::kKey, "Play Style",
         "Modern: everything this version adds. Classic: the maps, camera, controls, movement and battles of the "
         "PS2 game. Choosing Modern again brings your own settings back.",
         false, 0, 1, 0, "", 1, true, false, "", {"Modern", "Classic"}},
        {"map_relief", "New maps",
         "The redesigned maps, with their icons, chests and the people you have met. Off: the game's own maps.", true},
        {rg::playstyle::logic::kMenuHints, "Button hints in menus",
         "The buttons shown in the Items, Item Storage and Allies menus. Off: the buttons still work.", true},
        {rg::playstyle::logic::kModernButtons, "Modern buttons",
         "While exploring, Start opens the menu, Triangle the map and Select pauses. Off: the game's own buttons.", true},
        {rg::playstyle::logic::kModernCamera, "Modern camera",
         "The camera stays where you turn it and can look up from the ground. Off: the game's, which swings round "
         "behind the leader.", true},
        {rg::playstyle::logic::kSprint, "Sprint and walk",
         "R2 sprints, and L2 walks. Off: the game's own running, by how far the stick is pushed.", true},
        {rg::playstyle::logic::kMarkers, "Field markers",
         "An arrow and a distance to where the story goes, and a mark where a jump will land.", true},
        {rg::playstyle::logic::kQuickMenus, "Quick menus",
         "Menus move twice as fast, equipment opens at its list, and many items can be marked and moved at once.", true},
        {rg::playstyle::logic::kAllies, "Smarter allies",
         "Orders while Guard is held, and allies that look for what gets through a shield.", true},
        {rg::playstyle::logic::kGun, "Easier guns",
         "Guns reload faster and do not use the Action Gauge.", true},
        {rg::playstyle::logic::kAutosave, "Transporter autosave",
         "Stepping on a transporter saves to the Autosave file.", true},
        {"compass_size", "Compass size",
         "The compass in the field's corner, against the game's size (1.0x), smaller toward its corner.", false, 50,
         100, 100, kTimes, 5},
        {rg::controlguide::logic::kFieldKey, "Control guide while exploring",
         "The list of what the buttons do (Talk, Jump, Sprint, ...) in the top right corner while you explore. "
         "Off: hidden, and the minimap, the compass and the rest stay.",
         rg::controlguide::logic::kDefaultOn},
        {rg::controlguide::logic::kBattleKey, "Control guide in battle",
         "The list of what the buttons do (Attack, Guard, Lock On, ...) in the top right corner in battle. Off: "
         "hidden, and the rest of the battle screen stays.",
         rg::controlguide::logic::kDefaultOn},
        {"input_prompts", "Button prompts",
         "The buttons shown in the game's text. Automatic: whatever you used last. Your keyboard's keys as they are "
         "bound in Controls, or a controller's: an Xbox controller's A, B, X, Y, LB, RB, LT and RT, and the "
         "PlayStation's with a PlayStation or Nintendo controller. Xbox, PlayStation and Keyboard: always those.",
         false, 0, 3, 0, "", 1, true, false, "", {"Automatic", "Xbox", "PlayStation", "Keyboard"}},
        {"mouse_control", "Mouse control",
         "In the field and in battle the mouse turns the camera, left click attacks and talks, right click fires "
         "the gun and the middle button jumps. In menus the pointer moves the cursor, left click confirms, right "
         "click goes back and the wheel turns pages.",
         true},
        {"mouse_speed", "Mouse speed",
         "How fast the mouse turns the camera.",
         false, 25, 300, 100, "%d%%", 25},
        {"camera_distance", "Camera distance",
         "How far the camera stays from the party, against the game's (1.0x).",
         false, 70, 160, 100, kTimes, 5},
        {"walk_mode", "L2 walk",
         "In the field the party's leader runs at any tilt of the stick, and walks only with L2: while it is held "
         "(Hold), or from one press of it to the next (Toggle). The keyboard's L2 is Left Shift. Nothing changes "
         "in battle.",
         false, 0, 1, 0, "", 1, true, false, "", {"Hold", "Toggle"}},
        {"roaming", "Roaming encounters",
         "No random battles: dark red presences drift through the areas where battles happen, and close in when "
         "you come near. Touch one and its battle starts where you stand; keep away and it leaves you be. Off: "
         "random battles, as in the game.",
         false},
        {"more_combos", "More combos, quicker attacks",
         "Attacks wind up faster and let you move, jump or attack again sooner; the blows themselves are the "
         "game's. Extra routes through each fighter's own close-range attacks, whatever the weapon: mid-string, attack "
         "with the stick toward the target to dash in (the string then carries on from its middle), or away from "
         "it for a heavy finisher; jump right as the string's last hit lands to go straight into the air "
         "attacks. Takes effect from the next area loaded.",
         true},
        {"lock_reticle", "New lock-on marker",
         "In battle a red ring closes in on the enemy you lock on to and stays round it, in place of the game's "
         "spinning marker. Off: the game's marker.",
         true},
        {"closer_switch", "Lock on to a nearer enemy",
         "In battle, while locked on, the lock moves to another enemy that is clearly nearer (a good deal "
         "closer, for a moment), never back and forth. Off: the lock stays until you change it.",
         true},
        {"snappy_moves", "Snappier movement",
         "The leader moves the moment you push the stick and stops as soon as you let go, with starts, "
         "stops and pace changes blending faster, exploring and in battle. Jumps rise in an arc and fall "
         "back without floating at the top: same height and reach, and a running jump keeps its speed. Off: the game's own.",
         true},
        {"hit_stop", "Hit impact",
         "A blow that lands freezes the fight for a split second, the leader's own hits and the hits taken: "
         "attacks feel heavier.",
         true},
        {"rumble", "Controller rumble",
         "The controller vibrates where the game shakes the PS2's pad (hits, blasts), if the game's own "
         "Vibration option is on.",
         true},
        {"sword_gun_chain", "Sword into gun",
         "In battle the gun's button fires at once, even in the middle of a sword swing, so sword hits chain "
         "straight into shots. Off: the swing finishes first, as in the game.",
         true},
        {"auto_relock", "Lock on to the next enemy",
         "In battle, when the enemy you are locked on to falls, the lock moves to the next enemy by itself. "
         "Off: the lock ends, as in the game.",
         true},
        {"smooth_turning", "Smooth turning",
         "While exploring, the party's leader turns smoothly toward where you push instead of snapping round. "
         "Off: the game's own turning.",
         true},
        {"instant_text", "Instant text",
         "Dialogue and messages appear a page at a time instead of letter by letter, as the game itself does "
         "where a scene asks for it; the pauses written into the text stay.",
         false},
        {"achievements", "RetroAchievements",
         "Checks the game's 130 RetroAchievements as you play and shows a notice when one is earned. Turn it on, "
         "then sign in; nothing is sent but your unlocks.",
         rg::achievements::signedIn(), 0, 0, 0, "", 1, true, false, "achievements"},
        {"skip_ability_scene", "Skip spell animations",
         "The scene of a spell or a special move is skipped as soon as the game lets it be skipped, as if you "
         "pressed its skip button; what the move does is unchanged.",
         false},
        {"skip_opening", "Skip the opening",
         "Boots straight to the title screen, past the logos and the opening movie.", false},
        {"instant_loading_recap", "Quick loading recap",
         "The story recap on loading appears whole, not line by line.",
         false},
        {"menu_pages", "Insectron and Toady menus",
         "The main menu gets two rows of its own. Insectron: every trap wherever it is, what lives where you stand and "
         "which food brings it, and your Insectors to feed and compare. Toady: the fusions you can make now, what the "
         "others still need, and weapons to keep track of. Each row reads ? ? ? until you have a trap, or Toady.",
         true},
        {"insect_care", "Easy Insector care",
         "Insectors eat whenever you feed them, with no wait between meals, and feeding or combining never uses up "
         "their life; their hungry marker always shows. The game also tells you when a trap has caught something, and "
         "why a spot won't take a trap.",
         true},
        {"factory_autobuild", "Factory Autobuild",
         "With a production plan picked and its materials in the bag, Run in the Factory succeeds: no parts, "
         "routes, power or timing. The materials are used and the rewards given as usual; no plan is unlocked. "
         "Square on the Factory's main menu turns it on and off too.",
         true},
        {"director_cut_balance", "Director's Cut balance",
         "Battle numbers of the Japanese Director's Cut: smaller groups, more money, tougher Area Masters. Needs "
         "your Japanese disc and a restart.",
         false, 0, 0, 0, "", 1, true, true},
        {"director_cut_enemies", "Director's Cut enemy behavior",
         "Enemy attacks and AI of the Japanese Director's Cut. Needs your Japanese disc and a restart.",
         false, 0, 0, 0, "", 1, true, true},
        {"director_cut_party_ai", "Director's Cut party AI",
         "Ally AI of the Japanese Director's Cut. Needs your Japanese disc and a restart.",
         false, 0, 0, 0, "", 1, true, true},
        {"check_updates", "Check for new versions",
         "At each start the game asks GitHub for this project's releases (nothing is sent but the request) and, "
         "when a newer one is out, says so and links to it from the menu's About window.",
         true},
        {"watchdog", "Bug watchdog",
         "While you play, checks the bag and the storage, your Zehn, items Revelation Flow borrows from the "
         "storage, stutters and the game's log, and writes anything odd to build\\watchdog-report.txt with where "
         "you were. It only reads the game and costs no frame rate to speak of.",
         true},
        {"action_gauge", "Action gauge speed",
         "How fast the party's action gauge fills again in battle, against the game's (1.0x).",
         false, 25, 500, 200, kTimes, 25},
        {"full_action_gauge", "Full action gauge",
         "The party's action gauge stays full in battle: attacks cost nothing from it. The enemies' gauges are "
         "as they are.",
         false},
        {"allies_keep_distance", "Allies keep distance",
         "In battle, your allies stop further from the enemies they head for. An ally with a sword may swing short "
         "of its target, so this is off by default.",
         false},
        {"save_anywhere", "Save anywhere (R1 + Triangle)",
         "In the field, Triangle with R1 held opens the transporter's menu wherever the main menu could open: save, "
         "teleport, exchange points and item storage. A save made away from a transporter loads at the area's "
         "transporter.",
         false},
        {"encounter_rate", "Encounter rate",
         "How often random battles come, against the game's (1.0x); 0.0x turns them off. The story's battles stay.",
         false, 0, 500, 100, kTimes, 25},
        {"challenge_chance", "Challenge chance",
         "How often a random battle comes with a Challenge, against the game's (1.0x). Each area has a chance of "
         "its own, from 0 to 100%: 10.0x makes 1% into 10% and 10% into 100%; 0.0x for none. As in the game, none "
         "come before the story has shown them, nor while the party's level is above the area's, unless "
         "Challenges at any level is on.",
         false, 0, 1000, 100, kTimes, 25},
        {"challenges_any_level", "Challenges at any level",
         "Random battles keep coming with Challenges once the party's average level is above the area's, where "
         "the game stops them. They still wait for the story to show them.",
         false},
        {"insects_never_escape", "Insects never escape",
         "Every insect that comes to a trap is caught. In the game one can get away and leave the trap empty, "
         "more often from a weaker trap or with a bait it does not like. For traps set while it is on; an insect "
         "a trap cannot catch at all still never comes to it.",
         false},
        {"battle_experience", "Experience from battles",
         "The experience a won battle gives, against the game's (1.0x), up to the game's 9999 a battle.",
         false, 0, 500, 100, kTimes, 25},
        {"battle_money", "Money from battles",
         "The money defeated enemies leave, against the game's (1.0x). Selling, chests and rewards stay as they are.",
         false, 0, 500, 100, kTimes, 25},
        {"weapon_growth", "Weapon growth",
         "How fast weapons grow in won battles, against the game's (1.0x): each battle fills a weapon's gauge by "
         "1 (15 to full), then raises one of its attributes by 1, which 3.0x makes 3.",
         false, 100, 1000, 100, kTimes, 100},
        {"item_drops", "Item drops",
         "How likely defeated enemies are to leave each of their items, against the game's (1.0x): most have a 2 "
         "to 10% chance, which 10.0x makes 20 to 100%; 0.0x for none. A battle still gives three kinds of items "
         "at most, as the game does.",
         false, 0, 1000, 100, kTimes, 25},
        {"shop_prices", "Shop prices",
         "What shops ask for their items, against the game's (1.0x). Below 1.0x nothing sells for more than it "
         "costs, so buying and selling back makes no money.",
         false, 25, 500, 100, kTimes, 25},
        {"keep_items", "Items never run out",
         "Using an item leaves as many as before: potions in battle and the menus, items put into the Revelation "
         "Flow and materials the Factory uses. Getting items still adds to them. Selling one keeps it too.",
         false},
        {"always_drop", "Enemies always drop",
         "Each defeated enemy leaves every item it can, instead of each at its own chance. A battle still gives "
         "three kinds of items at most, as the game does.",
         false},
        {"drop_amount", "Items per drop",
         "How many of an item a drop gives, 1 being the game's; the results screen shows the number given. "
         "Each item's own limit still applies.",
         false, 1, 10, 1, "x%d", 1},
        {"bigger_bag", "Seventh bag page",
         "The bag gets a seventh page: 280 spaces instead of 240. The transporter's storage keeps its 320. A save "
         "made with it still loads without it: the seventh page's items are kept, hidden, until it is on again. "
         "Takes effect the next time the game starts.",
         false, 0, 0, 0, "", 1, true, true},
        {"text_language", "Text",
         "The game's text in a European language. Needs your European disc and a restart.",
         false, 0, 4, 0, "", 1, true, true, "language",
         {"English", "Fran\xC3\xA7" "ais", "Deutsch", "Espa\xC3\xB1" "ol", "Italiano"}},
        {"japanese_voices", "Undub (Japanese voices)",
         "Japanese voices in scenes and movies. Needs your Japanese disc and a restart.",
         false, 0, 0, 0, "", 1, true, true, "language"},
        {"native_renderer", "Native renderer",
         "Draws the game with the PC's renderer instead of imitating the PS2's graphics chip. "
         "Faster in heavy scenes. Needs a restart.",
         true, 0, 0, 0, "", 1, true, true},
    };
    // One switch for each pack found, at the end of the View page.
    for (const rg::texturePack::PackInfo &pack : rg::texturePack::packs())
    {
        if (pack.wholes == 0u)
            flatPacks.insert("texture_pack_" + pack.key);
        dq8::ui::GameOption option{"texture_pack_" + pack.key, "Pack: " + pack.name,
                                   "The game's art is drawn from this pack's " + std::to_string(pack.regions) +
                                       (pack.regions == 1u ? " picture" : " pictures") +
                                       ", where it has them: 2D art above 1\xC3\x97, a PCSX2 pack's 3D at any "
                                       "scale. Where packs share a picture, the one lower in this list wins.",
                                   pack.enabled};
        rg::settingslist::addSwitch("View", option.key, pack.name, "This texture pack's pictures, where it has them.");
        host.gameOptions.push_back(std::move(option));
    }
    host.screenBurst = [] { return rg::skipabilityscene::burstProgress(); };
    host.achievements = [] {
        dq8::ui::AchievementList out;
        out.summary = rg::achievements::enabled() ? rg::achievements::status() : "RetroAchievements is off";
        for (rg::achievements::Row &row : rg::achievements::list())
            out.rows.push_back({std::move(row.title), std::move(row.description), row.points, row.earned,
                                std::move(row.badge), std::move(row.progress)});
        return out;
    };
    host.achievementAccount = [] {
        const rg::achievements::Account account = rg::achievements::account();
        return dq8::ui::AchievementAccount{account.signedIn, account.user, account.message, account.busy,
                                           account.failed};
    };
    host.achievementSignIn = [](const std::string &user, const std::string &password) {
        rg::achievements::signIn(user, password);
    };
    host.achievementSignOut = [] { rg::achievements::signOut(); };
    // The numbers of Battles and rewards stop on their steps alone, dragged
    // too: 0.25x for all, Weapon growth's whole steps aside. A value saved
    // off them (0.3x, from the step of before) is taken as the nearest.
    for (dq8::ui::GameOption &option : host.gameOptions)
    {
        static const char *const kStepped[] = {"encounter_rate", "battle_experience", "battle_money", "item_drops",
                                               "weapon_growth",  "shop_prices",       "action_gauge", "challenge_chance"};
        for (const char *key : kStepped)
            if (option.key == key)
                option.wholeSteps = true;
    }
    // The game's own Settings screen shows them on pages of its own.
    for (const dq8::ui::GameOption &option : host.gameOptions)
    {
        if (option.number())
        {
            // Our pages show a number with its unit (settings_pages.cpp's rows).
            rg::settingspages::setRange(option.key, option.minimum, option.maximum, option.step,
                                        option.defaultNumber);
        }
    }
    for (const auto &[key, setting] : dq8::ui::Overlay::ownSettings())
    {
        rg::settingspages::setRange(key, setting.minimum, setting.maximum, setting.step, setting.minimum);
    }
    // The launcher's pages: the one list both show (settings_list.h).
    int listed = 0;
    const rg::settingslist::Page *list = rg::settingslist::pages(listed);
    for (int at = 0; at < listed; ++at)
    {
        dq8::ui::MenuPage page{list[at].name, {}};
        for (int row = 0; row < list[at].count; ++row)
        {
            const rg::settingslist::Row &from = list[at].rows[row];
            dq8::ui::MenuRow to;
            to.key = from.key;
            to.label = from.label;
            to.hint = from.hint;
            to.number = from.kind == rg::settingslist::Kind::Number;
            to.opens = from.kind == rg::settingslist::Kind::Open;
            to.suffix = from.suffix;
            to.names.assign(from.names, from.names + from.nameCount);
            if (rg::gameoptions::known(from.key))
            {
                host.savedSettings[to.key] = {[key = from.key] { return rg::gameoptions::value(key); },
                                              [key = from.key](int value) { rg::gameoptions::set(key, value); }};
            }
            const bool known = to.opens || host.savedSettings.count(to.key) != 0u || dq8::ui::Overlay::ownSettings().count(to.key) != 0u ||
                               std::any_of(host.gameOptions.begin(), host.gameOptions.end(),
                                           [&](const dq8::ui::GameOption &option) { return option.key == to.key; });
            if (!known)
            {
                std::fprintf(stderr, "[rg] settings list: nothing is called %s\n", from.key);
                continue;
            }
            page.rows.push_back(std::move(to));
        }
        host.menuPages.push_back(std::move(page));
    }
    host.menuFont = [] { return rg::menuart::font(); };
    host.gamePage = [] { return rg::menupages::page(); };
    host.gamePagePointed = [](dq8::ui::GamePagePart part, int index) { rg::menupages::pointed(part, index); };
    host.menuPictures = [](std::vector<dq8::ui::MenuPicture> &out) {
        std::vector<rg::menuart::Picture> pictures;
        if (!rg::menuart::pictures(pictures))
            return false;
        for (rg::menuart::Picture &from : pictures)
            out.push_back({std::move(from.name), from.width, from.height, from.scale, std::move(from.rgba)});
        return true;
    };
    // Part of the game now, no longer options (the settings cleanup, 2026-11-06).
    // Full-screen menus and the screens before the game shown wide and stretched, as
    // PCSX2's widescreen patch shows them (Dah, 2026-11-19). The narrowed wide menus
    // (menuSqueeze) are off: narrowing the game's pixel-exact 2D while drawing it and
    // widening it again on screen dropped columns of the letters and icons. A wide menu
    // that keeps its shape needs its 2D drawn on a wider target instead.
    rg::widescreen::setMenusStandard(false);
    rg::quickscenes::setFastTransporter(true);
    rg::inventory::setFullBagToStorage(true);
    rg::pcsaves::setEnabled(true);
    rg::battlehints::setEnabled(false);
    // And these (2026-11-12). The maps, the camera, the markers, the menus, the guns and the
    // autosave have their switches again (the Remaster page, 2026-12-17).
    rg::cameraview::setFasterTurn(false);
    // The game's own letters: the traced ones looked soft to Dah (2026-11-13).
    rg::letters::setEnabled(false);
    rg::inventory::setStackLimit99(true);
    host.setGameOption = &applyGameOption;
    host.gameOptionState = [](const std::string &key) { return key == "free_camera" && rg::freecamera::enabled(); };
    host.setGameNumber = &applyGameNumber;
    host.gameOptionBlocked = [&backend, flatPacks = std::move(flatPacks)](const std::string &key) -> const char * {
        // The scale as Display shows it: one picked while paused counts.
        const uint32_t scale = g_menu ? g_menu->shownResolutionScale() : backend.activeResolutionScale();
        if (flatPacks.count(key) != 0u && scale <= 1u)
            return "Its 2D art shows above 1\xC3\x97: raise Display > Internal resolution for this.";
        if (key == "typeface_letters" && scale <= 1u)
            return "It shows above 1\xC3\x97: raise Display > Internal resolution for this.";
        return gameOptionBlocked(key, backend.displayOptions().aspect);
    };
    host.gameChoiceBlocked = &gameChoiceBlocked;
    host.newerRelease = [] {
        rg::updates::Release newer = rg::updates::newer();
        return std::make_pair(std::move(newer.version), std::move(newer.url));
    };
    host.bestiary = [&runtime] {
        const rg::bestiary::Snapshot snap = rg::bestiary::read(runtime.memory().getRDRAM());
        dq8::ui::BestiaryData out;
        out.ready = snap.ready;
        out.monsters.reserve(snap.monsters.size());
        for (const rg::bestiary::Monster &m : snap.monsters)
        {
            dq8::ui::BestiaryMonster entry;
            entry.name = m.name;
            entry.modelName = m.modelName;
            entry.defeated = m.defeated;
            entry.drops.reserve(m.drops.size());
            for (const rg::bestiary::Drop &d : m.drops)
            {
                entry.drops.push_back({d.itemName, d.iconId, d.ratePercent});
            }
            out.monsters.push_back(std::move(entry));
        }
        out.items.reserve(snap.items.size());
        for (const rg::bestiary::Item &item : snap.items)
        {
            dq8::ui::BestiaryItem entry;
            entry.name = item.name;
            entry.iconId = item.iconId;
            entry.sources.reserve(item.sources.size());
            for (const rg::bestiary::ItemSource &s : item.sources)
            {
                entry.sources.push_back({s.monsterName, s.modelName, s.ratePercent, s.monsterDefeated});
            }
            out.items.push_back(std::move(entry));
        }
        out.weapons.reserve(snap.weapons.size());
        for (const rg::bestiary::Weapon &w : snap.weapons)
        {
            out.weapons.push_back({w.name, w.iconId, w.charaIndex, w.subWeapon, w.attack});
        }
        out.fusions.reserve(snap.fusions.size());
        for (const rg::bestiary::Fusion &f : snap.fusions)
        {
            out.fusions.push_back({f.inputA, f.inputB, f.output, f.charaIndex, f.subWeapon, f.bonus});
        }
        return out;
    };
    host.bestiaryIcons = [] {
        rg::bestiary::IconAtlas atlas = rg::bestiary::loadIconAtlas();
        dq8::ui::BestiaryAtlas out;
        out.width = atlas.width;
        out.height = atlas.height;
        out.rgba = std::move(atlas.rgba);
        return out;
    };
    host.bestiaryMonsterIcon = [](const std::string &modelName) {
        rg::bestiary::IconAtlas atlas = rg::bestiary::renderMonsterIcon(modelName);
        dq8::ui::BestiaryAtlas out;
        out.width = atlas.width;
        out.height = atlas.height;
        out.rgba = std::move(atlas.rgba);
        return out;
    };
    host.bestiaryPortraits = [] {
        rg::bestiary::IconAtlas atlas = rg::bestiary::loadCharaPortraits();
        dq8::ui::BestiaryAtlas out;
        out.width = atlas.width;
        out.height = atlas.height;
        out.rgba = std::move(atlas.rgba);
        return out;
    };
    auto menu = std::make_unique<dq8::ui::Overlay>(backend, std::move(settings), settingsPath, std::move(host));
    std::string error;
    if (!menu->initialize(backend.window(), backend.windowTextureFormat(), error))
    {
        std::fprintf(stderr, "[rg] in-game menu unavailable: %s\n", error.c_str());
        return nullptr;
    }
    menu->applySettings();
    backend.setOverlay(menu.get());
    // Not in a scripted run: the benchmarks ask nothing of GitHub.
    if (env("RG_INPUT", "").empty())
    {
        rg::updates::start(RG_APP_VERSION);
    }
    return menu;
}
#endif

} // namespace

Setup::Setup(PS2Runtime &runtime)
{
#if defined(RG_HAS_SDLGPU)
    if (env("RG_GS", "sdlgpu") == "sdlgpu")
    {
        const bool noWindow = env("RG_GS_NO_WINDOW", "0") != "0";
        // RG_SHOW_FPS=1 turns the menu's counter on; without a window of
        // ours the backend's readout in the title stands in, which it reads
        // under its DQ8-Recompiled name.
        const bool showFps = env("RG_SHOW_FPS", "0") != "0";
        if (showFps && noWindow)
        {
#if defined(_WIN32)
            _putenv("DQ8_GFX_SHOW_FPS=1");
#else
            setenv("DQ8_GFX_SHOW_FPS", "1", 1);
#endif
        }
        std::string error;
        std::unique_ptr<dq8::gfx::SdlGpuBackend> sdl = dq8::gfx::createSdlGpuBackend(error);
        if (!sdl)
        {
            std::fprintf(stderr, "[rg] SDL GPU backend unavailable (%s); using the software rasterizer\n",
                         error.c_str());
            return;
        }
        // The menu's settings, then the variables on top for this run only:
        // they go to the backend, not into the settings the menu saves, so a
        // test run's scale does not become the player's.
        dq8::ui::Settings settings;
        const std::string settingsPath = dq8::ui::defaultSettingsPath();
        if (!dq8::ui::loadSettings(settingsPath, settings))
        {
            std::fprintf(stderr, "[rg] could not read %s; using default settings\n", settingsPath.c_str());
        }
        // A Steam Deck starts in fullscreen (its Game Mode shows a window
        // letterboxed, and a window of another shape turns the widescreen
        // off), whatever an earlier run saved; RG_WINDOWED=1 keeps the
        // saved window. Its first run also starts at the native scale: the
        // 1280x800 screen shows nothing of a 2x one, and the APU is the
        // limit in battle.
        if (onSteamDeck())
        {
            std::error_code none;
            if (!std::filesystem::exists(settingsPath, none))
            {
                settings.resolutionScale = 1u;
            }
            if (env("RG_WINDOWED", "0") != "1")
            {
                settings.fullscreen = true;
            }
        }
        uint32_t runScale = settings.resolutionScale;
        if (const std::string scale = env("RG_GS_SCALE", ""); !scale.empty())
        {
            runScale = std::clamp(static_cast<uint32_t>(std::strtoul(scale.c_str(), nullptr, 10)), 1u, 8u);
        }
        // The game leaves a border of its frame black or half drawn (a column
        // each side, the top row and the last two), which the television's
        // overscan hid, and at a raised scale its half-pixel effects leave a
        // sliver beyond it: two GS pixels off each edge. RG_CROP=0 shows it.
        settings.display.crop = static_cast<uint32_t>(std::strtoul(env("RG_CROP", "2").c_str(), nullptr, 10));
        dq8::gfx::SdlGpuDisplayOptions runDisplay = settings.display;
        if (const std::string mode = env("RG_PRESENT_MODE", ""); !mode.empty())
        {
            runDisplay.presentMode = mode == "vsync"       ? SDL_GPU_PRESENTMODE_VSYNC
                                     : mode == "immediate" ? SDL_GPU_PRESENTMODE_IMMEDIATE
                                                           : SDL_GPU_PRESENTMODE_MAILBOX;
        }
        if (showFps)
        {
            settings.showFps = true;
        }
        sdl->setResolutionScale(runScale);
        // The VIF1 thread's share of the wall on every stats line, beside the
        // worker's: an F9 mark then says which thread was saturated.
        dq8::gfx::setStatsExtraLine([] { return rg::vif1::busyReport() + mainStallReport(); });
        dq8::gfx::setPresentObserver(&debug::noteFrameTime);
        // Aspect ratio Auto follows the Widescreen option.
        sdl->setGameWidescreenQuery(
            []
            {
                const int shape = rg::widescreen::frameWide() ? 1 : rg::widescreen::menuStandardNow() ? 2 : 0;
                // RG_SHAPE_LOG=1: each change of the shown shape (1 wide, 2 menu 4:3, 0 4:3).
                static const bool log = std::getenv("RG_SHAPE_LOG") != nullptr;
                static int last = -1;
                if (log && shape != last)
                {
                    std::fprintf(stderr, "[shape] %d (overlay %s)\n", shape, rg::overlay::residentName());
                    last = shape;
                }
                return shape;
            });
        sdl->setSqueeze2DQuery([] { return rg::widescreen::menuSqueeze(); });
        // The corner map's floor badge (square_minimap's floor, from the place name).
        sdl->setMapBadgeQuery([](float &floor, float &x, float &y, float &radius) {
            floor = static_cast<float>(rg::squareminimap::currentFloor());
            rg::squareminimap::badgeSpot(x, y, radius);
            return floor != 0.0f;
        });
        // The icons drawn into the map picture are marked while the maps are redrawn.
        sdl->setMapReliefQuery([] { return rg::squareminimap::relief(); });
        // Packs and Sharp letters share the backend's one slot for larger art.
        rg::letters::installRenderer(*sdl);
        rg::texturePack::install(
            *sdl,
            [](const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height,
               std::vector<uint8_t> &rgba) {
                const int reply = rg::prompts::regionLookup(request, width, height, rgba);
                return reply != dq8::gfx::kRegionNone ? reply
                                                      : rg::letters::regionLookup(request, width, height, rgba);
            },
            [](uint64_t clut) { return rg::prompts::wantsPalette(clut) || rg::letters::wantsPalette(clut); });
        rg::typeface::installRenderer(*sdl);
        rg::teamCommand::installRenderer();
        sdl->setSideImageLoader(&loadBorderImage);
        if (noWindow)
        {
            std::printf("[rg] GS: sdlgpu, presenting through the runtime window\n");
        }
        else
        {
            const auto [width, height] = initialWindowSize(settings);
            std::string windowError;
            if (sdl->openWindow(rg::kName, width, height, windowError,
                                initialWindowPlacement(settings)))
            {
                runtime.setExternalPresenter(&pump, sdl.get());
                ps2SetHostPresentHook(&presentHook, sdl.get());
                if (!sdl->supportsPresentMode(settings.display.presentMode))
                {
                    settings.display.presentMode = SDL_GPU_PRESENTMODE_VSYNC;
                }
                if (!sdl->supportsPresentMode(runDisplay.presentMode))
                {
                    runDisplay.presentMode = SDL_GPU_PRESENTMODE_VSYNC;
                }
                m_menu = createMenu(runtime, *sdl, settings, settingsPath);
                g_hasMenu = m_menu != nullptr;
                g_menu = m_menu.get();
                // The game's Settings screen shows the menu's options.
                rg::settingspages::setEnabled(g_hasMenu);
                // After the menu applied the saved options: this run's.
                sdl->setDisplayOptions(runDisplay);
                m_window = sdl.get();
            }
            else
            {
                std::fprintf(stderr, "[rg] could not open the SDL window (%s); presenting through the runtime\n",
                             windowError.c_str());
            }
        }
        std::printf("[rg] GS: sdlgpu (%s), internal scale %ux%s\n", sdl->driverName().c_str(),
                    sdl->resolutionScale(), m_menu ? ", menu on F1" : "");
        m_backend = std::move(sdl);
        m_name = "sdlgpu";
    }
#else
    (void)runtime;
#endif
}

Setup::~Setup()
{
#if defined(RG_HAS_SDLGPU)
    // The runtime still holds the backend (it is destroyed after this), but
    // the presenter has stopped: take the menu off it before the menu goes.
    if (m_window && m_menu)
    {
        m_window->setOverlay(nullptr);
    }
    g_menu = nullptr;
    m_menu.reset();
#endif
}

void Setup::install(PS2Runtime &runtime)
{
#if defined(RG_HAS_SDLGPU)
    // The native renderer draws through the native pipeline, which presents
    // to this backend's window (none with RG_GS=sw); decided at its first
    // use, after the menu's settings (docs/NATIVE-PIPELINE.md).
    if (m_window)
    {
        // A GPU that cannot run the pipeline would leave the screen black:
        // asked here, while the GS can still be chosen.
        const bool pipeline = env("RG_NATIVE_PIPELINE", "1").compare(0, 1, "0") != 0;
        if (std::string why; pipeline && rg::nativerenderer::wanted() && !m_window->nativePipelineUsable(why))
        {
            rg::nativerenderer::refuse();
            std::fprintf(stderr, "[rg] native renderer: this GPU cannot run it (%s); the GS emulation draws instead\n",
                         why.c_str());
        }
        dq8::gfx::native::setOuterSwitch(&rg::nativerenderer::enabled);
    }
#endif
    std::unique_ptr<GSRasterBackend> backend = std::move(m_backend);
    if (!backend)
    {
        backend = std::make_unique<GSCpuBackend>();
    }
#if defined(RG_HAS_SDLGPU)
    // Step 7's structural check (docs/NATIVE-PIPELINE.md): under the native
    // pipeline nothing is meant to reach the GS backend, so there is no GS
    // around it (no worker thread or queue, census, timing, depth serving
    // or flip pacing), and any call that still gets there names itself
    // (gs_tripwire.h). The backend stays as the window and the native
    // renderer's host.
    if (dq8::gfx::native::enabled())
    {
        runtime.gs().setRasterBackend(tripOnGs(std::move(backend)));
        std::printf("[rg] GS backend: none under the native pipeline (%s as window and native renderer only)\n",
                    m_name);
        return;
    }
#endif
    // In 3D scenes the software rasterizer was more than half of the game
    // thread's time; behind the queue it runs beside the game instead.
    if (env("RG_GS_WORKER", "1") != "0")
    {
        // The queue counts an upload's bytes in full, and the game uploads
        // about 4 MB of textures a frame: at the framework's 4 MiB the VIF1
        // thread spent a sixth of its time waiting for the worker to drain.
        // RG_GS_QUEUE_MB=N: another size, to measure.
        size_t queueBytes = 16u * 1024u * 1024u;
        if (const std::string mb = env("RG_GS_QUEUE_MB", ""); !mb.empty())
            queueBytes = static_cast<size_t>(std::max(1, std::atoi(mb.c_str()))) * 1024u * 1024u;
        backend = std::make_unique<GSThreadedBackend>(debug::timeGsBackend(std::move(backend), "worker"),
                                                      queueBytes);
    }
    backend = paceOnFlips(serveDepthReadsLocally(
        debug::censusGsBackend(debug::timeGsBackend(std::move(backend), "frontend"))));
    runtime.gs().setRasterBackend(std::move(backend));
    std::printf("[rg] GS backend: %s%s\n", m_name, env("RG_GS_WORKER", "1") != "0" ? " on its own thread" : "");
}

} // namespace rg::graphics
