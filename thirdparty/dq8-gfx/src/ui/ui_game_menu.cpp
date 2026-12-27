// The launcher as a page of the game's own menu (Rogue Galaxy: added, in place of
// DQ8-Recompiled's top bar and settings window): the star map behind, the wooden rail with a
// round icon a page, the gold-edged slate panel with its rows, and the line about the selected
// one under it. Its measures are the game's own (its Settings screen's layout, 512 by 448 to a
// 4:3 television picture) and its pictures and letters come from the player's disc
// (HostServices::menuPictures, menuFont); without them the same shapes are drawn plain.
//
// The rows are the host's list (HostServices::menuPages), which the game's own Settings screen
// shows too, so the two always hold the same settings.
#include "ui/ui_overlay.h"

#include "gfx/backends/sdlgpu/sdlgpu_input.h"
#include "ui/ui_style.h"
#include "ui/ui_widgets.h"

#include <imgui.h>
#include <imgui_internal.h>

#include "ui/ui_canvas.h"

#include <algorithm>
#include <filesystem>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <utility>

namespace dq8::ui {
namespace {
using gfx::PadInput;

// The game's colours.
constexpr ImU32 kLetter = IM_COL32(222, 226, 226, 255);
constexpr ImU32 kLetterDim = IM_COL32(112, 120, 128, 255);
constexpr ImU32 kCaption = IM_COL32(158, 154, 206, 255);
constexpr ImU32 kNavy = IM_COL32(27, 33, 51, 255);
constexpr ImU32 kSlate = IM_COL32(60, 74, 90, 255);
constexpr ImU32 kWood = IM_COL32(106, 46, 22, 255);
constexpr ImU32 kGoldEdge = IM_COL32(196, 172, 128, 255);
constexpr ImU32 kParchment = IM_COL32(150, 125, 94, 255);

// The panel, as the game's Settings has it; wider where there is room.
constexpr float kPanelX = 84.0f, kPanelY = 64.0f, kPanelHeight = 366.0f;
constexpr float kRowTop = 32.0f, kRowHeight = 30.0f;
constexpr int kSlots = 10;
// From the panel's right edge: the two buttons, or a slider over both.
constexpr float kFirstButton = 184.0f, kSecondButton = 104.0f, kButtonWidth = 70.0f, kButtonHeight = 22.0f;
// The rail's slots and the round frame the page shown is in.
constexpr float kSlotTop = 74.0f, kSlotHeight = 39.0f;

float approach(float value, float target, float rate) {
    const float step = 1.0f - std::exp(-rate * ImGui::GetIO().DeltaTime);
    const float next = value + (target - value) * step;
    return std::fabs(target - next) < 0.05f ? target : next;
}

float easeOut(float t) { return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t); }

ImU32 faded(ImU32 colour, float alpha) { return withAlpha(colour, std::clamp(alpha, 0.0f, 1.0f)); }
} // namespace

// --- The overlay's own settings, by the list's keys.

// Graphics Quality: what each choice sets.
namespace {
struct Quality {
    uint32_t resolution;
    int ambientOcclusion;
    bool smoothEdges;
    int textureFiltering, effects;
    int sharpening;
    bool reflections, closeShadows, softLight, lightShafts;
    int surfaceDetail, grass, waterDetail, metalShine, fireLight, skyLife, rounderShapes, livingWorld; // 0 off, 1 Low to 4 Ultra
};
constexpr Quality kQualities[] = {
    {2u, 0, false, 0, 0, 0, false, false, false, false, 0, 0, 0, 0, 0, 0, 0, 0}, // Low: at 1x the button list can not be read
    {2u, 1, true, 2, 1, 1, false, false, false, false, 0, 0, 0, 0, 0, 0, 0, 0}, // Medium: how a new install starts, the experimental effects off
    {4u, 1, true, 3, 1, 1, true, true, true, true, 3, 3, 3, 3, 3, 3, 3, 3}, // High
    {6u, 2, true, 4, 2, 2, true, true, true, true, 4, 4, 4, 4, 4, 4, 4, 4}, // Ultra
};
constexpr int kCustomQuality = 4;
int qualityOf(const Settings &s) {
    for (int at = 0; at < kCustomQuality; ++at) {
        const Quality &q = kQualities[at];
        if (s.resolutionScale == q.resolution && s.display.ambientOcclusion == q.ambientOcclusion &&
            s.display.smoothEdges == q.smoothEdges && s.display.textureFiltering == q.textureFiltering &&
            s.display.effects == q.effects && s.display.sharpening == q.sharpening &&
            s.display.reflections == q.reflections && s.display.closeShadows == q.closeShadows &&
            s.display.softLight == q.softLight && s.display.lightShafts == q.lightShafts &&
            s.display.surfaceDetail == q.surfaceDetail && s.display.grass == q.grass &&
            s.display.waterDetail == q.waterDetail && s.display.metalShine == q.metalShine &&
            s.display.fireLight == q.fireLight && s.display.skyLife == q.skyLife &&
            s.display.rounderShapes == q.rounderShapes && s.display.livingWorld == q.livingWorld)
            return at;
    }
    return kCustomQuality;
}
} // namespace

const std::map<std::string, Overlay::OwnSetting> &Overlay::ownSettings() {
    static constexpr SDL_GPUPresentMode kPresent[] = {SDL_GPU_PRESENTMODE_VSYNC, SDL_GPU_PRESENTMODE_MAILBOX,
                                                     SDL_GPU_PRESENTMODE_IMMEDIATE};
    static constexpr float kSpeeds[] = {2.0f, 3.0f, 4.0f, 0.0f};
    const auto display = [](auto member) {
        return OwnSetting{0, 1, 1, [member](const Overlay &o) { return static_cast<int>(o.m_settings.display.*member); },
                          [member](Overlay &o, int value) {
                              using Field = std::remove_reference_t<decltype(o.m_settings.display.*member)>;
                              o.m_settings.display.*member = static_cast<Field>(value);
                              o.m_backend.setDisplayOptions(o.m_settings.display);
                          }};
    };
    const auto upTo = [](OwnSetting setting, int maximum, int step = 1, int minimum = 0) {
        setting.maximum = maximum;
        setting.step = step;
        setting.minimum = minimum;
        return setting;
    };
    const auto plain = [](bool Settings::*member) {
        return OwnSetting{0, 1, 1, [member](const Overlay &o) { return o.m_settings.*member ? 1 : 0; },
                          [member](Overlay &o, int value) {
                              o.m_settings.*member = value != 0;
                              o.applyVolume();
                              o.applyPause();
                          }};
    };
    const auto pad = [](auto get, auto set) {
        return OwnSetting{0, 1, 1, [get](const Overlay &o) { return static_cast<int>(get(o.m_settings.pad)); },
                          [set](Overlay &o, int value) {
                              gfx::PadConfig config = o.m_settings.pad;
                              set(config, value);
                              o.setPadConfig(config);
                          }};
    };
    using Display = gfx::SdlGpuDisplayOptions;
    static const std::map<std::string, OwnSetting> settings = {
        {"fullscreen", {0, 1, 1, [](const Overlay &o) { return o.m_settings.fullscreen ? 1 : 0; },
                        [](Overlay &o, int value) { o.setFullscreen(value != 0); }}},
        {"aspect", upTo(display(&Display::aspect), 4)},
        {"filter", upTo(display(&Display::filter), 3)},
        {"fsr_sharpness", upTo(display(&Display::fsrSharpness), 100, 5)},
        {"sides", upTo(display(&Display::sides), 2)},
        {"sharper_picture", display(&Display::removeLineBlend)},
        {"color_boost", display(&Display::colorBoost)},
        {"brightness", upTo(display(&Display::brightness), 150, 5, 50)},
        {"integer_scaling", display(&Display::integerScale)},
        {"ambient_occlusion", upTo(display(&Display::ambientOcclusion), 2)},
        {"smooth_edges", display(&Display::smoothEdges)},
        {"texture_filtering", upTo(display(&Display::textureFiltering), 4)},
        {"effects_quality", upTo(display(&Display::effects), 2)},
        {"sharpening", upTo(display(&Display::sharpening), 2)},
        {"reflections", display(&Display::reflections)},
        {"close_shadows", display(&Display::closeShadows)},
        {"soft_light", display(&Display::softLight)},
        {"light_shafts", display(&Display::lightShafts)},
        {"surface_detail", upTo(display(&Display::surfaceDetail), 4)},
        {"grass", upTo(display(&Display::grass), 4)},
        {"water_detail", upTo(display(&Display::waterDetail), 4)},
        {"metal_shine", upTo(display(&Display::metalShine), 4)},
        {"fire_light", upTo(display(&Display::fireLight), 4)},
        {"sky_life", upTo(display(&Display::skyLife), 4)},
        {"rounder_shapes", upTo(display(&Display::rounderShapes), 4)},
        {"living_world", upTo(display(&Display::livingWorld), 4)},
        {"motion_blur", upTo(display(&Display::motionBlur), 3)},
        {"effects_strength", upTo(display(&Display::effectsStrength), 2)},
        {"graphics_quality", {0, kCustomQuality, 1, [](const Overlay &o) { return qualityOf(o.m_settings); },
                              [](Overlay &o, int value) {
                                  // Custom is what one's own choices make, never chosen: past it.
                                  if (value == kCustomQuality)
                                      value = qualityOf(o.m_settings) == 0 ? kCustomQuality - 1 : 0;
                                  const Quality &q = kQualities[value];
                                  o.m_settings.display.ambientOcclusion = q.ambientOcclusion;
                                  o.m_settings.display.smoothEdges = q.smoothEdges;
                                  o.m_settings.display.textureFiltering = q.textureFiltering;
                                  o.m_settings.display.effects = q.effects;
                                  o.m_settings.display.sharpening = q.sharpening;
                                  o.m_settings.display.reflections = q.reflections;
                                  o.m_settings.display.closeShadows = q.closeShadows;
                                  o.m_settings.display.softLight = q.softLight;
                                  o.m_settings.display.lightShafts = q.lightShafts;
                                  o.m_settings.display.surfaceDetail = q.surfaceDetail;
                                  o.m_settings.display.grass = q.grass;
                                  o.m_settings.display.waterDetail = q.waterDetail;
                                  o.m_settings.display.metalShine = q.metalShine;
                                  o.m_settings.display.fireLight = q.fireLight;
                                  o.m_settings.display.skyLife = q.skyLife;
                                  o.m_settings.display.rounderShapes = q.rounderShapes;
                                  o.m_settings.display.livingWorld = q.livingWorld;
                                  o.m_backend.setDisplayOptions(o.m_settings.display);
                                  o.requestScale(q.resolution);
                              }}},
        {"resolution", {1, 8, 1, [](const Overlay &o) { return static_cast<int>(o.m_settings.resolutionScale); },
                        [](Overlay &o, int value) { o.requestScale(static_cast<uint32_t>(value)); }}},
        {"vsync", {0, 2, 1,
                   [](const Overlay &o) {
                       const auto at = std::find(std::begin(kPresent), std::end(kPresent), o.m_settings.display.presentMode);
                       return at != std::end(kPresent) ? static_cast<int>(at - std::begin(kPresent)) : 0;
                   },
                   [](Overlay &o, int value) {
                       // One this system doesn't have is passed over, the way the player was going.
                       const int was = ownSettings().at("vsync").get(o);
                       const int way = value == (was + 1) % 3 ? 1 : 2;
                       while (value != 0 && !o.m_backend.supportsPresentMode(kPresent[value]))
                           value = (value + way) % 3;
                       o.m_settings.display.presentMode = kPresent[value];
                       o.m_backend.setDisplayOptions(o.m_settings.display);
                   }}},
        {"volume", {0, 100, 5, [](const Overlay &o) { return o.m_settings.volume; },
                    [](Overlay &o, int value) {
                        o.m_settings.volume = value;
                        o.applyVolume();
                    }}},
        {"mute", plain(&Settings::muted)},
        {"mute_background", plain(&Settings::muteInBackground)},
        {"invert_x", pad([](const gfx::PadConfig &c) { return c.invertCameraX; },
                         [](gfx::PadConfig &c, int value) { c.invertCameraX = value != 0; })},
        {"invert_y", pad([](const gfx::PadConfig &c) { return c.invertCameraY; },
                         [](gfx::PadConfig &c, int value) { c.invertCameraY = value != 0; })},
        {"dead_zone", upTo(pad([](const gfx::PadConfig &c) { return std::lround(c.stickDeadZone * 100.0f); },
                               [](gfx::PadConfig &c, int value) { c.stickDeadZone = value / 100.0f; }),
                           40, 2)},
        {"trigger_press", upTo(pad([](const gfx::PadConfig &c) { return std::lround(c.triggerThreshold * 100.0f); },
                                   [](gfx::PadConfig &c, int value) { c.triggerThreshold = value / 100.0f; }),
                               90, 5, 5)},
        {"show_fps", plain(&Settings::showFps)},
        {"fps_corner", {0, 3, 1, [](const Overlay &o) { return static_cast<int>(o.m_settings.fpsCorner); },
                        [](Overlay &o, int value) { o.m_settings.fpsCorner = static_cast<Corner>(value); }}},
        {"notifications", plain(&Settings::notifications)},
        {"hide_cursor", plain(&Settings::hideIdleCursor)},
        {"pause_background", plain(&Settings::pauseInBackground)},
        {"fast_forward", {0, 3, 1,
                          [](const Overlay &o) {
                              const auto at = std::find(std::begin(kSpeeds), std::end(kSpeeds), o.m_settings.fastForwardSpeed);
                              return at != std::end(kSpeeds) ? static_cast<int>(at - std::begin(kSpeeds)) : 0;
                          },
                          [](Overlay &o, int value) {
                              o.m_settings.fastForwardSpeed = kSpeeds[value];
                              if (o.m_fastForward && o.m_host.setSpeed)
                                  o.m_host.setSpeed(o.m_settings.fastForwardSpeed);
                          }}},
    };
    return settings;
}

const GameOption *Overlay::hostOption(const std::string &key) const {
    const auto found = std::find_if(m_host.gameOptions.begin(), m_host.gameOptions.end(),
                                    [&](const GameOption &option) { return option.key == key; });
    return found != m_host.gameOptions.end() ? &*found : nullptr;
}

bool Overlay::settingRange(const std::string &key, int &minimum, int &maximum, int &step) const {
    if (m_host.savedSettings.count(key) != 0u) {
        minimum = 0;
        maximum = step = 1;
        return true;
    }
    if (const auto own = ownSettings().find(key); own != ownSettings().end()) {
        minimum = own->second.minimum;
        maximum = own->second.maximum;
        step = own->second.step;
        return true;
    }
    const GameOption *option = hostOption(key);
    if (!option)
        return false;
    minimum = option->number() ? option->minimum : 0;
    maximum = option->number() ? option->maximum : 1;
    step = option->number() ? std::max(option->step, 1) : 1;
    return true;
}

int Overlay::settingValue(const std::string &key) const {
    if (const auto saved = m_host.savedSettings.find(key); saved != m_host.savedSettings.end())
        return saved->second.get();
    if (const auto own = ownSettings().find(key); own != ownSettings().end())
        return own->second.get(*this);
    const GameOption *option = hostOption(key);
    if (!option)
        return 0;
    return option->number() ? gameNumber(*option) : gameOption(*option) ? 1 : 0;
}

void Overlay::setSettingValue(const std::string &key, int value) {
    int minimum = 0, maximum = 0, step = 1;
    if (!settingRange(key, minimum, maximum, step))
        return;
    value = std::clamp(value, minimum, maximum);
    if (const auto saved = m_host.savedSettings.find(key); saved != m_host.savedSettings.end()) {
        if (saved->second.get() != value)
            saved->second.set(value);
        return;
    }
    if (const auto own = ownSettings().find(key); own != ownSettings().end()) {
        if (own->second.get(*this) == value)
            return;
        own->second.set(*this, value);
        markDirty();
        // Changed from the game's Settings: the launcher, closed, draws no frame to save it in.
        if (!m_menuOpen)
            saveIfDirty(true);
        return;
    }
    if (hostOption(key)->number())
        setGameNumberValue(key, value);
    else
        setGameOptionValue(key, value != 0);
}

// --- What it is drawn with.

void Overlay::loadMenuArt() {
    if (!m_fontTried) {
        m_fontTried = true;
        std::vector<uint8_t> font = m_host.menuFont ? m_host.menuFont() : std::vector<uint8_t>();
        if (!font.empty())
            m_gameFont = addGameFont(std::move(font));
        std::vector<uint8_t> sharp = m_host.sharpMenuFont ? m_host.sharpMenuFont() : std::vector<uint8_t>();
        if (!sharp.empty())
            m_sharpFont = addGameFont(std::move(sharp));
    }
    // Before the frame begins: the font the next frame is drawn with.
    if (m_gameFont || m_sharpFont) {
        const bool sharp = m_sharpFont && (!m_gameFont || (m_host.sharpLetters && m_host.sharpLetters()));
        ImGui::GetIO().FontDefault = sharp ? m_sharpFont : m_gameFont;
    }
    if (m_artReady || !m_host.menuPictures)
        return;
    std::vector<MenuPicture> pictures;
    if (!m_host.menuPictures(pictures))
        return;
    m_artReady = true;
    for (const MenuPicture &picture : pictures) {
        MenuTexture &texture = m_art[picture.name];
        texture.width = static_cast<float>(picture.width);
        texture.height = static_cast<float>(picture.height);
        texture.scale = static_cast<float>(picture.scale);
        texture.data = IM_NEW(ImTextureData)();
        texture.data->Create(ImTextureFormat_RGBA32, picture.width * picture.scale, picture.height * picture.scale);
        std::memcpy(texture.data->GetPixels(), picture.rgba.data(), picture.rgba.size());
        ImGui::RegisterUserTexture(texture.data);
    }
}

SDL_GPUTexture *Overlay::previewTarget(uint32_t width, uint32_t height, SDL_GPUTextureFormat format, uint32_t &w,
                                       uint32_t &h) {
    if (!m_menuOpen || m_view != View::Rows || !m_glass || width == 0u || height == 0u)
        return nullptr;
    // The glass is under half the window's height.
    w = std::max(width * 2u / 5u, 16u);
    h = std::max(height * 2u / 5u, 16u);
    if (!m_preview || m_previewWidth != w || m_previewHeight != h) {
        SDL_GPUDevice *device = m_backend.gpuDevice();
        if (m_preview)
            SDL_ReleaseGPUTexture(device, m_preview);
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = format;
        info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = w;
        info.height = h;
        info.layer_count_or_depth = 1u;
        info.num_levels = 1u;
        info.sample_count = SDL_GPU_SAMPLECOUNT_1;
        m_preview = SDL_CreateGPUTexture(device, &info);
        m_previewWidth = w;
        m_previewHeight = h;
    }
    return m_preview;
}

// A button's or a key's picture on a dark plate of its own, so it reads on the map.
void Overlay::drawChip(const Canvas &c, const gfx::PadBinding &binding, SDL_GamepadType type, ImVec2 min, float height) const {
    const float width = bindingChipWidth(binding, type, height), grow = std::max(1.0f, c.sy * 0.6f);
    c.list->AddRectFilled({min.x - grow, min.y - grow}, {min.x + width + grow, min.y + height + grow},
                          IM_COL32(22, 26, 40, 235), (height + grow * 2.0f) * 0.5f);
    drawBindingChip(c.list, binding, type, min, height);
}

// The gold-edged wooden frame round a slate board, its corner pieces where the game has them.
void Overlay::drawPanel(const Canvas &c, float x, float y, float w, float h) const {
    for (int ring = 4; ring > 0; --ring)
        c.box(x + 4.0f, y + 5.0f, w + ring * 1.2f, h + ring * 1.2f, IM_COL32(20, 14, 10, 34), 24.0f);
    if (!c.texture("Itm_01")) {
        c.box(x, y, w, h, kGoldEdge, 24.0f);
        c.box(x + 6.0f, y + 7.0f, w - 12.0f, h - 14.0f, kWood, 20.0f);
        c.box(x + 13.0f, y + 15.0f, w - 26.0f, h - 30.0f, kSlate, 14.0f);
        return;
    }
    const char *sheet = "Itm_01";
    c.tile(sheet, x + 19.0f, y + 20.0f, w - 38.0f, h - 40.0f, 192.0f, 0.0f, 64.0f, 64.0f, 1.8f);
    const float right = x + w - 30.0f, bottom = y + h - 30.0f;
    c.piece(sheet, x, y, 30.0f, 30.0f, 0.0f, 0.0f, 30.0f, 30.0f);
    c.piece(sheet, x, y + 30.0f, 30.0f, h - 60.0f, 0.0f, 40.0f, 30.0f, 8.0f);
    c.piece(sheet, x, bottom, 30.0f, 30.0f, 0.0f, 60.0f, 30.0f, 30.0f);
    c.piece(sheet, x + 30.0f, y, w - 60.0f, 30.0f, 40.0f, 0.0f, 8.0f, 30.0f);
    c.piece(sheet, right, y, 30.0f, 30.0f, 60.0f, 0.0f, 30.0f, 30.0f);
    c.piece(sheet, x + 30.0f, bottom, w - 120.0f, 30.0f, 40.0f, 60.0f, 8.0f, 30.0f);
    c.piece(sheet, right - 30.0f, bottom, 30.0f, 30.0f, 30.0f, 90.0f, 30.0f, 30.0f);
    c.piece(sheet, right - 60.0f, bottom, 30.0f, 30.0f, 30.0f, 90.0f, 30.0f, 30.0f);
    c.piece(sheet, right, y + 30.0f, 30.0f, h - 120.0f, 60.0f, 40.0f, 30.0f, 8.0f);
    c.piece(sheet, right, bottom - 60.0f, 30.0f, 30.0f, 60.0f, 60.0f, 30.0f, 30.0f);
    c.piece(sheet, right, bottom - 30.0f, 30.0f, 30.0f, 60.0f, 60.0f, 30.0f, 30.0f);
    c.piece(sheet, right, bottom, 30.0f, 30.0f, 60.0f, 90.0f, 30.0f, 30.0f);
    // The sunken edge the rows lie in.
    const char *edge = "Itm_04a";
    const float ix = x + 25.0f, iy = y + 26.0f, iw = w - 50.0f, ih = h - 52.0f;
    c.piece(edge, ix, iy, 16.0f, 16.0f, 0.0f, 0.0f, 16.0f, 16.0f);
    c.piece(edge, ix, iy + 16.0f, 16.0f, ih - 32.0f, 0.0f, 16.0f, 16.0f, 16.0f);
    c.piece(edge, ix, iy + ih - 16.0f, 16.0f, 16.0f, 0.0f, 32.0f, 16.0f, 16.0f);
    c.piece(edge, ix + 16.0f, iy, iw - 32.0f, 16.0f, 16.0f, 0.0f, 16.0f, 16.0f);
    c.piece(edge, ix + 16.0f, iy + ih - 16.0f, iw - 32.0f, 16.0f, 16.0f, 32.0f, 16.0f, 16.0f);
    c.piece(edge, ix + iw - 16.0f, iy, 16.0f, 16.0f, 32.0f, 0.0f, 16.0f, 16.0f);
    c.piece(edge, ix + iw - 16.0f, iy + 16.0f, 16.0f, ih - 32.0f, 32.0f, 16.0f, 16.0f, 16.0f);
    c.piece(edge, ix + iw - 16.0f, iy + ih - 16.0f, 16.0f, 16.0f, 32.0f, 32.0f, 16.0f, 16.0f);
}

// A page's round icon, in the manner of the game's: white on a light ball when it is the one
// shown, dark on a deep blue one when not.
void Overlay::drawPageIcon(const Canvas &c, int page, float x, float y, float size, bool lit) const {
    const std::string &name = m_host.menuPages[static_cast<size_t>(page)].name;
    const ImVec2 min = c.at(x, y), max = c.at(x + size, y + size);
    const ImVec2 centre((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
    const float ry = (max.y - min.y) * 0.47f, rx = (max.x - min.x) * 0.47f;
    ImDrawList *list = c.list;
    const auto ball = [&](ImVec2 at, float w, float h, ImU32 topColour, ImU32 footColour) {
        const int first = list->VtxBuffer.Size;
        list->AddEllipseFilled(at, {w, h}, IM_COL32_WHITE, 0.0f, 48);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(list, first, list->VtxBuffer.Size, {at.x, at.y - h},
                                                      {at.x, at.y + h}, topColour, footColour);
    };
    list->AddEllipseFilled(centre, {rx + c.sx * 0.9f, ry + c.sy * 0.9f}, IM_COL32(8, 14, 34, 255), 0.0f, 48);
    ball(centre, rx, ry, lit ? IM_COL32(40, 112, 196, 255) : IM_COL32(22, 58, 112, 255),
         lit ? IM_COL32(96, 188, 232, 255) : IM_COL32(62, 132, 188, 255));
    // The light on its upper half.
    ball({centre.x, centre.y - ry * 0.34f}, rx * 0.78f, ry * 0.58f,
         lit ? IM_COL32(176, 222, 240, 255) : IM_COL32(112, 172, 208, 255),
         lit ? IM_COL32(70, 154, 218, 255) : IM_COL32(44, 102, 160, 255));
    const ImU32 colour = lit ? IM_COL32(246, 250, 252, 255) : IM_COL32(12, 30, 68, 255);
    const ImU32 shade = lit ? IM_COL32(20, 66, 124, 150) : IM_COL32(150, 206, 232, 70);
    const float r = ry * 0.62f, line = std::max(1.5f, ry * 0.13f);
    const auto draw = [&](ImVec2 o, ImU32 tint) {
        const auto at = [&](float px, float py) { return ImVec2(o.x + px * r, o.y + py * r); };
        if (name == "Feel") { // a sword, point up and to the right
            list->AddTriangleFilled(at(0.98f, -0.98f), at(0.46f, -0.82f), at(0.82f, -0.46f), tint);
            const ImVec2 blade[] = {at(0.46f, -0.82f), at(0.82f, -0.46f), at(-0.20f, 0.46f), at(-0.46f, 0.20f)};
            list->AddConvexPolyFilled(blade, 4, tint);
            list->AddLine(at(-0.78f, 0.02f), at(-0.02f, 0.78f), tint, line * 1.5f);
            list->AddLine(at(-0.42f, 0.42f), at(-0.86f, 0.86f), tint, line * 1.9f);
        } else if (name == "Gameplay") { // a compass star
            list->AddCircle(o, r * 0.96f, tint, 32, line);
            for (int way = 0; way < 4; ++way) {
                const float s = way % 2 == 0 ? 0.0f : 1.0f, d = way < 2 ? -1.0f : 1.0f;
                const ImVec2 tip = at(s * d * 0.74f, (1.0f - s) * d * 0.74f);
                list->AddTriangleFilled(tip, at((1.0f - s) * 0.2f, s * 0.2f), at((s - 1.0f) * 0.2f, -s * 0.2f), tint);
            }
        } else if (name == "Remaster") { // a five-pointed star
            ImVec2 points[10];
            for (int way = 0; way < 10; ++way) {
                const float turn = (static_cast<float>(way) * 0.2f - 0.5f) * 3.14159265f, far = way % 2 == 0 ? 1.04f : 0.44f;
                points[way] = at(std::cos(turn) * far, std::sin(turn) * far + 0.06f);
            }
            list->AddConcavePolyFilled(points, 10, tint);
        } else if (name == "Graphics") { // a picture: the sun over two hills
            list->AddRect(at(-0.96f, -0.76f), at(0.96f, 0.76f), tint, r * 0.12f, line);
            list->AddCircleFilled(at(-0.44f, -0.3f), r * 0.2f, tint, 20);
            list->AddTriangleFilled(at(-0.78f, 0.58f), at(0.3f, 0.58f), at(-0.24f, 0.04f), tint);
            list->AddTriangleFilled(at(-0.16f, 0.58f), at(0.78f, 0.58f), at(0.36f, -0.36f), tint);
        } else if (name == "Game") { // the settings' window, as the game's own
            list->AddRect(at(-0.92f, -0.76f), at(0.92f, 0.76f), tint, r * 0.16f, line);
            list->AddRectFilled(at(-0.92f, -0.76f), at(0.92f, -0.36f), tint, r * 0.12f);
            for (int row = 0; row < 2; ++row) {
                const float py = -0.04f + 0.42f * static_cast<float>(row);
                list->AddLine(at(-0.62f, py), at(0.0f, py), tint, line);
                list->AddRectFilled(at(0.2f, py - 0.1f), at(0.62f, py + 0.1f), tint);
            }
        } else {
            const Icon kind = name == "Display" ? Icon::Display : name == "View" ? Icon::Camera : name == "Sound" ? Icon::Sound
                              : name == "Controls" ? Icon::Controls : name == "Extras" ? Icon::Crown : Icon::Gear;
            drawIcon(list, kind, o, ry * 1.36f, tint);
        }
    };
    draw({centre.x + c.sy * 0.7f, centre.y + c.sy * 0.7f}, shade);
    draw(centre, colour);
}

void Overlay::drawMap(const Canvas &c) const {
    const ImVec2 screen = ImGui::GetMainViewport()->Size;
    c.list->AddRectFilled({0.0f, 0.0f}, screen, kParchment);
    // The game draws its map at twice its pictures' size, side by side, in a slow pan; the hole
    // in the first is behind the panel. Wider than both, the second goes on mirrored.
    const float drift = std::sin(static_cast<float>(ImGui::GetTime()) * 0.05f) * 14.0f;
    const float left = -44.0f + drift, top = -40.0f;
    c.piece("back_01", left, top, 576.0f, 512.0f, 0.0f, 0.0f, 288.0f, 256.0f);
    c.piece("back_02", left + 576.0f, top, 512.0f, 512.0f, 0.0f, 0.0f, 256.0f, 256.0f);
    c.piece("back_02", left + 1088.0f, top, 512.0f, 512.0f, 256.0f, 0.0f, -256.0f, 256.0f);
    // Its dark corners: over the whole window, so that they have no edge of their own.
    const ImU32 clear = IM_COL32(24, 18, 36, 0), dark = IM_COL32(22, 17, 40, 170), soft = IM_COL32(24, 18, 36, 64);
    c.list->AddRectFilledMultiColor({0.0f, 0.0f}, screen, clear, soft, dark, soft);
    c.list->AddRectFilledMultiColor({0.0f, 0.0f}, {screen.x, c.oy + 110.0f * c.sy}, soft, soft, clear, clear);
}

// The map, the rail with the pages' icons, and the page's name on its plate.
void Overlay::drawBackdrop(const Canvas &c, const char *title) {
    const float foot = 448.0f;
    drawMap(c);

    // The rail: a hole a slot, its dark seen through.
    const int count = static_cast<int>(m_host.menuPages.size());
    const int slots = std::clamp(count, 8, 9);
    c.box(4.0f, 0.0f, 44.0f, foot, IM_COL32(14, 18, 32, 255));
    if (c.texture("topmenu_01")) {
        for (float x = 105.0f; x < c.wide; x += 64.0f)
            c.piece("topmenu_01", x, -1.0f, std::min(64.0f, c.wide - x), 20.0f, 107.0f, 0.0f, 64.0f, 20.0f);
        c.piece("topmenu_01", 0.0f, -1.0f, 106.0f, 75.0f, 1.0f, 0.0f, 106.0f, 75.0f);
        for (int slot = 0; slot < slots; ++slot)
            c.piece("topmenu_01", 0.0f, kSlotTop + kSlotHeight * slot, 56.0f, kSlotHeight, 1.0f, 74.0f, 56.0f, 38.0f);
        c.piece("topmenu_01", 0.0f, kSlotTop + kSlotHeight * slots, 56.0f, foot - kSlotTop - kSlotHeight * slots + 1.0f, 1.0f, 112.0f,
                56.0f, 62.0f);
    } else {
        c.box(0.0f, 0.0f, 50.0f, foot, kWood);
        c.box(0.0f, 0.0f, c.wide, 14.0f, kWood);
        c.box(50.0f, 14.0f, 2.0f, foot, kGoldEdge);
        c.box(50.0f, 13.0f, c.wide, 2.0f, kGoldEdge);
    }
    for (int page = 0; page < count && page < slots; ++page) {
        const float y = kSlotTop + 4.0f + kSlotHeight * page;
        if (page == m_pageIndex) {
            // Up in the round frame, as in the game; where it was stays dark.
            continue;
        }
        const bool over = m_mouseUsed && c.hovered(8.0f, y, 34.0f, 34.0f);
        drawPageIcon(c, page, 9.0f, y, 32.0f, over);
        if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            showPage(page);
        if (over)
            m_railName = page;
    }
    const float pop = 1.0f + 0.16f * std::max(0.0f, 1.0f - static_cast<float>(now() - m_pageTurnedAt) / 0.18f);
    const float size = 38.0f * pop;
    c.box(51.0f, 16.0f, 36.0f, 36.0f, kNavy, 18.0f);
    drawPageIcon(c, m_pageIndex, 69.0f - size * 0.5f, 34.0f - size * 0.5f, size, true);

    // The name's plate, its right end the game's double bar.
    const float plate = std::max(c.textWidth(title) + 34.0f, 106.0f);
    c.box(103.0f, 15.0f, plate - 10.0f, 25.0f, kNavy, 4.0f);
    if (c.texture("topmenu_01")) {
        c.piece("topmenu_01", 103.0f, 12.0f, plate - 14.0f, 31.0f, 76.0f, 119.0f, 8.0f, 32.0f);
        c.piece("topmenu_01", 89.0f + plate, 12.0f, 14.0f, 31.0f, 84.0f, 119.0f, 15.0f, 32.0f);
    }
    c.text(110.0f, 27.0f, title, kLetter);
}

// A line with the game's buttons in it ([l2], (A), (X)) as the player's own.
float Overlay::drawLine(const Canvas &c, float x, float middle, const std::string &line, ImU32 colour, float size,
                        bool draw) {
    struct Token {
        const char *text;
        PadInput input;
    };
    static constexpr Token kTokens[] = {{"[l1]", PadInput::L1}, {"[r1]", PadInput::R1}, {"[l2]", PadInput::L2},
                                        {"[r2]", PadInput::R2}, {"(A)", PadInput::Triangle}, {"(X)", PadInput::Cross},
                                        {"(O)", PadInput::Circle}, {"(#)", PadInput::Square}};
    const float start = x;
    const SDL_GamepadType type = displayedControllerType();
    const bool keyboard = !padInUse();
    std::string run;
    const auto flush = [&] {
        if (run.empty())
            return;
        if (draw)
            c.text(x, middle, run.c_str(), colour, size);
        x += c.textWidth(run.c_str(), size);
        run.clear();
    };
    for (size_t at = 0; at < line.size();) {
        const Token *token = nullptr;
        for (const Token &candidate : kTokens)
            if (line.compare(at, std::strlen(candidate.text), candidate.text) == 0)
                token = &candidate;
        if (!token) {
            run += line[at++];
            continue;
        }
        flush();
        at += std::strlen(token->text);
        const auto &slots = std::as_const(m_settings.pad).slots(token->input, keyboard);
        const float height = std::floor(size * 0.82f * c.sy);
        ImGui::PushFont(m_plainFont, height * 0.62f / std::max(ImGui::GetStyle().FontScaleMain, 0.01f));
        const float width = bindingChipWidth(slots[0], type, height);
        if (draw)
            drawBindingChip(c.list, slots[0], type, {c.at(x, 0.0f).x, std::floor(c.at(0.0f, middle).y - height * 0.5f)},
                            height);
        ImGui::PopFont();
        x += width / c.sx + 1.0f;
    }
    flush();
    return x - start;
}

// --- The rows.

void Overlay::showPage(int page) {
    const int count = static_cast<int>(m_host.menuPages.size());
    if (count == 0)
        return;
    page = (page % count + count) % count;
    if (page != m_pageIndex)
        m_pageTurnedAt = now();
    m_pageIndex = page;
    m_view = View::Rows;
    m_rowScroll = 0;
    m_rowIndex = 0;
    m_rowShown = -1.0f;
    m_dragging = -1;
}

void Overlay::activateRow(const MenuRow &row) {
    static constexpr std::pair<const char *, View> kViews[] = {{"bindings", View::Bindings},
                                                               {"achievements_list", View::Achievements},
                                                               {"bestiary", View::Bestiary},
                                                               {"shortcuts", View::Shortcuts},
                                                               {"about", View::About}};
    if (row.key == "quit") {
        m_quitAsk = true;
        return;
    }
    if (row.key == "problem_report") {
        const std::string path = m_host.writeReport ? m_host.writeReport() : std::string();
        if (path.empty()) {
            notify("The report could not be written", Icon::Warning, 5.0);
            return;
        }
        const std::filesystem::path file = std::filesystem::absolute(path);
        notify("Report written: " + file.filename().string() + ". Send this file", Icon::Check, 8.0);
        if (!std::getenv("DQ8_GFX_HIDDEN_WINDOW")) // a test run opens no windows
            SDL_OpenURL(("file:///" + file.parent_path().generic_string()).c_str());
        return;
    }
    for (const auto &[key, view] : kViews)
        if (row.key == key)
            openView(view);
}

void Overlay::openView(View view) {
    setMenuOpen(true);
    m_view = view;
    m_focusView = view != View::Rows;
}

// `way` -1 or 1, as left and right go; 0 for the confirming button.
void Overlay::changeRow(const MenuRow &row, int way) {
    if (row.open()) {
        if (way == 0)
            activateRow(row);
        return;
    }
    int minimum = 0, maximum = 1, step = 1;
    if (!settingRange(row.key, minimum, maximum, step))
        return;
    const int value = settingValue(row.key);
    int next = value;
    if (!row.number)
        next = way == 0 ? 1 - value : way < 0 ? 1 : 0; // On is the left button
    else if (row.names.size() == 2u)
        next = way == 0 ? 1 - value : way < 0 ? 0 : 1;
    else if (!row.names.empty())
        next = (value + (way < 0 ? maximum : 1)) % (maximum + 1);
    else
        next = std::clamp(value + way * step, minimum, maximum);
    if (next != value)
        setSettingValue(row.key, next);
}

void Overlay::drawRows(const Canvas &c, float width) {
    const MenuPage &page = m_host.menuPages[static_cast<size_t>(m_pageIndex)];
    const int count = static_cast<int>(page.rows.size());
    m_rowIndex = std::clamp(m_rowIndex, 0, std::max(count - 1, 0));
    const ImGuiIO &io = ImGui::GetIO();
    const bool busy = m_capture.active || m_gamepadNavHeld ||
                      ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    const auto pressed = [&](std::initializer_list<ImGuiKey> keys, bool repeat) {
        return !busy && std::any_of(keys.begin(), keys.end(), [&](ImGuiKey key) { return ImGui::IsKeyPressed(key, repeat); });
    };
    const bool shift = io.KeyAlt || io.KeyCtrl;
    if (!shift) {
        const int down = (pressed({ImGuiKey_DownArrow, ImGuiKey_GamepadDpadDown, ImGuiKey_S}, true) ? 1 : 0) -
                         (pressed({ImGuiKey_UpArrow, ImGuiKey_GamepadDpadUp, ImGuiKey_W}, true) ? 1 : 0);
        if (down != 0 && count > 0) {
            m_rowIndex = (m_rowIndex + down + count) % count;
            m_mouseUsed = false;
        }
        const bool left = pressed({ImGuiKey_LeftArrow, ImGuiKey_GamepadDpadLeft, ImGuiKey_A}, true);
        const bool right = pressed({ImGuiKey_RightArrow, ImGuiKey_GamepadDpadRight, ImGuiKey_D}, true);
        const bool go = pressed({ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Space, ImGuiKey_X, ImGuiKey_GamepadFaceDown}, false);
        if ((left || right || go) && count > 0) {
            m_mouseUsed = false;
            changeRow(page.rows[static_cast<size_t>(m_rowIndex)], go ? 0 : left ? -1 : 1);
        }
        const int turn = (pressed({ImGuiKey_E, ImGuiKey_PageDown, ImGuiKey_GamepadR1}, false) ? 1 : 0) -
                         (pressed({ImGuiKey_Q, ImGuiKey_PageUp, ImGuiKey_GamepadL1}, false) ? 1 : 0);
        if (turn != 0) {
            showPage(m_pageIndex + turn);
            return;
        }
    }
    if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f || ImGui::IsMouseClicked(ImGuiMouseButton_Left))
        m_mouseUsed = true;

    // One slot is the line's, under the selected row.
    const int visible = std::min(count, kSlots - 1);
    if (io.MouseWheel != 0.0f && !busy)
        m_rowScroll -= io.MouseWheel > 0.0f ? 1 : -1;
    else if (!m_mouseUsed || m_rowIndex < m_rowScroll || m_rowIndex >= m_rowScroll + visible)
        m_rowScroll = std::clamp(m_rowScroll, m_rowIndex - visible + 1, m_rowIndex);
    m_rowScroll = std::clamp(m_rowScroll, 0, count - visible);
    m_rowIndex = std::clamp(m_rowIndex, m_rowScroll, m_rowScroll + std::max(visible - 1, 0));

    const float x = kPanelX, y = kPanelY;
    drawPanel(c, x, y, width, kPanelHeight);
    c.text(x + 34.0f, y + 25.0f, page.name.c_str(), kCaption, 15.0f);

    const float target = static_cast<float>(m_rowIndex - m_rowScroll);
    m_rowShown = m_rowShown < 0.0f ? target : approach(m_rowShown, target, 28.0f);
    const float innerLeft = x + 31.0f, innerRight = x + width - (count > visible ? 40.0f : 31.0f);
    const float shift2 = count > visible ? 8.0f : 0.0f;
    const float first = x + width - kFirstButton - shift2, second = x + width - kSecondButton - shift2;
    const float slider = second + kButtonWidth - first;

    // The lines between the slots, then the selected one's light.
    for (int slot = 0; slot < kSlots - 1; ++slot) {
        const float ly = y + kRowTop + 27.0f + kRowHeight * slot;
        if (!c.piece("Itm_01", innerLeft, ly, 10.0f, 5.0f, 30.0f, 30.0f, 10.0f, 6.0f))
            c.box(innerLeft, ly + 2.0f, innerRight - innerLeft, 1.0f, IM_COL32(24, 32, 44, 255));
        c.piece("Itm_01", innerLeft + 10.0f, ly, innerRight - innerLeft - 20.0f, 5.0f, 40.0f, 30.0f, 8.0f, 6.0f);
        c.piece("Itm_01", innerRight - 10.0f, ly, 10.0f, 5.0f, 48.0f, 30.0f, 10.0f, 6.0f);
    }
    const float glow = 0.86f + 0.14f * std::sin(static_cast<float>(now()) * 4.0f);
    const float barY = y + kRowTop + 0.5f + kRowHeight * m_rowShown;
    if (!c.piece("topmenu_05a", innerLeft, barY, innerRight - innerLeft, 26.5f, 53.0f, 31.0f, 74.0f, 22.0f,
                 IM_COL32(255, 255, 255, static_cast<int>(225.0f * glow))))
        c.box(innerLeft, barY, innerRight - innerLeft, 26.5f, IM_COL32(70, 130, 190, static_cast<int>(200.0f * glow)));

    const bool clicked = !busy && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        m_dragging = -1;
    ImVec2 hand(first + 52.0f, 0.0f);
    int clickedRow = -1, clickedWay = 0;
    const auto button = [&](float bx, float middle, const char *word, bool lit, bool over) {
        if (!c.bar("Sys_01a", bx, middle - kButtonHeight * 0.5f, kButtonWidth, kButtonHeight, 0.0f, lit ? 0.0f : 26.0f, 80.0f,
                   24.0f, 14.0f, over && !lit ? IM_COL32(255, 255, 255, 255) : IM_COL32(255, 255, 255, lit ? 255 : 220)))
            c.box(bx, middle - kButtonHeight * 0.5f, kButtonWidth, kButtonHeight,
                  lit ? IM_COL32(42, 106, 178, 255) : IM_COL32(26, 32, 42, 255), 6.0f);
        const float wide = c.textWidth(word, 19.0f);
        c.text(bx + (kButtonWidth - wide) * 0.5f, middle, word, lit || over ? kLetter : kLetterDim, 19.0f);
    };
    for (int index = m_rowScroll; index < m_rowScroll + visible; ++index) {
        const MenuRow &row = page.rows[static_cast<size_t>(index)];
        const int slot = index - m_rowScroll + (index > m_rowIndex ? 1 : 0);
        const float top = y + kRowTop + kRowHeight * slot, middle = top + 13.5f;
        const bool over = m_mouseUsed && !busy && c.hovered(innerLeft, top, innerRight - innerLeft, 28.0f);
        const int value = settingValue(row.key);
        const bool named = row.number && !row.names.empty(), two = row.names.size() == 2u;
        std::string label = row.label;
        if (named && !two)
            label += " <" + row.names[static_cast<size_t>(std::clamp(value, 0, static_cast<int>(row.names.size()) - 1))] + ">";
        else if (row.number && !named)
            label += " <" + std::to_string(value) + row.suffix + ">";
        // A long one is drawn smaller rather than into its buttons.
        const float room = (row.open() ? second : first) - innerLeft - 10.0f;
        const float natural = drawLine(c, 0.0f, 0.0f, label, kLetter, kTextSize, false);
        drawLine(c, innerLeft + 5.0f, middle, label, kLetter, natural > room ? kTextSize * room / natural : kTextSize, true);

        const bool overFirst = over && c.hovered(first, top, kButtonWidth, 28.0f);
        const bool overSecond = over && c.hovered(second, top, kButtonWidth, 28.0f);
        if (row.open()) {
            button(second, middle, row.key == "quit" ? "Quit" : "Open", true, overSecond);
            if (over && clicked)
                clickedRow = index, clickedWay = 0;
        } else if (row.number && !named) {
            int minimum = 0, maximum = 1, step = 1;
            settingRange(row.key, minimum, maximum, step);
            const float part = maximum > minimum ? static_cast<float>(value - minimum) / static_cast<float>(maximum - minimum) : 0.0f;
            const float by = middle - kButtonHeight * 0.5f;
            if (!c.bar("Sys_01a", first, by, slider, kButtonHeight, 0.0f, 26.0f, 80.0f, 24.0f, 14.0f))
                c.box(first, by, slider, kButtonHeight, IM_COL32(26, 32, 42, 255), 6.0f);
            const float fill = std::max(kButtonHeight * 0.6f, slider * part);
            if (!c.bar("Sys_01a", first, by, fill, kButtonHeight, 0.0f, 0.0f, 80.0f, 24.0f, 14.0f))
                c.box(first, by, fill, kButtonHeight, IM_COL32(42, 106, 178, 255), 6.0f);
            if (over && clicked && c.hovered(first - 4.0f, top, slider + 8.0f, 28.0f))
                m_dragging = index;
            if (m_dragging == index) {
                const float where = std::clamp((io.MousePos.x - c.at(first + 5.0f, 0.0f).x) / ((slider - 10.0f) * c.sx), 0.0f, 1.0f);
                const int next = minimum + static_cast<int>(std::lround(where * static_cast<float>(maximum - minimum) / static_cast<float>(step))) * step;
                if (std::min(next, maximum) != value)
                    setSettingValue(row.key, next);
            }
        } else {
            const char *leftWord = !row.number ? "On" : two ? row.names[0].c_str() : "< Back";
            const char *rightWord = !row.number ? "Off" : two ? row.names[1].c_str() : "Next >";
            const bool leftLit = !row.number ? value != 0 : !two || value == 0;
            const bool rightLit = !row.number ? value == 0 : !two || value != 0;
            button(first, middle, leftWord, leftLit, overFirst);
            button(second, middle, rightWord, rightLit, overSecond);
            if (clicked && (overFirst || overSecond))
                clickedRow = index, clickedWay = overFirst ? -1 : 1;
        }
        if (index == m_rowIndex) {
            const bool onSecond = row.open() || (!row.number && value == 0) || (two && value == 1);
            hand = {(onSecond ? second : first) + 53.0f, middle + 5.0f};
        }
        if (over && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f || clicked) && m_dragging < 0)
            clickedRow = clickedRow < 0 && index != m_rowIndex ? index + 1000 : clickedRow;
    }
    // After the loop, as the slots move with the selection.
    if (clickedRow >= 1000)
        m_rowIndex = clickedRow - 1000;
    else if (clickedRow >= 0) {
        m_rowIndex = clickedRow;
        changeRow(page.rows[static_cast<size_t>(clickedRow)], clickedWay);
    }

    // The selected row's line, in the game's dark box.
    if (count > 0) {
        const MenuRow &row = page.rows[static_cast<size_t>(m_rowIndex)];
        const GameOption *option = hostOption(row.key);
        const bool waits = option && waitsForRestart(*option);
        const std::string line = waits ? "Changed: it takes effect at the next start." : row.hint;
        const float middle = y + kRowTop + kRowHeight * (m_rowShown + 1.0f) + 13.0f;
        const float left = innerLeft + 12.0f, wide = innerRight - innerLeft - 18.0f;
        if (!c.bar("Sys_01a", left, middle - 12.0f, wide, 24.0f, 0.0f, 26.0f, 80.0f, 24.0f, 14.0f))
            c.box(left, middle - 12.0f, wide, 24.0f, IM_COL32(18, 22, 32, 255), 6.0f);
        const float natural = drawLine(c, 0.0f, 0.0f, line, kLetter, 20.0f, false);
        const float size = natural > wide - 20.0f ? 20.0f * (wide - 20.0f) / natural : 20.0f;
        const float shown = natural * size / 20.0f;
        drawLine(c, left + (wide - shown) * 0.5f, middle, line, waits ? IM_COL32(248, 206, 112, 255) : kLetter, size, true);
    }

    if (count > visible) {
        const float sx = x + width - 37.0f, sy = y + 34.0f, sh = kPanelHeight - 70.0f;
        const float part = static_cast<float>(visible) / static_cast<float>(count);
        const float from = sh * static_cast<float>(m_rowScroll) / static_cast<float>(count);
        if (c.piece("Itm_04a", sx, sy, 10.0f, 8.0f, 84.0f, 0.0f, 10.0f, 8.0f)) {
            c.piece("Itm_04a", sx, sy + 8.0f, 10.0f, sh - 16.0f, 84.0f, 8.0f, 10.0f, 8.0f);
            c.piece("Itm_04a", sx, sy + sh - 8.0f, 10.0f, 8.0f, 84.0f, 16.0f, 10.0f, 8.0f);
            c.piece("Itm_04a", sx + 1.0f, sy + from, 8.0f, 6.0f, 94.0f, 0.0f, 8.0f, 6.0f);
            c.piece("Itm_04a", sx + 1.0f, sy + from + 6.0f, 8.0f, sh * part - 12.0f, 94.0f, 6.0f, 8.0f, 8.0f);
            c.piece("Itm_04a", sx + 1.0f, sy + from + sh * part - 6.0f, 8.0f, 6.0f, 94.0f, 14.0f, 8.0f, 6.0f);
        } else {
            c.box(sx + 2.0f, sy + from, 5.0f, sh * part, kGoldEdge, 2.0f);
        }
    }
    // The game's arrow on the chosen button; the mouse has its own.
    if (!m_mouseUsed) {
        m_handX = m_handX < 0.0f ? hand.x : approach(m_handX, hand.x, 26.0f);
        m_handY = m_handY < 0.0f ? hand.y : approach(m_handY, hand.y, 26.0f);
        drawHand(c, m_handX, m_handY);
    }
}

void Overlay::drawHand(const Canvas &c, float x, float y) const {
    if (!c.piece("topmenu_07a", x, y, 24.0f, 28.0f, 0.0f, 0.0f, 26.0f, 28.0f))
        drawCursor(c.list, c.at(x, y), 14.0f * c.sy);
}

// Beside the panel on a wide window: the game, still going, through the round glass of the
// main menu's, and the plate with what plays it.
void Overlay::drawPorthole(const Canvas &c, float left) {
    const float room = c.wide - left - 8.0f;
    if (room < 120.0f)
        return;
    const float k = std::min(room / 302.0f, 0.62f);
    const float w = 302.0f * k, h = 320.0f * k;
    const float x = left + (room - w) * 0.5f, y = 74.0f;
    const ImVec2 centre = c.at(x + w * 0.5f, y + h * 0.5f);
    const float rx = 129.0f * k * c.sx, ry = 137.0f * k * c.sy;
    c.list->AddEllipseFilled({centre.x + 5.0f * c.sx, centre.y + 7.0f * c.sy}, {w * 0.5f * c.sx, h * 0.5f * c.sy},
                             IM_COL32(20, 14, 10, 70), 0.0f, 64);
    c.list->AddEllipseFilled(centre, {rx, ry}, IM_COL32(10, 16, 40, 255), 0.0f, 64);
    if (m_preview && m_previewHeight != 0u) {
        // The picture's middle, at its own shape, cut to the glass.
        const float across = std::min(1.0f, (rx / ry) * static_cast<float>(m_previewHeight) / static_cast<float>(m_previewWidth));
        const ImTextureRef texture(static_cast<ImTextureID>(reinterpret_cast<intptr_t>(m_preview)));
        c.list->PushTexture(texture);
        const int first = c.list->VtxBuffer.Size;
        c.list->AddEllipseFilled(centre, {rx, ry}, IM_COL32_WHITE, 0.0f, 64);
        for (int i = first; i < c.list->VtxBuffer.Size; ++i) {
            ImDrawVert &vertex = c.list->VtxBuffer[i];
            vertex.uv = {0.5f + (vertex.pos.x - centre.x) / rx * 0.5f * across, 0.5f + (vertex.pos.y - centre.y) / ry * 0.5f};
        }
        c.list->PopTexture();
    }
    // The ring, a quarter of it mirrored round, with its gold bars.
    const auto quarter = [&](float px, float py, float pw, float ph, float u, float v, float uw, float vh) {
        c.piece("topmenu_01", x + px * k, y + py * k, pw * k, ph * k, u, v, uw, vh);
    };
    if (c.texture("topmenu_01")) {
        quarter(0, 0, 76, 160, 256, 184, -76, -160);
        quarter(76, 0, 75, 80, 179, 184, -75, -80);
        quarter(226, 0, 76, 160, 180, 184, 76, -160);
        quarter(151, 0, 75, 80, 105, 184, 75, -80);
        quarter(226, 160, 76, 160, 180, 24, 76, 160);
        quarter(151, 240, 75, 80, 105, 104, 75, 80);
        quarter(0, 160, 76, 160, 256, 24, -76, 160);
        quarter(76, 240, 75, 80, 179, 104, -75, 80);
    } else {
        c.list->AddEllipse(centre, {rx, ry}, kGoldEdge, 0.0f, 64, 6.0f * c.sy);
    }

    const float py = y + h + 18.0f, px = left + 4.0f, pw = room - 8.0f;
    const auto controllers = m_backend.padInput().controllers();
    const auto active = std::find_if(controllers.begin(), controllers.end(),
                                     [](const gfx::ControllerInfo &info) { return info.active; });
    // Only what needs telling: the game paused, or a controller about to run out.
    std::string note;
    if (pausing())
        note = "Paused";
    else if (active != controllers.end() && active->power == SDL_POWERSTATE_ON_BATTERY && active->batteryPercent >= 0 &&
             active->batteryPercent <= 20)
        note = "Controller battery low: " + std::to_string(active->batteryPercent) + "%";
    // The logo, as wide as the round window, with the note under it.
    ImTextureRef logo;
    ImVec2 logoSize;
    if (logoTexture(logo, logoSize) && logoSize.x > 0.0f) {
        const float high = pw * c.sx / c.sy * logoSize.y / logoSize.x;
        c.list->AddImage(logo, c.at(px, py - 4.0f), c.at(px + pw, py - 4.0f + high));
        if (!note.empty()) {
            const float wide = c.textWidth(note.c_str(), 17.0f), size = wide > pw ? 17.0f * pw / wide : 17.0f;
            c.text(px + (pw - std::min(wide, pw)) * 0.5f, py + high + 10.0f, note.c_str(), kLetter, size);
        }
        return;
    }
    // Without one, its name in a box.
    const float ph = 74.0f;
    c.box(px + 3.0f, py + 4.0f, pw, ph, IM_COL32(20, 14, 10, 80), 4.0f);
    c.box(px, py, pw, ph, kNavy, 4.0f);
    const ImVec2 min = c.at(px, py), max = c.at(px + pw, py + ph);
    c.list->AddRect(min, max, IM_COL32(60, 40, 24, 255), 4.0f * c.sy, 3.4f * c.sy);
    c.list->AddRect(min, max, kGoldEdge, 4.0f * c.sy, 1.8f * c.sy);
    const auto fitted = [&](float ty, const std::string &text, ImU32 colour, float size) {
        const float wide = c.textWidth(text.c_str(), size), space = pw - 18.0f;
        c.text(px + 10.0f, ty, text.c_str(), colour, wide > space ? size * space / wide : size);
    };
    fitted(py + (note.empty() ? 37.0f : 29.0f), m_host.name, IM_COL32(248, 206, 112, 255), 25.0f);
    if (!note.empty())
        fitted(py + 60.0f, note, kLetter, 15.0f);
}

Overlay::Canvas Overlay::screenCanvas() const {
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    Canvas c;
    c.list = ImGui::GetForegroundDrawList();
    c.art = &m_art;
    // A 4:3 picture's 512 units over the height; narrower windows go by their width.
    c.sy = std::min(viewport->Size.y / 448.0f, viewport->Size.x * 0.75f / 448.0f);
    c.sx = c.sy * (4.0f / 3.0f) / (512.0f / 448.0f);
    c.ox = 0.0f;
    c.oy = std::floor((viewport->Size.y - 448.0f * c.sy) * 0.5f);
    c.wide = viewport->Size.x / c.sx;
    return c;
}

// What the buttons do, along the foot, for what the player holds.
void Overlay::drawKeys(const Canvas &c, float left, float right) {
    const bool pad = padInUse();
    const SDL_GamepadType type = displayedControllerType();
    const auto chip = [&](SDL_GamepadButton button, SDL_Scancode key) {
        return pad ? gfx::PadBinding::button(button) : gfx::PadBinding::key(key);
    };
    struct Key {
        gfx::PadBinding binding;
        const char *what;
    };
    std::vector<Key> keys;
    if (m_view == View::Rows) {
        keys.push_back({chip(SDL_GAMEPAD_BUTTON_SOUTH, SDL_SCANCODE_RETURN), "Change"});
        keys.push_back({chip(SDL_GAMEPAD_BUTTON_EAST, SDL_SCANCODE_ESCAPE), "Back to the game"});
    } else {
        keys.push_back({chip(SDL_GAMEPAD_BUTTON_SOUTH, SDL_SCANCODE_RETURN), "Select"});
        if (m_view == View::Bindings && pad)
            keys.push_back({chip(SDL_GAMEPAD_BUTTON_WEST, SDL_SCANCODE_DELETE), "Clear"});
        keys.push_back({chip(SDL_GAMEPAD_BUTTON_EAST, SDL_SCANCODE_ESCAPE), "Back"});
    }
    const float middle = 438.0f, height = std::floor(17.0f * c.sy);
    ImGui::PushFont(m_plainFont, height * 0.62f / std::max(ImGui::GetStyle().FontScaleMain, 0.01f));
    float total = 0.0f;
    std::vector<float> widths;
    for (const Key &key : keys) {
        widths.push_back(bindingChipWidth(key.binding, type, height) / c.sx);
        ImGui::PopFont();
        total += widths.back() + 3.0f + c.textWidth(key.what, 16.0f) + 12.0f;
        ImGui::PushFont(m_plainFont, height * 0.62f / std::max(ImGui::GetStyle().FontScaleMain, 0.01f));
    }
    float x = std::max(left, right - total + 12.0f);
    for (size_t i = 0; i < keys.size(); ++i) {
        drawChip(c, keys[i].binding, type, {c.at(x, 0.0f).x, std::floor(c.at(0.0f, middle).y - height * 0.5f)}, height);
        x += widths[i] + 3.0f;
        ImGui::PopFont();
        c.text(x, middle, keys[i].what, kLetter, 16.0f);
        x += c.textWidth(keys[i].what, 16.0f) + 12.0f;
        ImGui::PushFont(m_plainFont, height * 0.62f / std::max(ImGui::GetStyle().FontScaleMain, 0.01f));
    }
    ImGui::PopFont();
}

void Overlay::drawGameMenu() {
    if (m_host.menuPages.empty())
        return;
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->Pos);
    ImGui::SetNextWindowSize(viewport->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 1.0f);
    const bool rows = m_view == View::Rows;
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoBringToFrontOnFocus |
                             ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav;
    ImGui::Begin("##launcher", nullptr, flags);
    ImGui::PopStyleVar(4);

    Canvas c = screenCanvas();
    c.list = ImGui::GetWindowDrawList();

    m_railName = -1;
    const int pages = static_cast<int>(m_host.menuPages.size());
    m_pageIndex = std::clamp(m_pageIndex, 0, pages - 1);
    static constexpr const char *kViewNames[] = {"", "Buttons and Keys", "Achievements", "Bestiary", "Shortcuts", "About"};
    const std::string title = rows ? m_host.menuPages[static_cast<size_t>(m_pageIndex)].name : kViewNames[static_cast<int>(m_view)];
    drawBackdrop(c, title.c_str());
    // The wide window's spare room goes to the panel first, then the glass.
    const bool glass = rows && c.wide >= 640.0f;
    m_glass = glass;
    const float width = !rows ? c.wide - kPanelX - 18.0f : glass ? std::min(403.0f + (c.wide - 640.0f) * 0.4f, 440.0f)
                                                                 : std::min(c.wide - kPanelX - 18.0f, 440.0f);
    const float right = kPanelX + width;

    // Which page, between the buttons that turn them.
    if (rows) {
        const bool pad = padInUse();
        const SDL_GamepadType type = displayedControllerType();
        const gfx::PadBinding before = pad ? gfx::PadBinding::button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) : gfx::PadBinding::key(SDL_SCANCODE_Q);
        const gfx::PadBinding after = pad ? gfx::PadBinding::button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) : gfx::PadBinding::key(SDL_SCANCODE_E);
        const std::string where = (m_railName >= 0 ? m_host.menuPages[static_cast<size_t>(m_railName)].name : std::string("Page")) + " " +
                                  std::to_string((m_railName >= 0 ? m_railName : m_pageIndex) + 1) + "/" + std::to_string(pages);
        const float height = std::floor(19.0f * c.sy), middle = 34.0f, textWide = c.textWidth(where.c_str(), 20.0f);
        ImGui::PushFont(m_plainFont, height * 0.62f / std::max(ImGui::GetStyle().FontScaleMain, 0.01f));
        const float wideBefore = bindingChipWidth(before, type, height) / c.sx, wideAfter = bindingChipWidth(after, type, height) / c.sx;
        const float xAfter = right - wideAfter - 4.0f, xText = xAfter - textWide - 7.0f, xBefore = xText - wideBefore - 7.0f;
        const float top = std::floor(c.at(0.0f, middle).y - height * 0.5f);
        drawChip(c, before, type, {c.at(xBefore, 0.0f).x, top}, height);
        drawChip(c, after, type, {c.at(xAfter, 0.0f).x, top}, height);
        ImGui::PopFont();
        c.text(xText, middle, where.c_str(), kLetter, 20.0f);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            if (c.hovered(xBefore - 3.0f, 22.0f, wideBefore + 6.0f, 24.0f))
                showPage(m_pageIndex - 1);
            else if (c.hovered(xAfter - 3.0f, 22.0f, wideAfter + 6.0f, 24.0f))
                showPage(m_pageIndex + 1);
        }
    }

    if (rows) {
        drawRows(c, width);
        if (glass)
            drawPorthole(c, right + 10.0f);
        drawKeys(c, kPanelX, glass ? c.wide - 12.0f : right);
    } else {
        drawPanel(c, kPanelX, kPanelY, width, kPanelHeight);
        const ImVec2 min = c.at(kPanelX + 33.0f, kPanelY + 34.0f);
        const ImVec2 max = c.at(right - 31.0f, kPanelY + kPanelHeight - 34.0f);
        ImGui::SetCursorScreenPos(min);
        // As large as the rows' letters are on this window, whatever its size.
        ImGui::PushFont(nullptr, 15.5f * c.sy / std::max(ImGui::GetStyle().FontScaleMain, 0.01f));
        ImGui::BeginChild("##view", {max.x - min.x, max.y - min.y}, ImGuiChildFlags_None);
        if (m_focusView) {
            ImGui::FocusWindow(ImGui::GetCurrentWindow());
            ImGui::NavInitWindow(ImGui::GetCurrentWindow(), false);
            ImGui::SetNavCursorVisible(true);
            m_focusView = false;
        }
        ImGui::PushItemWidth(-em(0.6f));
        switch (m_view) {
        case View::Bindings: drawControlsPage(); break;
        case View::Achievements: drawAchievementsPage(); break;
        case View::Bestiary: drawBestiaryPage(); break;
        case View::Shortcuts: drawShortcuts(); break;
        case View::About: drawAbout(); break;
        case View::Rows: break;
        }
        ImGui::PopItemWidth();
        ImGui::EndChild();
        ImGui::PopFont();
        drawKeys(c, kPanelX, right);
    }
    // The game's own arrow for the mouse, over everything.
    if (m_mouseUsed || !rows) {
        if (c.texture("topmenu_07a") && now() - m_lastMouseMotion < 4.0) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_None);
            Canvas front = c;
            front.list = ImGui::GetForegroundDrawList();
            const ImVec2 mouse = ImGui::GetIO().MousePos;
            drawHand(front, (mouse.x - c.ox) / c.sx - 1.0f, (mouse.y - c.oy) / c.sy - 1.0f);
        }
    }
    if (rows && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !m_capture.active)
        setMenuOpen(false);
    ImGui::End();
}


// --- Over the game: the frame rate, the speed, a pause and the messages, each on the plate
// the game puts a page's name on.

void Overlay::drawPlate(const Canvas &c, float x, float y, float w, float h, bool left, bool right, float alpha) const {
    const float k = h / 25.0f, end = 14.0f * k, from = left ? 10.0f * k : 0.0f, to = right ? 10.0f * k : 0.0f;
    c.box(x + from + 2.0f, y + 3.0f, w - from - to, h, IM_COL32(10, 10, 18, static_cast<int>(70.0f * alpha)), 3.0f);
    c.box(x + from, y, w - from - to, h, faded(kNavy, alpha * 0.96f), 2.0f);
    const ImU32 tint = IM_COL32(255, 255, 255, static_cast<int>(255.0f * alpha));
    if (c.texture("topmenu_01")) {
        const float top = y - 3.0f * k, tall = 31.0f * k, a = left ? end : 0.0f, b = right ? end : 0.0f;
        c.piece("topmenu_01", x + a, top, w - a - b, tall, 76.0f, 119.0f, 8.0f, 32.0f, tint);
        if (left)
            c.piece("topmenu_01", x, top, end, tall, 99.0f, 119.0f, -15.0f, 32.0f, tint);
        if (right)
            c.piece("topmenu_01", x + w - end, top, end, tall, 84.0f, 119.0f, 15.0f, 32.0f, tint);
        return;
    }
    c.box(x + from, y - 1.0f, w - from - to, 1.6f, faded(kGoldEdge, alpha));
    c.box(x + from, y + h - 0.6f, w - from - to, 1.6f, faded(kGoldEdge, alpha));
}

float Overlay::drawKeyOn(const Canvas &c, const gfx::PadBinding &binding, float x, float middle, float size, bool draw,
                         float alpha) const {
    const SDL_GamepadType type = displayedControllerType();
    const float height = std::floor(size * c.sy);
    ImGui::PushFont(m_plainFont, height * 0.62f / std::max(ImGui::GetStyle().FontScaleMain, 0.01f));
    const float width = bindingChipWidth(binding, type, height);
    if (draw)
        drawBindingChip(c.list, binding, type, {c.at(x, 0.0f).x, std::floor(c.at(0.0f, middle).y - height * 0.5f)}, height,
                        alpha);
    ImGui::PopFont();
    return width / c.sx;
}

void Overlay::drawFps() {
    m_toastTop = 0.0f;
    m_fpsLeftBottom = 0.0f;
    if (!m_settings.showFps || m_menuOpen)
        return;
    const Canvas c = screenCanvas();
    // On the picture's edge rather than over the bars around it.
    ImVec2 min, max;
    pictureBounds(min, max);
    const bool right = m_settings.fpsCorner == Corner::TopRight || m_settings.fpsCorner == Corner::BottomRight;
    const bool bottom = m_settings.fpsCorner == Corner::BottomLeft || m_settings.fpsCorner == Corner::BottomRight;
    const bool paused = pausing();
    char rate[16];
    std::snprintf(rate, sizeof(rate), paused ? "-" : "%.0f", m_fps);
    constexpr float kSize = 17.0f, kTall = 19.0f;
    const float number = c.textWidth("000", kSize), word = c.textWidth("FPS", 14.0f);
    const float w = 15.0f + number + 4.0f + word + 8.0f;
    const float edge = ((right ? max.x : min.x) - c.ox) / c.sx;
    const float top = (min.y - c.oy) / c.sy, foot = (max.y - c.oy) / c.sy;
    const float x = right ? edge - w : edge, y = bottom ? foot - kTall - 10.0f : top + 10.0f;
    drawPlate(c, x, y, w, kTall, right, !right, 1.0f);
    const ImU32 colour = paused ? kLetterDim : m_fps >= 29.0f ? kLetter : m_fps >= 20.0f ? palette::kWarn : palette::kBad;
    const float from = x + (right ? 15.0f : 8.0f);
    c.text(from + number - c.textWidth(rate, kSize), y + kTall * 0.5f, rate, colour, kSize);
    c.text(from + number + 4.0f, y + kTall * 0.5f + 1.0f, "FPS", IM_COL32(248, 206, 112, 255), 14.0f);
    if (m_settings.fpsCorner == Corner::TopRight)
        m_toastTop = y + kTall;
    if (m_settings.fpsCorner == Corner::TopLeft)
        m_fpsLeftBottom = y + kTall;
}

void Overlay::drawSpeedBadge() {
    if (!m_fastForward || m_menuOpen)
        return;
    const Canvas c = screenCanvas();
    ImVec2 min, max;
    pictureBounds(min, max);
    const std::string label = speedLabel(m_settings.fastForwardSpeed);
    const float x = (min.x - c.ox) / c.sx, y = std::max((min.y - c.oy) / c.sy, m_fpsLeftBottom) + 10.0f, tall = 19.0f;
    const float w = 8.0f + 17.0f + c.textWidth(label.c_str(), 17.0f) + 16.0f;
    drawPlate(c, x, y, w, tall, false, true, 1.0f);
    drawIcon(c.list, Icon::Speed, c.at(x + 14.0f, y + tall * 0.5f), 13.0f * c.sy, IM_COL32(248, 206, 112, 255));
    c.text(x + 25.0f, y + tall * 0.5f, label.c_str(), kLetter, 17.0f);
}

void Overlay::drawPauseBanner() {
    if (!canPause() || m_menuOpen)
        return;
    const bool background = m_settings.pauseInBackground && !m_windowFocused;
    if (!m_userPaused && !background)
        return;
    const Canvas c = screenCanvas();
    const bool key = m_userPaused;
    const gfx::PadBinding resume = gfx::PadBinding::key(SDL_SCANCODE_F2);
    const char *after = key ? "Resume" : "Goes on when you are back";
    const float title = c.textWidth("Paused", 24.0f), chip = key ? drawKeyOn(c, resume, 0.0f, 0.0f, 15.0f, false) + 4.0f : 0.0f;
    const float rest = chip + c.textWidth(after, 16.0f);
    const float w = title + rest + 18.0f + 40.0f, tall = 30.0f, x = (c.wide - w) * 0.5f, y = 224.0f - tall * 0.5f;
    drawPlate(c, x, y, w, tall, true, true, 1.0f);
    c.text(x + 20.0f, 224.0f, "Paused", IM_COL32(248, 206, 112, 255), 24.0f);
    const float next = x + 20.0f + title + 18.0f;
    if (key)
        drawKeyOn(c, resume, next, 224.0f, 15.0f, true);
    c.text(next + chip, 224.0f, after, kLetter, 16.0f);
}

void Overlay::drawToasts() {
    const double time = now();
    m_toasts.erase(std::remove_if(m_toasts.begin(), m_toasts.end(),
                                  [&](const Toast &toast) { return time - toast.startedAt > toast.duration; }),
                   m_toasts.end());
    if (m_toasts.empty())
        return;
    const Canvas c = screenCanvas();
    constexpr float kTall = 21.0f, kLead = 17.0f;
    // Under the launcher's own line of page and buttons while it is open.
    float y = m_menuOpen ? 40.0f : std::max(-c.oy / c.sy, m_toastTop) + 10.0f;
    for (const Toast &toast : m_toasts) {
        const float age = static_cast<float>(time - toast.startedAt);
        const float remaining = static_cast<float>(toast.duration) - age;
        const float alpha = std::clamp(std::min(age / 0.18f, remaining / 0.4f), 0.0f, 1.0f);
        const bool pad = padInUse();
        const gfx::PadBinding keys[2] = {
            pad ? gfx::PadBinding::button(SDL_GAMEPAD_BUTTON_START) : gfx::PadBinding::key(SDL_SCANCODE_F1),
            pad ? gfx::PadBinding::button(SDL_GAMEPAD_BUTTON_BACK) : gfx::PadBinding::key(SDL_SCANCODE_ESCAPE)};
        const char *between = pad ? "+" : "or";
        // The keys or buttons themselves, as they are on what is in hand; else a small picture.
        float lead = 17.0f;
        if (toast.menuKeys)
            lead = drawKeyOn(c, keys[0], 0.0f, 0.0f, 17.0f, false) + c.textWidth(between, 14.0f) +
                   drawKeyOn(c, keys[1], 0.0f, 0.0f, 17.0f, false) + 14.0f;
        const float natural = c.textWidth(toast.text.c_str(), 16.0f);
        const float room = c.wide - kLead - lead - 30.0f;
        const float size = natural > room ? 16.0f * room / natural : 16.0f;
        const float w = kLead + lead + natural * size / 16.0f + 10.0f;
        // In from the window's edge, which its far end stays on.
        const float x = c.wide - w * easeOut(std::min(age / 0.3f, 1.0f)), middle = y + kTall * 0.5f;
        drawPlate(c, x, y, w, kTall, true, false, alpha);
        float at = x + kLead;
        if (toast.menuKeys) {
            at += drawKeyOn(c, keys[0], at, middle, 17.0f, true, alpha) + 4.0f;
            c.text(at, middle, between, faded(kLetter, alpha), 14.0f);
            at += c.textWidth(between, 14.0f) + 4.0f;
            at += drawKeyOn(c, keys[1], at, middle, 17.0f, true, alpha) + 6.0f;
        } else {
            drawIcon(c.list, toast.icon, c.at(at + 6.0f, middle), 13.0f * c.sy, faded(IM_COL32(248, 206, 112, 255), alpha));
            at += lead;
        }
        c.text(at, middle, toast.text.c_str(), faded(kLetter, alpha), size);
        y += kTall + 9.0f;
    }
}
} // namespace dq8::ui
