// The in-game menu, drawn with Dear ImGui over the SDL GPU backend's window:
// a menu bar (F1, or Guide / Back+Start on a controller), the settings window,
// notifications and the frame-rate counter.
#pragma once

#include "gfx/backends/sdlgpu/sdlgpu_backend.h"
#include "ui/ui_game_page.h"
#include "ui/ui_glyphs.h"
#include "ui/ui_multiplier.h"
#include "ui/ui_settings.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

struct ImGuiContext;
struct ImGuiWindow;

namespace dq8::ui {

// Screenshots are PNG. SDL_SavePNG arrived in SDL 3.4; with SDL 3.2 they are BMP.
#if SDL_VERSION_ATLEAST(3, 4, 0)
inline constexpr const char *kImageExtension = ".png";
inline bool saveImage(SDL_Surface *surface, const char *path) { return SDL_SavePNG(surface, path); }
#else
inline constexpr const char *kImageExtension = ".bmp";
inline bool saveImage(SDL_Surface *surface, const char *path) { return SDL_SaveBMP(surface, path); }
#endif

// What the menu can ask of the game around it. A control whose function is
// empty is not shown.
// A switch of the game's own, shown on the Game page and kept in the
// settings file's [game] section under `key`, unless not `remembered`
// (Rogue Galaxy: added).
struct GameOption {
    std::string key;
    std::string label;
    std::string help;
    bool defaultValue = false;
    // A number from minimum to maximum instead of a switch, when maximum is
    // the larger, shown as a slider labelled by `format` (printf, its %d the
    // value, or kMultiplierFormat), between - and + buttons that move it by
    // `step`, and a Default button.
    int minimum = 0;
    int maximum = 0;
    int defaultNumber = 0;
    std::string format;
    int step = 1;
    // A switch the file does not keep: it is off at every start, and the
    // menu shows what HostServices::gameOptionState says, as something
    // besides the menu (a key) can turn it on or off.
    bool remembered = true;
    // Takes effect at the next start: once it differs from what this run
    // started with, the menu says so in red.
    bool restart = false;
    // The page it is on: empty for Game's, "language" for Language's,
    // "textures" for Textures' (Rogue Galaxy: added).
    std::string page;
    // A number shown as one button a value, minimum first, instead of a
    // slider: the names of the values (Rogue Galaxy: added).
    std::vector<std::string> choices;
    // A number whose values are minimum plus whole steps: dragged, its
    // slider stops on them alone, and a value off them (read from the file,
    // kept from an older step) is taken as the nearest (Rogue Galaxy: added).
    bool wholeSteps = false;
    bool number() const { return maximum > minimum; }
    // `value` as the option takes it: within its range, and on a step when
    // wholeSteps. The nearest step, the lower on a tie; a value above 0
    // never becomes 0, which turns an option off (0.1x goes to 0.25x).
    int fit(int value) const {
        value = std::clamp(value, minimum, maximum);
        if (wholeSteps && step > 1) {
            int fitted = minimum + (value - minimum + (step - 1) / 2) / step * step;
            if (fitted > maximum)
                fitted -= step;
            if (fitted == 0 && value > 0 && step <= maximum)
                fitted = step;
            value = fitted;
        }
        return value;
    }
};

// The host's achievements, for the Achievements window (Rogue Galaxy: added).
struct AchievementRow {
    std::string title;
    std::string description;
    uint32_t points = 0;
    bool earned = false;
    std::string badge; // a PNG on disk, empty while there is none yet
    std::string progress; // "3/9" while a counted achievement is under way, else empty
};
// The signed-in account, and what the last sign-in attempt said.
struct AchievementAccount {
    bool signedIn = false;
    std::string user;
    std::string message;
    bool busy = false;   // a sign-in is under way
    bool failed = false; // `message` is a refusal
};
struct AchievementList {
    std::string summary; // one line: the progress, or why there is none
    std::vector<AchievementRow> rows;
};

// Live bestiary data read from the running game's memory (Rogue Galaxy: added):
// monsters with their possible drops, and droppable items with which monsters
// drop them.
struct BestiaryDrop {
    std::string itemName;
    int iconId = -1;
    int ratePercent = 0;
};
struct BestiaryMonster {
    std::string name;
    std::string modelName;
    int defeated = 0;
    std::vector<BestiaryDrop> drops;
};
struct BestiaryItemSource {
    std::string monsterName;
    std::string modelName;
    int ratePercent = 0;
    int monsterDefeated = 0;
};
struct BestiaryItem {
    std::string name;
    int iconId = -1;
    std::vector<BestiaryItemSource> sources;
};
struct BestiaryWeapon {
    std::string name;
    int iconId = -1;
    int charaIndex = -1;
    bool subWeapon = false;
    int attack = 0;
};
struct BestiaryFusion {
    int inputA = -1;
    int inputB = -1;
    int output = -1;
    int charaIndex = -1;
    bool subWeapon = false;
    bool bonus = false;
};
struct BestiaryData {
    bool ready = false;
    std::vector<BestiaryMonster> monsters;
    std::vector<BestiaryItem> items;
    std::vector<BestiaryWeapon> weapons;
    std::vector<BestiaryFusion> fusions;
};
struct BestiaryAtlas {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
};


// The launcher's rows (Rogue Galaxy: added): a setting of the game's (gameOptions) or of the
// overlay's own (Overlay::ownSettings) by its key, or, `opens`, a page of the launcher's.
struct MenuRow {
    std::string key;
    std::string label;
    std::string hint;
    bool number = false;
    bool opens = false;
    std::string suffix;             // after a number
    std::vector<std::string> names; // a number's values by name, from 0
    bool open() const { return opens; }
};
struct MenuPage {
    std::string name;
    std::vector<MenuRow> rows;
};
// A picture of the game's for the launcher, `scale` times its own size.
struct MenuPicture {
    std::string name;
    int width = 0, height = 0, scale = 1;
    std::vector<uint8_t> rgba;
};

// A switch the game keeps itself, in its save (0 or 1): not in the settings file.
struct SavedSetting {
    std::function<int()> get;
    std::function<void(int)> set;
};

struct HostServices {
    // What this port is called, and where it lives (Rogue Galaxy: added).
    std::string name = "Rogue Galaxy";
    std::vector<uint8_t> logo; // a PNG
    std::string version;
    // The launcher's pages, its pictures (false until they are ready) and its
    // letters, a TrueType font (Rogue Galaxy: added).
    std::vector<MenuPage> menuPages;
    std::map<std::string, SavedSetting> savedSettings;
    std::function<bool(std::vector<MenuPicture> &)> menuPictures;
    std::function<std::vector<uint8_t>()> menuFont;
    // The same letters drawn smooth, used while sharpLetters() says so: the game's own
    // letters are then drawn from that font too.
    std::function<std::vector<uint8_t>()> sharpMenuFont;
    std::function<bool()> sharpLetters;
    // The page the game's main menu has open, if any (Rogue Galaxy: added).
    std::function<std::shared_ptr<const GamePage>()> gamePage;
    // The mouse has moved onto a part of it.
    std::function<void(GamePagePart part, int index)> gamePagePointed;
    // The commit it was built from, beside the version in the About window
    // (Rogue Galaxy: added).
    std::string revision;
    // The Bestiary page's live data and pictures (Rogue Galaxy: added; from
    // the Deck Galaxy fork).
    std::function<BestiaryData()> bestiary;
    // RetroAchievements: the set, and the account (signing in with a user and
    // a password kept nowhere, signing out) (Rogue Galaxy: added).
    std::function<AchievementList()> achievements;
    std::function<AchievementAccount()> achievementAccount;
    std::function<void(const std::string &user, const std::string &password)> achievementSignIn;
    std::function<void()> achievementSignOut;
    std::function<BestiaryAtlas()> bestiaryIcons;
    std::function<BestiaryAtlas(const std::string &modelName)> bestiaryMonsterIcon;
    std::function<BestiaryAtlas()> bestiaryPortraits;
    // A short burst over the picture (a skipped spell's transition): how far
    // along it is, 0 to 1, or below 0 when there is none (Rogue Galaxy: added).
    std::function<float()> screenBurst;
    std::function<void(float)> setVolume; // 0 to 1
    std::function<void(bool)> setPaused;
    // The game's speed against real time; 0 runs it as fast as it can go.
    std::function<void(double)> setSpeed;
    // Frames the game has finished drawing, for the counter; presents are
    // counted instead when it is empty.
    std::function<uint64_t()> completedRenders;
    // The guest's vsync clock, which DQ8_UI_SCRIPT is timed against, as
    // DQ8_PAD_SCRIPT is; presents are counted instead when it is empty.
    std::function<uint64_t()> guestFrame;
    // The game's own switches, and what turns one on or off (Rogue Galaxy:
    // added).
    std::vector<GameOption> gameOptions;
    std::function<void(const std::string &key, bool on)> setGameOption;
    std::function<void(const std::string &key, int value)> setGameNumber;
    std::function<bool(const std::string &key)> gameOptionState;
    // A newer release than this build, its version and page, empty while
    // none is known: the About window says so (Rogue Galaxy: added).
    std::function<std::pair<std::string, std::string>()> newerRelease;
    // Opens the window that installs that release in the game's folder; empty
    // where there is none (a copy of the source, another launcher's): the About
    // window links to the release's page then.
    std::function<bool()> updateGame;
    // System > Report a Problem: writes the file to send and returns where (empty when it could not).
    std::function<std::string()> writeReport;
    // A Steam Deck, whose Steam button belongs to Steam: Back + Start is the
    // only way to the menu there, so it cannot be turned off, and the menu
    // names the Deck's buttons (Rogue Galaxy: added).
    bool steamDeck = false;
};

// What the launcher shows: its pages of settings, or one of those a row opens
// (Rogue Galaxy: added).
enum class View : uint8_t { Rows, Bindings, Achievements, Bestiary, Shortcuts, About };

class Overlay final : public gfx::SdlGpuOverlay {
public:
    Overlay(gfx::SdlGpuBackend &backend, Settings settings, std::string settingsPath, HostServices host);
    ~Overlay() override;
    Overlay(const Overlay &) = delete;
    Overlay &operator=(const Overlay &) = delete;

    // `format` is the texture format render() draws into.
    bool initialize(SDL_Window *window, SDL_GPUTextureFormat format, std::string &error);
    // Pushes every setting to the backend, the window and the host (a game
    // switch not `remembered` is the host's own and is not pushed), and the
    // first time notes the switches this run starts with.
    void applySettings();

    bool handleEvent(const SDL_Event &event) override;
    void afterEvents() override;
    void render(SDL_GPUCommandBuffer *commands, SDL_GPUTexture *target, uint32_t width,
                uint32_t height) override;
    bool wantsFrames() override;
    // Whether a controller is what the player holds, or the prompts are set to one.
    bool padInUse() const;
    // The kind of controller the hints show.
    SDL_GamepadType displayedControllerType() const;
    bool capturesInput() const override;
    SDL_GPUTexture *previewTarget(uint32_t width, uint32_t height, SDL_GPUTextureFormat format, uint32_t &w,
                                  uint32_t &h) override;

    const Settings &settings() const { return m_settings; }
    // A game option changed elsewhere, such as the game's own settings
    // screen (Rogue Galaxy: added): passed to the host and kept as the
    // menu's own changes are.
    void setGameOptionValue(const std::string &key, bool on);
    void setGameNumberValue(const std::string &key, int value);
    // The overlay's own settings by key, beside the game's (Rogue Galaxy: added): what the
    // launcher and the game's Settings screen both show and change.
    struct OwnSetting {
        int minimum = 0, maximum = 1, step = 1;
        std::function<int(const Overlay &)> get;
        std::function<void(Overlay &, int)> set;
    };
    static const std::map<std::string, OwnSetting> &ownSettings();
    bool settingRange(const std::string &key, int &minimum, int &maximum, int &step) const;
    int settingValue(const std::string &key) const;
    void setSettingValue(const std::string &key, int value);
    void setMenuOpen(bool open);
    void showPage(int page);
    void openView(View view);
    // Picks the Controls page's controller or keyboard tab.
    void showBindings(bool keyboard);
    void notify(std::string text, Icon icon = Icon::Info, double seconds = 3.0);
    void setUserPaused(bool paused);
    void setFastForward(bool on);
    // Waits for the next key or controller input and binds it.
    void beginBindingCapture(gfx::PadInput input, bool keyboard, int slot);
    // Waiting for one, so a key of the host's own is not taken for it too
    // (Rogue Galaxy: added).
    bool capturingBinding() const { return m_capture.active; }
    void takeScreenshot(bool withMenu);
    // The next `count` frames shown, right after each other, as one file
    // "Burst_<tag>.raw" beside the screenshots, for tools/flicker (test aid).
    void takeBurst(int count, const std::string &tag);
    std::string screenshotFolder() const;

private:
    struct Toast {
        std::string text;
        Icon icon = Icon::Info;
        double startedAt = 0.0;
        double duration = 3.0;
        // The buttons that open the launcher, drawn before the text for what is in hand.
        bool menuKeys = false;
    };
    struct MenuTexture {
        ImTextureData *data = nullptr;
        float width = 0.0f, height = 0.0f, scale = 1.0f;
    };
    struct Canvas;
    struct Capture {
        bool active = false;
        gfx::PadInput input = gfx::PadInput::Count;
        bool keyboard = false;
        int slot = 0;
        double startedAt = 0.0;
        // B on a controller binds B when tapped and cancels when held: the
        // pad has no Esc.
        double backDownAt = -1.0;
    };
    // Where keyboard and controller navigation stood before this frame's
    // input, which Back (B, Esc) is judged by: ImGui's own handling of it
    // has already moved things by the time the frame is drawn.
    struct NavBefore {
        ImGuiWindow *window = nullptr;
        bool itemActive = false;
        bool popupOpen = false;
        bool modalOpen = false;
    };
    struct ScriptStep {
        uint64_t frame = 0u;
        double seconds = -1.0; // wall time instead, for steps a pause would hold back
        std::string command;
        std::vector<std::string> arguments;
        bool done = false;
    };

    // DQ8_UI_SCRIPT (ui_script.cpp): menu actions on the guest frame clock,
    // for tests and screenshots of the menu over the running game.
    void loadScript();
    void runScript();
    void runStep(const ScriptStep &step, uint64_t frame);

    // Event side.
    bool hotkey(const SDL_KeyboardEvent &key);
    bool gamepadShortcut(const SDL_GamepadButtonEvent &button);
    // Start and Select (Back) together, read from what the controllers hold (afterEvents()):
    // whether each is down, when each last went down (SDL_GetTicksNS()), and whether the
    // pair has opened or closed the launcher and is still held since.
    bool pairButtonHeld(SDL_GamepadButton button) const;
    bool pairRecentlyToggled(Uint64 at) const;
    bool m_pairHeld[2] = {false, false};
    Uint64 m_pairPressedAt[2] = {0u, 0u};
    bool m_pairLatched = false;
    // When a non-pair shortcut (F1, Esc, Guide) or the Start+Select pair last toggled the
    // launcher (SDL_GetTicksNS()): a controller chord that sends Guide or Esc alongside
    // Start+Select must not toggle it a second time and undo it.
    Uint64 m_shortcutToggledAt = 0u;
    Uint64 m_pairToggledAt = 0u;
    SDL_JoystickID m_lastPad = 0u;
    SDL_Joystick *m_scriptPad = nullptr; // the test script's
    bool captureEvent(const SDL_Event &event);
    // Back, one level at a time.
    void backOut();
    void toggleMenu(bool fromController);
    // The controllers' state for ImGui, read here instead of by its SDL
    // backend: the left stick moves the cursor as the D-pad does, and the
    // right stick scrolls.
    void feedGamepad();
    void rememberNavigation();
    // A controller's buttons in the hints: the last input was one's, or the prompts are set so.
    // A controller button as the controller in use labels it ("B", "Circle").
    std::string padButtonName(SDL_GamepadButton button) const;
    void drawQuitPrompt();

    // Frame side.
    void updateScale();
    void updateNavigation();
    void drawFrame();
    // The launcher (ui_game_menu.cpp).
    void loadMenuArt();
    void drawGameMenu();
    // The main menu's own pages (ui_game_page.cpp).
    void drawGamePage();
    void drawMap(const Canvas &c) const;
    void loadItemIcons();
    // A creature's picture from its model: one is made a frame, the rest wait.
    bool drawModelIcon(const Canvas &c, const std::string &model, float x, float y, float size, ImU32 tint);
    bool drawItemIcon(const Canvas &c, int icon, float x, float y, float size, ImU32 tint) const;
    void drawBackdrop(const Canvas &c, const char *title);
    void drawPanel(const Canvas &c, float x, float y, float w, float h) const;
    void drawPageIcon(const Canvas &c, int page, float x, float y, float size, bool lit) const;
    float drawLine(const Canvas &c, float x, float middle, const std::string &line, ImU32 colour, float size, bool draw);
    void drawChip(const Canvas &c, const gfx::PadBinding &binding, SDL_GamepadType type, ImVec2 min, float height) const;
    void drawRows(const Canvas &c, float width);
    // Its logo as a texture, and its size; false without one.
    bool logoTexture(ImTextureRef &texture, ImVec2 &size) const;
    void drawHand(const Canvas &c, float x, float y) const;
    void drawPorthole(const Canvas &c, float left);
    void drawKeys(const Canvas &c, float left, float right);
    void activateRow(const MenuRow &row);
    void changeRow(const MenuRow &row, int way);
    const GameOption *hostOption(const std::string &key) const;
    void drawControlsPage();
    void drawBindingTable(bool keyboard);
    void drawBestiaryPage();
    void drawAchievementsPage();
    void drawCapturePrompt();
    void drawAbout();
    void drawScreenBurst();
    void drawShortcuts();
    void drawStats();
    void pictureBounds(ImVec2 &min, ImVec2 &max) const;
    // The whole window in the game's units, drawn on over everything.
    Canvas screenCanvas() const;
    // A plate as the page's name is on, its double bar at either end (the other runs off the
    // window's edge), and a key's or button's picture on one: how far it went.
    void drawPlate(const Canvas &c, float x, float y, float w, float h, bool left, bool right, float alpha) const;
    float drawKeyOn(const Canvas &c, const gfx::PadBinding &binding, float x, float middle, float size, bool draw,
                    float alpha = 1.0f) const;
    void drawFps();
    void drawSpeedBadge();
    void drawPauseBanner();
    void drawToasts();
    void updateCursor();
    void sampleFrameRate();
    void collectSavedScreenshots();
    void noteRecording();
    uint32_t m_recordingsFinished = 0u, m_recordingFailures = 0u, m_recordingPresses = 0u;
    std::string m_recordingLine;
    double m_recordingLineAt = 0.0;

    // Settings side.
    void markDirty();
    void saveIfDirty(bool force);
    void rememberWindow(const SDL_WindowEvent &event);
    void applyVolume();
    void applyPause();
    // A game switch's value: the settings file's, or the option's default;
    // for one not `remembered`, what HostServices::gameOptionState says.
    bool gameOption(const GameOption &option) const;
    // A `restart` switch changed since this run started.
    bool waitsForRestart(const GameOption &option) const;
    // A game number's value, the same way, within the option's range.
    int gameNumber(const GameOption &option) const;
    void setFullscreen(bool fullscreen);
    void setPadConfig(const gfx::PadConfig &config);
    // Asks for an internal resolution and saves it. Asking for the active one
    // replaces a request still queued, which cancels it.
    void requestScale(uint32_t scale);
    bool pausing() const;
    bool canPause() const { return static_cast<bool>(m_host.setPaused); }
    bool canChangeSpeed() const { return static_cast<bool>(m_host.setSpeed); }
    std::string speedLabel(float speed) const;
    double now() const;

    gfx::SdlGpuBackend &m_backend;
    Settings m_settings;
    std::string m_settingsPath;
    HostServices m_host;
    // The switches as this run started with them, for those that wait for a
    // restart (Rogue Galaxy: added).
    std::map<std::string, bool> m_startOptions;
    std::map<std::string, int> m_startNumbers;
    bool m_startCaptured = false;
    SDL_Window *m_window = nullptr;
    ImGuiContext *m_context = nullptr;
    bool m_platformReady = false;
    bool m_rendererReady = false;
    float m_appliedScale = 0.0f;

    bool m_menuOpen = false;
    View m_view = View::Rows;
    bool m_focusView = false;
    int m_pageIndex = 0;
    int m_rowIndex = 0;
    int m_rowScroll = 0;
    int m_dragging = -1; // the slider under the held mouse button
    int m_railName = -1; // the page the mouse is over
    float m_rowShown = -1.0f; // where the light is, on its way to the row
    float m_handX = -1.0f, m_handY = -1.0f;
    bool m_mouseUsed = false;
    double m_pageTurnedAt = -10.0;
    bool m_fontTried = false;
    bool m_artReady = false;
    std::map<std::string, MenuTexture> m_art;
    ImFont *m_gameFont = nullptr;
    ImFont *m_sharpFont = nullptr;
    ImFont *m_plainFont = nullptr;
    // The game's picture for the round glass, small (previewTarget()).
    SDL_GPUTexture *m_preview = nullptr;
    uint32_t m_previewWidth = 0u, m_previewHeight = 0u;
    bool m_glass = false;
    bool m_achievementsLockedOnly = false;
    bool m_achievementsSignedIn = false;
    bool m_achievementsSignedInKnown = false;
    char m_raUser[64] = {};
    char m_raPassword[128] = {};
    int m_bestiaryTab = 0;
    int m_bestiaryChara = 0; // 0 = All, 1..8 = Jaster..Deego
    int m_bestiaryWeaponKind = 0; // 0 = All, 1 = Main, 2 = Sub
    int m_bestiaryFusionInput = -1;  // -1 = Any, else index in m_bestiaryCache.weapons
    int m_bestiaryFusionOutput = -1; // -1 = Any, else index in m_bestiaryCache.weapons
    bool m_bestiaryDefeatedOnly = false;
    char m_bestiarySearch[64] = {};
    BestiaryData m_bestiaryCache;
    double m_bestiaryAt = -1.0;
    std::shared_ptr<const GamePage> m_gamePage;
    double m_gamePageAt = 0.0;
    float m_gameRowShown = -1.0f;
    int m_gameTabShown = -1, m_gameScroll = 0;
    double m_gamePageLeaving = -1.0;
    ImVec2 m_gameMouse{-1.0f, -1.0f};
    bool m_gameMouseUsed = false;
    bool m_bestiaryAtlasTried = false;
    bool m_bestiaryAtlasReady = false;
    ImTextureRef m_bestiaryAtlasTex{};
    ImVec2 m_bestiaryAtlasSize{};
    bool m_bestiaryPortraitsTried = false;
    bool m_bestiaryPortraitsReady = false;
    ImTextureRef m_bestiaryPortraitsTex{};
    ImVec2 m_bestiaryPortraitsSize{};
    struct MonsterIconCache {
        bool ready = false;
        ImTextureRef tex{};
    };
    std::map<std::string, MonsterIconCache> m_bestiaryMonsterIcons;
    bool m_statsOpen = false;
    bool m_windowFocused = true;
    bool m_userPaused = false;
    bool m_hostPaused = false;
    bool m_fastForward = false;
    bool m_gamepadNavHeld = false;
    bool m_quitAsk = false;
    bool m_cancelQuit = false;
    NavBefore m_navBefore;
    // The last input was a controller's, so the hints show its buttons.
    bool m_lastInputPad = false;
    // The left stick's directions as D-pad presses: left, right, up, down.
    std::array<bool, 4> m_stickHeld{};
    bool m_keyboardBindings = false;
    int m_selectBindings = -1;
    gfx::PadInput m_hoveredInput = gfx::PadInput::Count;
    Capture m_capture;
    uint32_t m_pendingScale = 0u;
    double m_pendingScaleSince = 0.0;

    std::vector<Toast> m_toasts;
    std::vector<std::pair<SDL_JoystickID, std::string>> m_controllerNames;

    double m_rateStart = 0.0;
    uint64_t m_rateRenders = 0u;
    uint64_t m_presents = 0u;
    float m_fps = 0.0f;
    // Below the counter when they share a corner.
    float m_toastTop = 0.0f;
    float m_fpsLeftBottom = 0.0f;

    gfx::SdlGpuStats m_stats{};
    gfx::SdlGpuStats m_statsPrevious{};
    double m_statsAt = -1.0;
    double m_statsSpan = 0.0;
    double m_lastMouseMotion = 0.0;

    bool m_dirty = false;
    double m_dirtyAt = 0.0;

    bool m_closePopups = false;
    std::vector<ScriptStep> m_script;
    double m_scriptStart = 0.0;

    struct Saver {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };
    std::mutex m_savedMutex;
    std::vector<std::pair<bool, std::string>> m_saved;
    std::vector<Saver> m_savers;
    bool m_burst = false; // takeBurst's frames are still being taken
};

} // namespace dq8::ui
