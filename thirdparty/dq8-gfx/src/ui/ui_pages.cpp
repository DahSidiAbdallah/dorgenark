// The settings window's pages and the menu's other windows.
#include "ui/ui_overlay.h"

#include "gfx/backends/sdlgpu/sdlgpu_input.h"
#include "gfx/backends/sdlgpu/sdlgpu_window.h"
#include "ui/ui_canvas.h"
#include "ui/ui_style.h"
#include "ui/ui_widgets.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <cstdlib>
#include <cmath>
#include <map>
#include <cstring>
#include <cctype>
#include "imgui_internal.h"
#include <fstream>
#include <filesystem>
#include <iterator>
#include <vector>
#include <cstdio>
#include <string>

// Static: raylib, linked in the same executable, has its own copy.
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include "ui/stb_image.h"

namespace dq8::ui {
namespace {
using gfx::PadInput;

constexpr const char *kTimes = "\xC3\x97"; // U+00D7, spelled out for compilers without /utf-8
constexpr const char *kProjectUrl = "https://github.com/DahSidiAbdallah/dorgenark";
constexpr const char *kOriginalUrl = "https://github.com/victor-takai/rogue-galaxy-recomp";

ImVec4 color(ImU32 packed) { return ImGui::ColorConvertU32ToFloat4(packed); }

// `joiner` sits between the keys: "+" for a chord, "/" for either of them.
void shortcutRow(const char *const *keys, int count, const char *what, const char *joiner = "+") {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    for (int key = 0; key < count; ++key) {
        if (key != 0) {
            ImGui::SameLine(0.0f, em(0.3f));
            ImGui::AlignTextToFramePadding();
            mutedText("%s", joiner);
            ImGui::SameLine(0.0f, em(0.3f));
        }
        keycap(keys[key]);
    }
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(what);
}

std::string conflictWith(const gfx::PadConfig &config, PadInput input, bool keyboard,
                         const gfx::PadBinding &binding) {
    if (!binding.bound())
        return {};
    for (size_t other = 0; other < gfx::kPadInputCount; ++other) {
        if (static_cast<PadInput>(other) == input)
            continue;
        for (const auto &candidate : config.slots(static_cast<PadInput>(other), keyboard))
            if (candidate == binding)
                return gfx::padInputName(static_cast<PadInput>(other));
    }
    return {};
}
} // namespace

void Overlay::drawControlsPage() {
    const auto controllers = m_backend.padInput().controllers();
    sectionHeader("Devices");
    if (beginSettings("devices")) {
        gfx::PadConfig config = m_settings.pad;
        bool changed = false;
        settingRow("Keyboard", "Plays alongside the controller.");
        changed |= toggle("keyboard", &config.keyboardEnabled);

        settingRow("Controller", "Which controller plays the game.");
        std::string preview = "Any connected controller";
        if (config.controllers == gfx::ControllerSelection::None) {
            preview = "No controller";
        } else if (config.controllers == gfx::ControllerSelection::One) {
            const bool connected = std::any_of(controllers.begin(), controllers.end(),
                                               [](const auto &c) { return c.active; });
            preview = config.controllerName + (connected ? "" : "  (not connected)");
        }
        if (ImGui::BeginCombo("##controller", preview.c_str())) {
            if (ImGui::Selectable("Any connected controller", config.controllers == gfx::ControllerSelection::Any)) {
                config.controllers = gfx::ControllerSelection::Any;
                changed = true;
            }
            for (size_t index = 0; index < controllers.size(); ++index) {
                const auto &controller = controllers[index];
                ImGui::PushID(static_cast<int>(index));
                // Identical controllers share a GUID, so the device in use is
                // what marks the choice, and the pick remembers the device.
                const bool chosen = config.controllers == gfx::ControllerSelection::One && controller.active;
                if (ImGui::Selectable(controller.name.c_str(), chosen)) {
                    config.controllers = gfx::ControllerSelection::One;
                    config.controllerGuid = controller.guid;
                    config.controllerSerial = controller.serial;
                    config.controllerName = controller.name;
                    config.controllerInstance = controller.id;
                    changed = true;
                }
                ImGui::PopID();
            }
            if (ImGui::Selectable("No controller", config.controllers == gfx::ControllerSelection::None)) {
                config.controllers = gfx::ControllerSelection::None;
                changed = true;
            }
            ImGui::EndCombo();
        }
        endSettings();
        if (changed)
            setPadConfig(config);
    }

    // What is plugged in, and what of it plays.
    if (controllers.empty()) {
        mutedText("No controller connected. Plug one in or pair it; it is picked up at once.");
    } else {
        for (const auto &controller : controllers) {
            ImGui::PushID(&controller);
            icon(Icon::Controls, em(1.1f), controller.active ? palette::kGold : palette::kTextMuted);
            ImGui::SameLine(0.0f, em(0.5f));
            ImGui::TextUnformatted(controller.name.c_str());
            ImGui::SameLine(0.0f, em(0.6f));
            mutedText("%s", controllerFamilyName(controller.type));
            if (controller.batteryPercent >= 0 && (controller.power == SDL_POWERSTATE_ON_BATTERY ||
                                                   controller.power == SDL_POWERSTATE_CHARGING)) {
                ImGui::SameLine(0.0f, em(0.6f));
                mutedText("%d%%%s", controller.batteryPercent,
                          controller.power == SDL_POWERSTATE_CHARGING ? " charging" : "");
            }
            ImGui::SameLine(0.0f, em(0.6f));
            ImGui::TextColored(color(controller.active ? palette::kGood : palette::kTextMuted), "%s",
                               controller.active ? "In use" : "Not used");
            ImGui::PopID();
        }
    }

    sectionHeader("Buttons");
    {
        const float width = ImGui::GetContentRegionAvail().x;
        const ImVec2 size(std::min(width * 0.56f, em(16.0f)), std::min(width * 0.56f, em(16.0f)) * 0.62f);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::Dummy(size);
        drawPadDiagram(ImGui::GetWindowDrawList(), at, size, m_backend.padInput().preview(), m_hoveredInput);
        ImGui::SameLine(0.0f, em(1.2f));
        ImGui::BeginGroup();
        ImGui::Dummy(ImVec2(0.0f, em(0.6f)));
        ImGui::TextUnformatted("Test your bindings");
        ImGui::PushTextWrapPos(0.0f);
        mutedText("%s", "Press anything: the pad lights up with what the game would read.");
        if (padInUse())
            mutedText("%s on a binding changes it; %s clears it.", padButtonName(SDL_GAMEPAD_BUTTON_SOUTH).c_str(),
                      padButtonName(SDL_GAMEPAD_BUTTON_WEST).c_str());
        else
            mutedText("%s", "Click a binding to change it; right-click to clear it.");
        ImGui::PopTextWrapPos();
        ImGui::EndGroup();
    }
    ImGui::Dummy(ImVec2(0.0f, em(0.2f)));
    if (ImGui::BeginTabBar("##bindings")) {
        const auto pick = [&](int tab) {
            return m_selectBindings == tab ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
        };
        if (ImGui::BeginTabItem("Controller", nullptr, pick(0))) {
            m_keyboardBindings = false;
            drawBindingTable(false);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Keyboard", nullptr, pick(1))) {
            m_keyboardBindings = true;
            drawBindingTable(true);
            ImGui::EndTabItem();
        }
        m_selectBindings = -1;
        ImGui::EndTabBar();
    }

}

void Overlay::drawBindingTable(bool keyboard) {
    const SDL_GamepadType type = displayedControllerType();
    const float chip = std::floor(ImGui::GetFrameHeight() * 0.92f);
    PadInput hovered = PadInput::Count;
    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_PadOuterX;
    if (ImGui::BeginTable(keyboard ? "##keys" : "##buttons", 3, flags)) {
        ImGui::TableSetupColumn("PS2", ImGuiTableColumnFlags_WidthStretch, 1.25f);
        ImGui::TableSetupColumn(keyboard ? "Key" : "Button", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Alternate", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, color(palette::kTextMuted));
        ImGui::TableHeadersRow();
        ImGui::PopStyleColor();
        for (size_t index = 0; index < gfx::kPadInputCount; ++index) {
            const auto input = static_cast<PadInput>(index);
            ImGui::TableNextRow(ImGuiTableRowFlags_None, chip + em(0.35f));
            ImGui::TableNextColumn();
            ImDrawList *list = ImGui::GetWindowDrawList();
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const ImVec2 name = ImGui::CalcTextSize(gfx::padInputName(input));
            ImGui::Dummy(ImVec2(chip + em(0.6f) + name.x, chip));
            drawPadGlyph(list, input, ImVec2(at.x + chip * 0.5f, at.y + chip * 0.5f), chip * 0.9f);
            list->AddText(ImVec2(at.x + chip + em(0.6f), std::floor(at.y + (chip - name.y) * 0.5f)), palette::kText,
                          gfx::padInputName(input));

            for (int slot = 0; slot < static_cast<int>(gfx::kBindingSlots); ++slot) {
                ImGui::TableNextColumn();
                const gfx::PadBinding binding = m_settings.pad.slots(input, keyboard)[slot];
                ImGui::PushID(static_cast<int>(index * gfx::kBindingSlots + slot));
                const ImVec2 cell = ImGui::GetCursorScreenPos();
                const float cellWidth = ImGui::GetContentRegionAvail().x;
                if (ImGui::InvisibleButton("##bind", ImVec2(cellWidth, chip), ImGuiButtonFlags_EnableNav))
                    beginBindingCapture(input, keyboard, slot);
                const bool over = ImGui::IsItemHovered() || ImGui::IsItemFocused();
                // Cleared by a right-click, or X (Square) or Delete on the cursor.
                const bool clear = ImGui::IsItemFocused() && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false) ||
                                                             ImGui::IsKeyPressed(ImGuiKey_Delete, false) ||
                                                             ImGui::IsKeyPressed(ImGuiKey_Backspace, false));
                if (clear || ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                    gfx::PadConfig config = m_settings.pad;
                    config.slots(input, keyboard)[slot] = {};
                    setPadConfig(config);
                }
                if (over)
                    list->AddRectFilled(ImVec2(cell.x - em(0.2f), cell.y - em(0.12f)),
                                        ImVec2(cell.x + cellWidth, cell.y + chip + em(0.12f)), palette::kHover,
                                        ImGui::GetStyle().FrameRounding);
                drawBindingChip(list, binding, type, ImVec2(cell.x + em(0.2f), cell.y), chip,
                                binding.bound() ? 1.0f : 0.7f);
                const std::string clash = conflictWith(m_settings.pad, input, keyboard, binding);
                if (!clash.empty()) {
                    const float x = cell.x + em(0.2f) + bindingChipWidth(binding, type, chip) + em(0.7f);
                    drawIcon(list, Icon::Warning, ImVec2(x, cell.y + chip * 0.5f), em(0.95f), palette::kWarn);
                }
                if (ImGui::BeginItemTooltip()) {
                    ImGui::TextUnformatted(bindingLabel(binding, type).c_str());
                    if (!clash.empty())
                        ImGui::TextColored(color(palette::kWarn), "Also bound to %s", clash.c_str());
                    mutedText("%s", "Click to change, right-click to clear");
                    ImGui::EndTooltip();
                }
                ImGui::PopID();
            }
            if (ImGui::TableGetHoveredRow() == ImGui::TableGetRowIndex())
                hovered = input;
        }
        ImGui::EndTable();
    }
    m_hoveredInput = hovered;
    ImGui::Dummy(ImVec2(0.0f, em(0.2f)));
    if (iconButton(keyboard ? "Restore default keys" : "Restore default buttons", Icon::Reset)) {
        gfx::PadConfig config = m_settings.pad;
        const gfx::PadConfig defaults = gfx::PadConfig::defaults();
        (keyboard ? config.keyboard : config.controller) = keyboard ? defaults.keyboard : defaults.controller;
        setPadConfig(config);
        notify(keyboard ? "Keys restored" : "Buttons restored", Icon::Check);
    }
}

// The Bestiary page (Rogue Galaxy: added; from the Deck Galaxy fork) and
// what it needs: menu text as it is, a combo with the menu's arrow, and an
// in-memory RGBA picture as a texture.
namespace {
const char *L(const char *text) { return text; }

bool beginCombo(const char *id, const char *preview) {
    ImDrawList *list = ImGui::GetWindowDrawList();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float width = ImGui::CalcItemWidth(), height = ImGui::GetFrameHeight();
    const bool open = ImGui::BeginCombo(id, preview, ImGuiComboFlags_NoArrowButton);
    const ImVec2 centre(pos.x + width - height * 0.6f, pos.y + height * 0.5f);
    const float e = height * 0.13f;
    list->PathLineTo(ImVec2(centre.x - e * 1.4f, centre.y - e * 0.7f + (open ? e : 0.0f)));
    list->PathLineTo(ImVec2(centre.x, centre.y + e * 0.7f - (open ? e : 0.0f)));
    list->PathLineTo(ImVec2(centre.x + e * 1.4f, centre.y - e * 0.7f + (open ? e : 0.0f)));
    list->PathStroke(ImGui::GetColorU32(palette::kTextMuted), 1.8f);
    return open;
}

bool rgbaTexture(const char *key, int width, int height, const unsigned char *rgba, ImTextureRef &texture,
                 ImVec2 &size) {
    static std::map<std::string, ImTextureData *> pictures;
    ImTextureData *&data = pictures[key];
    if (!data) {
        if (!rgba || width <= 0 || height <= 0)
            return false;
        data = IM_NEW(ImTextureData)();
        data->Create(ImTextureFormat_RGBA32, width, height);
        std::memcpy(data->GetPixels(), rgba, static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
        ImGui::RegisterUserTexture(data);
    }
    texture = data->GetTexRef();
    size = ImVec2(static_cast<float>(data->Width), static_cast<float>(data->Height));
    return true;
}
} // namespace

namespace {
// A PNG or JPG on disk as a texture (the achievements' badges), cached by
// path; a file not there yet (still downloading) is asked for again.
bool fileTexture(const char *path, ImTextureRef &texture, ImVec2 &size) {
    struct Picture {
        bool tried = false;
        ImTextureData *data = nullptr;
    };
    static std::map<std::string, Picture> pictures;
    Picture &picture = pictures[path];
    if (!picture.tried) {
        std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
        const std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (bytes.empty())
            return false;
        picture.tried = true;
        int width = 0, height = 0, channels = 0;
        unsigned char *pixels =
            stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, &channels, 4);
        if (pixels && width > 0 && height > 0) {
            picture.data = IM_NEW(ImTextureData)();
            picture.data->Create(ImTextureFormat_RGBA32, width, height);
            std::memcpy(picture.data->GetPixels(), pixels, static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
            ImGui::RegisterUserTexture(picture.data);
        }
        if (pixels)
            stbi_image_free(pixels);
    }
    if (!picture.data)
        return false;
    texture = picture.data->GetTexRef();
    size = ImVec2(static_cast<float>(picture.data->Width), static_cast<float>(picture.data->Height));
    return true;
}
} // namespace

void Overlay::drawAchievementsPage() {
    const AchievementAccount account = m_host.achievementAccount ? m_host.achievementAccount() : AchievementAccount{};
    // Signing in turns the option on and signing out turns it off, from here
    // (the first time the page is drawn only notes who is signed in).
    if (m_achievementsSignedInKnown && account.signedIn != m_achievementsSignedIn)
        setGameOptionValue("achievements", account.signedIn);
    m_achievementsSignedIn = account.signedIn;
    m_achievementsSignedInKnown = true;
    const ImVec4 gold = ImGui::ColorConvertU32ToFloat4(palette::kGold);
    const ImVec4 muted = ImGui::ColorConvertU32ToFloat4(palette::kTextMuted);
    const ImVec4 good = ImGui::ColorConvertU32ToFloat4(palette::kGood);
    const ImVec4 bad = ImGui::ColorConvertU32ToFloat4(palette::kBad);

    // First the switch, alone while it is off. Turned on, a player not yet
    // signed in gets the sign-in fields, and one signed in gets the account and
    // the list. Its switch before its name, and its help across the whole width
    // (the settings table keeps a help in the name's column).
    const auto option = std::find_if(m_host.gameOptions.begin(), m_host.gameOptions.end(),
                                     [](const GameOption &candidate) { return candidate.key == "achievements"; });
    if (option == m_host.gameOptions.end())
        return;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("RetroAchievements");
    ImGui::SameLine(0.0f, em(1.0f));
    if (bool on = gameOption(*option); toggle("achievements", &on))
        setGameOptionValue(option->key, on);
    if (!gameOption(*option))
        mutedText("%s", "Off. Turn it on to sign in and earn achievements as you play.");
    if (!gameOption(*option))
        return;

    sectionHeader("RetroAchievements account");
    ImGui::PushTextWrapPos(0.0f);
    if (account.signedIn) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(good, L("Signed in as %s"), account.user.c_str());
        ImGui::SameLine(0.0f, em(1.0f));
        if (ImGui::Button(L("Sign out")) && m_host.achievementSignOut)
            m_host.achievementSignOut();
    } else {
        ImGui::InputTextWithHint("##ra-user", L("RetroAchievements user"), m_raUser, sizeof m_raUser);
        ImGui::InputTextWithHint("##ra-password", L("Password"), m_raPassword, sizeof m_raPassword,
                                 ImGuiInputTextFlags_Password);
        const bool ready = !account.busy && m_raUser[0] != '\0' && m_raPassword[0] != '\0';
        ImGui::BeginDisabled(!ready);
        if (iconButton("Sign in", Icon::Check, true) && m_host.achievementSignIn) {
            m_host.achievementSignIn(m_raUser, m_raPassword);
            std::memset(m_raPassword, 0, sizeof m_raPassword); // kept nowhere
        }
        ImGui::EndDisabled();
    }
    if (!account.message.empty())
        ImGui::TextColored(account.failed ? bad : muted, "%s", L(account.message.c_str()));
    if (!account.signedIn)
        mutedText("The password is sent once to retroachievements.org and never kept; only a connection token "
                  "is, on this machine.");
    ImGui::PopTextWrapPos();
    if (!account.signedIn)
        return;

    const AchievementList list = m_host.achievements ? m_host.achievements() : AchievementList{};
    sectionHeader("Achievements");
    ImGui::PushTextWrapPos(0.0f);
    uint32_t earnedPoints = 0u, totalPoints = 0u;
    for (const AchievementRow &row : list.rows) {
        totalPoints += row.points;
        if (row.earned)
            earnedPoints += row.points;
    }
    mutedText("%s", L(list.summary.c_str()));
    if (!list.rows.empty()) {
        mutedText("%u of %u points", earnedPoints, totalPoints);
        ImGui::Checkbox(L("Only the ones still to earn"), &m_achievementsLockedOnly);
    }
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0.0f, em(0.3f)));
    const float side = em(3.2f);
    for (size_t i = 0; i < list.rows.size(); ++i) {
        const AchievementRow &row = list.rows[i];
        if (m_achievementsLockedOnly && row.earned)
            continue;
        ImGui::PushID(static_cast<int>(i));
        // A row the cursor can stop on, so the controller scrolls the page
        // along the list; its picture and texts are drawn over it.
        const ImVec2 corner = ImGui::GetCursorScreenPos();
        ImGui::SetNextItemAllowOverlap();
        ImGui::Selectable("##row", false, ImGuiSelectableFlags_None, ImVec2(0.0f, side));
        const ImVec2 after = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos(corner);
        // The badge, as on RetroAchievements' page: the colour one once
        // earned, the grey one before.
        ImTextureRef badge;
        ImVec2 badgePixels;
        if (!row.badge.empty() && fileTexture(row.badge.c_str(), badge, badgePixels))
            ImGui::Image(badge, ImVec2(side, side));
        else
            ImGui::Dummy(ImVec2(side, side));
        if (row.earned)
            ImGui::GetWindowDrawList()->AddRect(corner, ImVec2(corner.x + side, corner.y + side), palette::kGold, 3.0f,
                                                2.0f);
        ImGui::SameLine(0.0f, em(0.8f));
        ImGui::BeginGroup();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(row.earned ? gold : ImGui::GetStyleColorVec4(ImGuiCol_Text), "%s", row.title.c_str());
        ImGui::SameLine();
        ImGui::TextColored(muted, "(%u)", row.points);
        if (!row.progress.empty()) {
            ImGui::SameLine();
            ImGui::TextColored(gold, "%s", row.progress.c_str());
        }
        ImGui::TextColored(muted, "%s", row.description.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndGroup();
        ImGui::SetCursorScreenPos(after);
        ImGui::PopID();
    }
    // An item after the last move of the cursor: without one ImGui put a
    // message of its own over the page.
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
}

bool Overlay::drawModelIcon(const Canvas &c, const std::string &model, float x, float y, float size, ImU32 tint) {
    if (model.empty() || !m_host.bestiaryMonsterIcon)
        return false;
    auto it = m_bestiaryMonsterIcons.find(model);
    if (it == m_bestiaryMonsterIcons.end()) {
        static int madeAt = -1;
        if (madeAt == ImGui::GetFrameCount())
            return false;
        madeAt = ImGui::GetFrameCount();
        MonsterIconCache entry;
        const BestiaryAtlas picture = m_host.bestiaryMonsterIcon(model);
        if (picture.width > 0 && picture.height > 0 && !picture.rgba.empty()) {
            ImVec2 shape{};
            entry.ready = rgbaTexture(("bestiary_mon_" + model).c_str(), picture.width, picture.height, picture.rgba.data(),
                                      entry.tex, shape);
        }
        it = m_bestiaryMonsterIcons.emplace(model, entry).first;
    }
    if (!it->second.ready)
        return false;
    const ImVec2 min = c.at(x, y);
    c.list->AddImage(it->second.tex, min, {min.x + size * c.sy, min.y + size * c.sy}, {0.0f, 0.0f}, {1.0f, 1.0f}, tint);
    return true;
}

void Overlay::loadItemIcons() {
    if (!m_bestiaryAtlasTried && m_host.bestiaryIcons) {
        m_bestiaryAtlasTried = true;
        const BestiaryAtlas atlas = m_host.bestiaryIcons();
        if (atlas.width > 0 && atlas.height > 0 && !atlas.rgba.empty())
            m_bestiaryAtlasReady = rgbaTexture("bestiary_icons", atlas.width, atlas.height, atlas.rgba.data(),
                                               m_bestiaryAtlasTex, m_bestiaryAtlasSize);
    }
}

void Overlay::drawBestiaryPage() {
    if (!m_host.bestiary)
        return;

    loadItemIcons();
    if (!m_bestiaryPortraitsTried && m_host.bestiaryPortraits) {
        m_bestiaryPortraitsTried = true;
        const BestiaryAtlas atlas = m_host.bestiaryPortraits();
        if (atlas.width > 0 && atlas.height > 0 && !atlas.rgba.empty())
            m_bestiaryPortraitsReady = rgbaTexture("bestiary_portraits", atlas.width, atlas.height, atlas.rgba.data(),
                                                   m_bestiaryPortraitsTex, m_bestiaryPortraitsSize);
    }

    const double t = now();
    if (m_bestiaryAt < 0.0 || t - m_bestiaryAt > 0.5) {
        m_bestiaryCache = m_host.bestiary();
        m_bestiaryAt = t;
    }

    const ImVec4 muted = ImGui::ColorConvertU32ToFloat4(palette::kTextMuted);

    if (!m_bestiaryCache.ready) {
        ImGui::Dummy(ImVec2(0.0f, em(0.4f)));
        ImGui::PushTextWrapPos(0.0f);
        mutedText("%s", L("Start or load a game to view the bestiary."));
        ImGui::PopTextWrapPos();
        return;
    }

    static constexpr const char *kTabs[] = {"Monsters", "Items", "Weapons", "Fusion"};
    ImGui::Dummy(ImVec2(0.0f, em(0.2f)));
    segmented("bestiary_tab", &m_bestiaryTab, kTabs, 4);
    ImGui::Dummy(ImVec2(0.0f, em(0.3f)));

    static constexpr const char *kCharaNames[] = {
        "Jaster", "Deego", "Simon", "Kisala", "Steve", "Lilika", "Jupis", "Zegram",
    };
    // Horizontal offset (u) of each 54x64 portrait in Pty_01 (512x64):
    // in the characters' own order.
    static constexpr float kPortraitU[8] = {0.0f, 54.0f, 108.0f, 162.0f, 216.0f, 270.0f, 324.0f, 378.0f};
    const auto drawCharaPortrait = [&](ImDrawList *dl, int charaIndex, ImVec2 pos, float h) -> float {
        if (!m_bestiaryPortraitsReady || charaIndex < 0 || charaIndex >= 8 || m_bestiaryPortraitsSize.x <= 0.0f ||
            m_bestiaryPortraitsSize.y <= 0.0f)
            return 0.0f;
        const float w = std::floor(h * (54.0f / 64.0f));
        const ImVec2 uv0(kPortraitU[charaIndex] / m_bestiaryPortraitsSize.x, 0.0f);
        const ImVec2 uv1((kPortraitU[charaIndex] + 54.0f) / m_bestiaryPortraitsSize.x,
                         64.0f / m_bestiaryPortraitsSize.y);
        dl->AddImage(m_bestiaryPortraitsTex, pos, ImVec2(pos.x + w, pos.y + h), uv0, uv1);
        return w;
    };
    if (m_bestiaryTab == 2 || m_bestiaryTab == 3) {
        const float comboW = em(11.5f);
        const float kindW = em(9.0f);
        ImGui::SetNextItemWidth(std::max(em(8.0f), ImGui::GetContentRegionAvail().x - comboW - kindW - em(1.2f)));
        ImGui::InputTextWithHint("##bestiary-search", L("Search..."), m_bestiarySearch, sizeof m_bestiarySearch);
        ImGui::SameLine(0.0f, em(0.6f));
        ImGui::SetNextItemWidth(comboW);
        const char *preview = m_bestiaryChara == 0 ? L("All characters") : kCharaNames[m_bestiaryChara - 1];
        if (beginCombo("##bestiary-chara", preview)) {
            if (ImGui::Selectable(L("All characters"), m_bestiaryChara == 0))
                m_bestiaryChara = 0;
            const float faceH = std::floor(em(1.45f));
            for (int c = 0; c < 8; ++c) {
                ImGui::PushID(c);
                const ImVec2 pos = ImGui::GetCursorScreenPos();
                if (ImGui::Selectable("##chara", m_bestiaryChara == c + 1, 0, ImVec2(0.0f, faceH)))
                    m_bestiaryChara = c + 1;
                ImDrawList *cdl = ImGui::GetWindowDrawList();
                const float fw = drawCharaPortrait(cdl, c, pos, faceH);
                const float textY = pos.y + std::floor((faceH - ImGui::GetTextLineHeight()) * 0.5f);
                cdl->AddText(ImVec2(pos.x + (fw > 0.0f ? fw + em(0.45f) : em(0.2f)), textY),
                             ImGui::GetColorU32(ImGuiCol_Text), kCharaNames[c]);
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine(0.0f, em(0.6f));
        ImGui::SetNextItemWidth(kindW);
        static constexpr const char *kKindLabels[] = {"All types", "Main", "Sub"};
        if (beginCombo("##bestiary-kind", L(kKindLabels[m_bestiaryWeaponKind]))) {
            for (int k = 0; k < 3; ++k) {
                if (ImGui::Selectable(L(kKindLabels[k]), m_bestiaryWeaponKind == k))
                    m_bestiaryWeaponKind = k;
            }
            ImGui::EndCombo();
        }
    } else {
        ImGui::SetNextItemWidth(std::max(em(12.0f), ImGui::GetContentRegionAvail().x - em(11.5f)));
        ImGui::InputTextWithHint("##bestiary-search", L("Search..."), m_bestiarySearch, sizeof m_bestiarySearch);
        ImGui::SameLine(0.0f, em(0.6f));
        ImGui::Checkbox(L("Defeated only"), &m_bestiaryDefeatedOnly);
    }

    std::string needle;
    for (const char *p = m_bestiarySearch; *p; ++p)
        needle.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(*p))));
    const auto matches = [&](const std::string &haystack) {
        if (needle.empty())
            return true;
        std::string lower;
        lower.reserve(haystack.size());
        for (char c : haystack)
            lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        return lower.find(needle) != std::string::npos;
    };

    const ImGuiTableFlags tableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
                                       ImGuiTableFlags_PadOuterX | ImGuiTableFlags_SizingStretchProp;
    const float iconSize = std::floor(em(1.3f));
    const float lineH = ImGui::GetTextLineHeight();
    const float cellRowH = std::max(lineH, iconSize) + em(0.22f);
    const float colGap = em(0.9f);
    const ImU32 textCol = ImGui::GetColorU32(ImGuiCol_Text);

    // Draws `text` inside `[pos.x, pos.x + maxW]`, scrolling smoothly back and
    // forth if the text is wider than `maxW`.
    const auto drawMarquee = [&](ImDrawList *dl, ImVec2 pos, float maxW, ImU32 col, const char *text) {
        if (maxW <= 1.0f)
            return;
        const float textW = ImGui::CalcTextSize(text).x;
        if (textW <= maxW) {
            dl->AddText(pos, col, text);
            return;
        }
        const float overflow = textW - maxW;
        const float speed = std::max(16.0f, em(2.2f));
        const double pause = 1.2;
        const double travel = static_cast<double>(overflow) / static_cast<double>(speed);
        const double cycle = 2.0 * (pause + travel);
        const double phase = std::fmod(t, cycle);
        float offset = 0.0f;
        if (phase < pause)
            offset = 0.0f;
        else if (phase < pause + travel)
            offset = static_cast<float>((phase - pause) * speed);
        else if (phase < 2.0 * pause + travel)
            offset = overflow;
        else
            offset = overflow - static_cast<float>((phase - 2.0 * pause - travel) * speed);
        dl->PushClipRect(ImVec2(pos.x, pos.y - 1.0f), ImVec2(pos.x + maxW, pos.y + lineH + 2.0f), true);
        dl->AddText(ImVec2(pos.x - std::floor(offset), pos.y), col, text);
        dl->PopClipRect();
    };

    const auto drawIconAt = [&](ImDrawList *dl, int iconId, ImVec2 pos, float px) -> bool {
        if (!m_bestiaryAtlasReady || iconId < 0 || m_bestiaryAtlasSize.x <= 0.0f || m_bestiaryAtlasSize.y <= 0.0f)
            return false;
        const int group = iconId / 1000;
        const int page = (iconId % 1000) / 100;
        int idx = (iconId % 100) - 1;
        if (idx < 0 || idx >= 65)
            idx = 0;
        int sheetX = 0, sheetY = 0;
        if (group == 1) {
            const int p = (page >= 1 && page < 10) ? (page - 1) : 0;
            sheetX = (p & 3) * 256;
            sheetY = ((p >> 2) + 1) * 256;
        } else if (group == 2) {
            const int p = (page >= 1 && page < 6) ? (page - 1) : 0;
            sheetX = p * 256;
            sheetY = 0;
        } else if (group == 3) {
            const int p = (page >= 1 && page < 6) ? (page - 1) : 0;
            sheetX = p * 256;
            sheetY = 768;
        } else {
            return false;
        }
        const int cell = (iconId == 0x8FD) ? 40 : 32;
        const int u = sheetX + (idx & 7) * cell;
        const int v = sheetY + ((idx >> 3) & 7) * cell;
        if (u + cell > static_cast<int>(m_bestiaryAtlasSize.x) || v + cell > static_cast<int>(m_bestiaryAtlasSize.y))
            return false;
        const ImVec2 uv0(static_cast<float>(u) / m_bestiaryAtlasSize.x, static_cast<float>(v) / m_bestiaryAtlasSize.y);
        const ImVec2 uv1(static_cast<float>(u + cell) / m_bestiaryAtlasSize.x,
                         static_cast<float>(v + cell) / m_bestiaryAtlasSize.y);
        dl->AddImage(m_bestiaryAtlasTex, pos, ImVec2(pos.x + px, pos.y + px), uv0, uv1);
        return true;
    };

    int monsterRendersThisFrame = 0;
    const auto drawMonsterIconAt = [&](ImDrawList *dl, const std::string &modelName, ImVec2 pos, float px) -> bool {
        if (modelName.empty() || !m_host.bestiaryMonsterIcon)
            return false;
        const ImVec2 maxPos(pos.x + px, pos.y + px);
        if (!ImGui::IsRectVisible(pos, maxPos))
            return true; // reserve space without rendering off-screen models
        auto it = m_bestiaryMonsterIcons.find(modelName);
        if (it == m_bestiaryMonsterIcons.end()) {
            if (monsterRendersThisFrame >= 4)
                return true;
            ++monsterRendersThisFrame;
            MonsterIconCache entry;
            const BestiaryAtlas atlas = m_host.bestiaryMonsterIcon(modelName);
            if (atlas.width > 0 && atlas.height > 0 && !atlas.rgba.empty()) {
                ImVec2 sz{};
                const std::string texKey = "bestiary_mon_" + modelName;
                entry.ready =
                    rgbaTexture(texKey.c_str(), atlas.width, atlas.height, atlas.rgba.data(), entry.tex, sz);
            }
            it = m_bestiaryMonsterIcons.emplace(modelName, entry).first;
        }
        if (it->second.ready) {
            dl->AddImage(it->second.tex, pos, maxPos);
            return true;
        }
        return false;
    };

    if (m_bestiaryTab == 0) {
        size_t defeatedCount = 0;
        for (const BestiaryMonster &m : m_bestiaryCache.monsters)
            if (m.defeated > 0)
                ++defeatedCount;
        mutedText(L("%zu monsters (%zu defeated)"), m_bestiaryCache.monsters.size(), defeatedCount);
        ImGui::Dummy(ImVec2(0.0f, em(0.2f)));

        size_t shown = 0;
        if (ImGui::BeginTable("##bestiary-monsters", 2, tableFlags)) {
            ImGui::TableSetupColumn(L("Monster"), ImGuiTableColumnFlags_WidthStretch, 0.32f);
            ImGui::TableSetupColumn(L("Possible drops"), ImGuiTableColumnFlags_WidthStretch, 0.68f);
            ImGui::PushStyleColor(ImGuiCol_Text, muted);
            ImGui::TableHeadersRow();
            ImGui::PopStyleColor();

            for (size_t i = 0; i < m_bestiaryCache.monsters.size(); ++i) {
                const BestiaryMonster &monster = m_bestiaryCache.monsters[i];
                if (m_bestiaryDefeatedOnly && monster.defeated <= 0)
                    continue;
                bool ok = matches(monster.name);
                if (!ok) {
                    for (const BestiaryDrop &drop : monster.drops) {
                        if (matches(drop.itemName)) {
                            ok = true;
                            break;
                        }
                    }
                }
                if (!ok)
                    continue;
                ++shown;
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                // Focusable span so controller D-pad/stick scrolls the table smoothly.
                ImGui::SetNextItemAllowOverlap();
                ImGui::Selectable("##mon", false, ImGuiSelectableFlags_SpanAllColumns, ImVec2(0.0f, 0.0f));
                ImGui::SameLine(0.0f, 0.0f);
                ImDrawList *dl = ImGui::GetWindowDrawList();
                const float monIcon = std::floor(em(1.45f));
                const ImVec2 monOrigin = ImGui::GetCursorScreenPos();
                const float monAvailW = ImGui::GetContentRegionAvail().x;
                float monX = monOrigin.x;
                if (drawMonsterIconAt(dl, monster.modelName, ImVec2(monX, monOrigin.y), monIcon)) {
                    if (monster.defeated > 0)
                        dl->AddCircleFilled(ImVec2(monX + monIcon - em(0.15f), monOrigin.y + monIcon - em(0.15f)),
                                            em(0.22f), palette::kGold);
                    monX += monIcon + em(0.45f);
                } else {
                    const float badgeR = em(0.26f);
                    if (monster.defeated > 0)
                        dl->AddCircleFilled(ImVec2(monX + badgeR, monOrigin.y + monIcon * 0.5f), badgeR,
                                            palette::kGold);
                    else
                        dl->AddCircle(ImVec2(monX + badgeR, monOrigin.y + monIcon * 0.5f), badgeR, palette::kTextMuted,
                                      0, 1.3f);
                    monX += em(0.9f);
                }
                const float monW = std::max(0.0f, monOrigin.x + monAvailW - monX);
                const float monTextY = monOrigin.y + std::floor((monIcon - lineH) * 0.5f);
                if (monster.defeated > 0) {
                    char countBuf[24];
                    std::snprintf(countBuf, sizeof(countBuf), "%s%d", kTimes, monster.defeated);
                    const float countW = ImGui::CalcTextSize(countBuf).x;
                    const float nameW = std::max(0.0f, monW - countW - em(0.35f));
                    drawMarquee(dl, ImVec2(monX, monTextY), nameW, palette::kGold, monster.name.c_str());
                    dl->AddText(ImVec2(monX + std::min(ImGui::CalcTextSize(monster.name.c_str()).x, nameW) + em(0.35f),
                                       monTextY),
                                palette::kTextMuted, countBuf);
                } else {
                    drawMarquee(dl, ImVec2(monX, monTextY), monW, textCol, monster.name.c_str());
                }
                ImGui::Dummy(ImVec2(monAvailW, std::max(lineH, monIcon)));

                ImGui::TableNextColumn();
                if (monster.drops.empty()) {
                    ImGui::TextColored(muted, "\xE2\x80\x94");
                } else {
                    const float availW = ImGui::GetContentRegionAvail().x;
                    const float cellW = std::floor(std::max(em(6.0f), (availW - colGap) * 0.5f));
                    const size_t rows = (monster.drops.size() + 1u) / 2u;
                    const ImVec2 origin = ImGui::GetCursorScreenPos();
                    const float iconPad = em(0.35f);
                    const float pctPad = em(0.35f);
                    for (size_t d = 0; d < monster.drops.size(); ++d) {
                        const BestiaryDrop &drop = monster.drops[d];
                        const size_t r = d / 2u;
                        const size_t c = d % 2u;
                        const float x = origin.x + static_cast<float>(c) * (cellW + colGap);
                        const float y = origin.y + static_cast<float>(r) * cellRowH;
                        float cursorX = x;
                        if (drawIconAt(dl, drop.iconId, ImVec2(cursorX, y + std::floor((cellRowH - iconSize) * 0.5f)),
                                       iconSize))
                            cursorX += iconSize + iconPad;
                        char pct[16];
                        std::snprintf(pct, sizeof(pct), "%d%%", drop.ratePercent);
                        const float pctW = ImGui::CalcTextSize(pct).x;
                        const float textY = y + std::floor((cellRowH - lineH) * 0.5f);
                        const float nameW = std::max(0.0f, (x + cellW) - cursorX - pctW - pctPad);
                        drawMarquee(dl, ImVec2(cursorX, textY), nameW, textCol, drop.itemName.c_str());
                        dl->AddText(ImVec2(x + cellW - pctW, textY), palette::kTextMuted, pct);
                    }
                    ImGui::Dummy(ImVec2(availW, static_cast<float>(rows) * cellRowH));
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (shown == 0) {
            ImGui::Dummy(ImVec2(0.0f, em(0.3f)));
            mutedText("%s", L("No matching entries."));
        }
    } else if (m_bestiaryTab == 1) {
        mutedText(L("%zu items"), m_bestiaryCache.items.size());
        ImGui::Dummy(ImVec2(0.0f, em(0.2f)));

        size_t shown = 0;
        if (ImGui::BeginTable("##bestiary-items", 2, tableFlags)) {
            ImGui::TableSetupColumn(L("Item"), ImGuiTableColumnFlags_WidthStretch, 0.32f);
            ImGui::TableSetupColumn(L("Dropped by"), ImGuiTableColumnFlags_WidthStretch, 0.68f);
            ImGui::PushStyleColor(ImGuiCol_Text, muted);
            ImGui::TableHeadersRow();
            ImGui::PopStyleColor();

            std::vector<const BestiaryItemSource *> visibleSources;
            for (size_t i = 0; i < m_bestiaryCache.items.size(); ++i) {
                const BestiaryItem &item = m_bestiaryCache.items[i];
                visibleSources.clear();
                bool nameMatch = matches(item.name);
                bool sourceMatch = false;
                for (const BestiaryItemSource &src : item.sources) {
                    if (m_bestiaryDefeatedOnly && src.monsterDefeated <= 0)
                        continue;
                    visibleSources.push_back(&src);
                    if (matches(src.monsterName))
                        sourceMatch = true;
                }
                if (visibleSources.empty() || (!nameMatch && !sourceMatch))
                    continue;
                ++shown;
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::SetNextItemAllowOverlap();
                ImGui::Selectable("##item", false, ImGuiSelectableFlags_SpanAllColumns, ImVec2(0.0f, 0.0f));
                ImGui::SameLine(0.0f, 0.0f);
                ImDrawList *dl = ImGui::GetWindowDrawList();
                const float itemIcon = std::floor(em(1.45f));
                const ImVec2 itemOrigin = ImGui::GetCursorScreenPos();
                const float itemAvailW = ImGui::GetContentRegionAvail().x;
                float itemX = itemOrigin.x;
                if (drawIconAt(dl, item.iconId, ImVec2(itemX, itemOrigin.y), itemIcon))
                    itemX += itemIcon + em(0.45f);
                drawMarquee(dl, ImVec2(itemX, itemOrigin.y + std::floor((itemIcon - lineH) * 0.5f)),
                            std::max(0.0f, itemOrigin.x + itemAvailW - itemX), textCol, item.name.c_str());
                ImGui::Dummy(ImVec2(itemAvailW, std::max(lineH, itemIcon)));

                ImGui::TableNextColumn();
                const float availW = ImGui::GetContentRegionAvail().x;
                const float cellW = std::floor(std::max(em(6.0f), (availW - colGap) * 0.5f));
                const size_t rows = (visibleSources.size() + 1u) / 2u;
                const ImVec2 origin = ImGui::GetCursorScreenPos();
                const float pctPad = em(0.35f);
                const float iconPad = em(0.35f);
                for (size_t s = 0; s < visibleSources.size(); ++s) {
                    const BestiaryItemSource &src = *visibleSources[s];
                    const size_t r = s / 2u;
                    const size_t c = s % 2u;
                    const float x = origin.x + static_cast<float>(c) * (cellW + colGap);
                    const float y = origin.y + static_cast<float>(r) * cellRowH;
                    float cursorX = x;
                    if (drawMonsterIconAt(dl, src.modelName,
                                          ImVec2(cursorX, y + std::floor((cellRowH - iconSize) * 0.5f)), iconSize))
                        cursorX += iconSize + iconPad;
                    char pct[16];
                    std::snprintf(pct, sizeof(pct), "%d%%", src.ratePercent);
                    const float pctW = ImGui::CalcTextSize(pct).x;
                    const float textY = y + std::floor((cellRowH - lineH) * 0.5f);
                    const float nameW = std::max(0.0f, (x + cellW) - cursorX - pctW - pctPad);
                    drawMarquee(dl, ImVec2(cursorX, textY), nameW, src.monsterDefeated > 0 ? palette::kGold : textCol,
                                src.monsterName.c_str());
                    dl->AddText(ImVec2(x + cellW - pctW, textY), palette::kTextMuted, pct);
                }
                ImGui::Dummy(ImVec2(availW, static_cast<float>(rows) * cellRowH));
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if (shown == 0) {
            ImGui::Dummy(ImVec2(0.0f, em(0.3f)));
            mutedText("%s", L("No matching entries."));
        }
    } else if (m_bestiaryTab == 2) {
        size_t totalShown = 0;
        for (const BestiaryWeapon &w : m_bestiaryCache.weapons) {
            if (m_bestiaryChara != 0 && w.charaIndex != m_bestiaryChara - 1)
                continue;
            if ((m_bestiaryWeaponKind == 1 && w.subWeapon) || (m_bestiaryWeaponKind == 2 && !w.subWeapon))
                continue;
            if (!matches(w.name) && (w.charaIndex < 0 || w.charaIndex >= 8 || !matches(kCharaNames[w.charaIndex])))
                continue;
            ++totalShown;
        }
        mutedText(L("%zu weapons"), totalShown);
        ImGui::Dummy(ImVec2(0.0f, em(0.2f)));

        if (totalShown == 0) {
            mutedText("%s", L("No matching entries."));
        } else {
            ImDrawList *dl = ImGui::GetWindowDrawList();
            const float availW = ImGui::GetContentRegionAvail().x;
            const float cellW = std::floor(std::max(em(8.0f), (availW - colGap) * 0.5f));
            const float iconPad = em(0.4f);
            const float atkPad = em(0.4f);
            const float wRowH = std::max(lineH, iconSize) + em(0.28f);

            std::vector<const BestiaryWeapon *> mainW, subW;
            const auto drawWeaponGrid = [&](const char *subLabel, const std::vector<const BestiaryWeapon *> &list,
                                            int idBase) {
                if (list.empty())
                    return;
                mutedText("%s", L(subLabel));
                ImGui::Dummy(ImVec2(0.0f, em(0.1f)));
                const size_t rows = (list.size() + 1u) / 2u;
                for (size_t r = 0; r < rows; ++r) {
                    ImGui::PushID(idBase + static_cast<int>(r));
                    const ImVec2 rowOrigin = ImGui::GetCursorScreenPos();
                    ImGui::SetNextItemAllowOverlap();
                    ImGui::Selectable("##wrow", false, ImGuiSelectableFlags_None, ImVec2(availW, wRowH));
                    if (r % 2u == 1u)
                        dl->AddRectFilled(rowOrigin, ImVec2(rowOrigin.x + availW, rowOrigin.y + wRowH),
                                          IM_COL32(255, 255, 255, 8));
                    for (size_t c = 0; c < 2u; ++c) {
                        const size_t idx = r * 2u + c;
                        if (idx >= list.size())
                            break;
                        const BestiaryWeapon &w = *list[idx];
                        const float x = rowOrigin.x + static_cast<float>(c) * (cellW + colGap);
                        const float y = rowOrigin.y;
                        float cursorX = x + em(0.2f);
                        if (drawIconAt(dl, w.iconId, ImVec2(cursorX, y + std::floor((wRowH - iconSize) * 0.5f)),
                                       iconSize))
                            cursorX += iconSize + iconPad;
                        char atk[20];
                        std::snprintf(atk, sizeof(atk), "ATK %d", w.attack);
                        const float atkW = ImGui::CalcTextSize(atk).x;
                        const float textY = y + std::floor((wRowH - lineH) * 0.5f);
                        const float nameW = std::max(0.0f, (x + cellW) - cursorX - atkW - atkPad);
                        drawMarquee(dl, ImVec2(cursorX, textY), nameW, textCol, w.name.c_str());
                        dl->AddText(ImVec2(x + cellW - atkW, textY), palette::kGold, atk);
                    }
                    ImGui::PopID();
                }
                ImGui::Dummy(ImVec2(0.0f, em(0.25f)));
            };

            for (int c = 0; c < 8; ++c) {
                if (m_bestiaryChara != 0 && m_bestiaryChara - 1 != c)
                    continue;
                mainW.clear();
                subW.clear();
                const bool charaMatch = matches(kCharaNames[c]);
                for (const BestiaryWeapon &w : m_bestiaryCache.weapons) {
                    if (w.charaIndex != c)
                        continue;
                    if ((m_bestiaryWeaponKind == 1 && w.subWeapon) || (m_bestiaryWeaponKind == 2 && !w.subWeapon))
                        continue;
                    if (!charaMatch && !matches(w.name))
                        continue;
                    (w.subWeapon ? subW : mainW).push_back(&w);
                }
                if (mainW.empty() && subW.empty())
                    continue;
                ImGui::Dummy(ImVec2(0.0f, em(0.25f)));
                const float hdrH = std::floor(em(2.2f));
                const ImVec2 hdrPos = ImGui::GetCursorScreenPos();
                const float fw = drawCharaPortrait(dl, c, hdrPos, hdrH);
                const float textX = hdrPos.x + (fw > 0.0f ? fw + em(0.6f) : 0.0f);
                ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.15f);
                const float titleH = ImGui::GetTextLineHeight();
                dl->AddText(ImVec2(textX, hdrPos.y + std::floor((hdrH - titleH) * 0.5f)), palette::kGold,
                            kCharaNames[c]);
                ImGui::PopFont();
                dl->AddLine(ImVec2(hdrPos.x, hdrPos.y + hdrH + em(0.15f)),
                            ImVec2(hdrPos.x + availW, hdrPos.y + hdrH + em(0.15f)), IM_COL32(255, 255, 255, 22), 1.0f);
                ImGui::Dummy(ImVec2(availW, hdrH + em(0.35f)));
                drawWeaponGrid("Main weapons", mainW, c * 1000);
                drawWeaponGrid("Sub weapons", subW, c * 1000 + 500);
            }
        }
    } else {
        const int weaponCount = static_cast<int>(m_bestiaryCache.weapons.size());
        if (m_bestiaryFusionInput < -1 || m_bestiaryFusionInput >= weaponCount)
            m_bestiaryFusionInput = -1;
        if (m_bestiaryFusionOutput < -1 || m_bestiaryFusionOutput >= weaponCount)
            m_bestiaryFusionOutput = -1;
        if (m_bestiaryChara != 0) {
            if (m_bestiaryFusionInput >= 0 && m_bestiaryCache.weapons[m_bestiaryFusionInput].charaIndex != m_bestiaryChara - 1)
                m_bestiaryFusionInput = -1;
            if (m_bestiaryFusionOutput >= 0 && m_bestiaryCache.weapons[m_bestiaryFusionOutput].charaIndex != m_bestiaryChara - 1)
                m_bestiaryFusionOutput = -1;
        }
        if (m_bestiaryWeaponKind != 0) {
            const bool wantSub = m_bestiaryWeaponKind == 2;
            if (m_bestiaryFusionInput >= 0 && m_bestiaryCache.weapons[m_bestiaryFusionInput].subWeapon != wantSub)
                m_bestiaryFusionInput = -1;
            if (m_bestiaryFusionOutput >= 0 && m_bestiaryCache.weapons[m_bestiaryFusionOutput].subWeapon != wantSub)
                m_bestiaryFusionOutput = -1;
        }

        // Input and Output weapon dropdown selectors + Reset button.
        ImGui::Dummy(ImVec2(0.0f, em(0.2f)));
        const float availW = ImGui::GetContentRegionAvail().x;
        const float resetW = ImGui::CalcTextSize(L("Reset")).x + ImGui::GetStyle().FramePadding.x * 2.0f + em(0.4f);
        const float gap = em(0.6f);
        const float selectorW = std::floor(std::max(em(9.0f), (availW - resetW - gap * 2.0f) * 0.5f));

        const auto drawWeaponCombo = [&](const char *id, const char *anyLabel, int &selected, int otherSelected) {
            ImGui::SetNextItemWidth(selectorW);
            std::string previewStr = selected >= 0 ? m_bestiaryCache.weapons[selected].name : std::string(L(anyLabel));
            if (beginCombo(id, previewStr.c_str())) {
                if (ImGui::Selectable(L(anyLabel), selected == -1))
                    selected = -1;
                const float itemH = std::max(lineH, iconSize) + em(0.15f);
                const int restrictChara =
                    otherSelected >= 0 ? m_bestiaryCache.weapons[otherSelected].charaIndex : (m_bestiaryChara - 1);
                const bool restrictKind = otherSelected >= 0 || m_bestiaryWeaponKind != 0;
                const bool wantSub = otherSelected >= 0 ? m_bestiaryCache.weapons[otherSelected].subWeapon
                                                        : (m_bestiaryWeaponKind == 2);
                for (int wi = 0; wi < weaponCount; ++wi) {
                    const BestiaryWeapon &w = m_bestiaryCache.weapons[wi];
                    if (restrictChara >= 0 && w.charaIndex != restrictChara)
                        continue;
                    if (restrictKind && w.subWeapon != wantSub)
                        continue;
                    ImGui::PushID(wi);
                    const ImVec2 pos = ImGui::GetCursorScreenPos();
                    if (ImGui::Selectable("##wopt", selected == wi, 0, ImVec2(0.0f, itemH)))
                        selected = wi;
                    ImDrawList *cdl = ImGui::GetWindowDrawList();
                    float cx = pos.x + em(0.15f);
                    if (drawIconAt(cdl, w.iconId, ImVec2(cx, pos.y + std::floor((itemH - iconSize) * 0.5f)), iconSize))
                        cx += iconSize + em(0.35f);
                    const float ty = pos.y + std::floor((itemH - lineH) * 0.5f);
                    char label[128];
                    if (restrictChara < 0 && w.charaIndex >= 0 && w.charaIndex < 8)
                        std::snprintf(label, sizeof(label), "%s (%s)", w.name.c_str(), kCharaNames[w.charaIndex]);
                    else
                        std::snprintf(label, sizeof(label), "%s", w.name.c_str());
                    cdl->AddText(ImVec2(cx, ty), textCol, label);
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
        };

        drawWeaponCombo("##fusion-in", "Input: Any", m_bestiaryFusionInput, m_bestiaryFusionOutput);
        ImGui::SameLine(0.0f, gap);
        drawWeaponCombo("##fusion-out", "Output: Any", m_bestiaryFusionOutput, m_bestiaryFusionInput);
        ImGui::SameLine(0.0f, gap);
        const bool hasFilter = m_bestiaryFusionInput >= 0 || m_bestiaryFusionOutput >= 0 ||
                               m_bestiaryWeaponKind != 0 || m_bestiarySearch[0] != '\0';
        ImGui::BeginDisabled(!hasFilter);
        if (ImGui::Button(L("Reset"), ImVec2(resetW, 0.0f))) {
            m_bestiaryFusionInput = -1;
            m_bestiaryFusionOutput = -1;
            m_bestiaryWeaponKind = 0;
            m_bestiarySearch[0] = '\0';
        }
        ImGui::EndDisabled();

        // Filter fusions according to character, weapon kind, input, output and search text.
        std::vector<const BestiaryFusion *> filtered;
        filtered.reserve(m_bestiaryCache.fusions.size());
        for (const BestiaryFusion &f : m_bestiaryCache.fusions) {
            if (f.inputA < 0 || f.inputA >= weaponCount || f.inputB < 0 || f.inputB >= weaponCount || f.output < 0 ||
                f.output >= weaponCount)
                continue;
            if (m_bestiaryChara != 0 && f.charaIndex != m_bestiaryChara - 1)
                continue;
            if ((m_bestiaryWeaponKind == 1 && f.subWeapon) || (m_bestiaryWeaponKind == 2 && !f.subWeapon))
                continue;
            if (m_bestiaryFusionInput >= 0 && f.inputA != m_bestiaryFusionInput && f.inputB != m_bestiaryFusionInput)
                continue;
            if (m_bestiaryFusionOutput >= 0 && f.output != m_bestiaryFusionOutput)
                continue;
            if (!needle.empty()) {
                const bool ok = matches(m_bestiaryCache.weapons[f.inputA].name) ||
                                matches(m_bestiaryCache.weapons[f.inputB].name) ||
                                matches(m_bestiaryCache.weapons[f.output].name) ||
                                (f.charaIndex >= 0 && f.charaIndex < 8 && matches(kCharaNames[f.charaIndex]));
                if (!ok)
                    continue;
            }
            filtered.push_back(&f);
        }

        const bool bothSelected = m_bestiaryFusionInput >= 0 && m_bestiaryFusionOutput >= 0;
        ImGui::Dummy(ImVec2(0.0f, em(0.15f)));
        if (bothSelected && !filtered.empty())
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(palette::kGold), L("%zu fusions — fuse with highlighted weapon"),
                               filtered.size());
        else
            mutedText(L("%zu fusions"), filtered.size());
        ImGui::Dummy(ImVec2(0.0f, em(0.2f)));

        if (filtered.empty()) {
            mutedText("%s", L("No matching entries."));
        } else if (ImGui::BeginTable("##bestiary-fusions", 3, tableFlags)) {
            ImGui::TableSetupColumn(L("Input 1"), ImGuiTableColumnFlags_WidthStretch, 0.33f);
            ImGui::TableSetupColumn(L(bothSelected ? "Fuse with" : "Input 2"), ImGuiTableColumnFlags_WidthStretch, 0.33f);
            ImGui::TableSetupColumn(L("Result"), ImGuiTableColumnFlags_WidthStretch, 0.34f);
            ImGui::PushStyleColor(ImGuiCol_Text, muted);
            ImGui::TableHeadersRow();
            ImGui::PopStyleColor();

            const float fRowH = std::max(lineH, iconSize) + em(0.24f);
            const auto drawWeaponCell = [&](const BestiaryWeapon &w, int prefixKind, ImU32 nameCol, bool bonusStar) {
                ImDrawList *dl = ImGui::GetWindowDrawList();
                const ImVec2 origin = ImGui::GetCursorScreenPos();
                const float cellAvail = ImGui::GetContentRegionAvail().x;
                float cx = origin.x;
                const float ty = origin.y + std::floor((fRowH - lineH) * 0.5f);
                if (prefixKind == 1) {
                    dl->AddText(ImVec2(cx, ty), palette::kTextMuted, "+");
                    cx += ImGui::CalcTextSize("+").x + em(0.3f);
                } else if (prefixKind == 2) {
                    const float aw = em(0.65f);
                    const float midY = std::floor(origin.y + fRowH * 0.5f) + 0.5f;
                    const float ah = em(0.24f);
                    dl->AddLine(ImVec2(cx, midY), ImVec2(cx + aw, midY), palette::kTextMuted, 1.4f);
                    dl->AddLine(ImVec2(cx + aw - ah, midY - ah), ImVec2(cx + aw, midY), palette::kTextMuted, 1.4f);
                    dl->AddLine(ImVec2(cx + aw - ah, midY + ah), ImVec2(cx + aw, midY), palette::kTextMuted, 1.4f);
                    cx += aw + em(0.35f);
                }
                if (drawIconAt(dl, w.iconId, ImVec2(cx, origin.y + std::floor((fRowH - iconSize) * 0.5f)), iconSize))
                    cx += iconSize + em(0.35f);
                char atkBuf[20];
                std::snprintf(atkBuf, sizeof(atkBuf), bonusStar ? "* %d" : "%d", w.attack);
                const float atkW = ImGui::CalcTextSize(atkBuf).x;
                const float nameW = std::max(0.0f, (origin.x + cellAvail) - cx - atkW - em(0.35f));
                drawMarquee(dl, ImVec2(cx, ty), nameW, nameCol, w.name.c_str());
                dl->AddText(ImVec2(origin.x + cellAvail - atkW, ty),
                            bonusStar ? palette::kGold : palette::kTextMuted, atkBuf);
                ImGui::Dummy(ImVec2(cellAvail, fRowH));
            };

            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(filtered.size()), fRowH + ImGui::GetStyle().CellPadding.y * 2.0f);
            while (clipper.Step()) {
                for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                    const BestiaryFusion &f = *filtered[row];
                    int firstIdx = f.inputA;
                    int secondIdx = f.inputB;
                    if (m_bestiaryFusionInput >= 0 && secondIdx == m_bestiaryFusionInput && firstIdx != m_bestiaryFusionInput)
                        std::swap(firstIdx, secondIdx);
                    ImGui::PushID(row);
                    ImGui::TableNextRow(ImGuiTableRowFlags_None, fRowH);
                    ImGui::TableNextColumn();
                    ImGui::SetNextItemAllowOverlap();
                    ImGui::Selectable("##frow", false, ImGuiSelectableFlags_SpanAllColumns, ImVec2(0.0f, fRowH));
                    ImGui::SameLine(0.0f, 0.0f);
                    drawWeaponCell(m_bestiaryCache.weapons[firstIdx], 0,
                                   m_bestiaryFusionInput >= 0 ? palette::kTextMuted : textCol, false);

                    ImGui::TableNextColumn();
                    drawWeaponCell(m_bestiaryCache.weapons[secondIdx], 1,
                                   bothSelected ? palette::kGold : textCol, false);

                    ImGui::TableNextColumn();
                    drawWeaponCell(m_bestiaryCache.weapons[f.output], 2,
                                   palette::kGold, f.bonus);
                    ImGui::PopID();
                }
            }
            ImGui::EndTable();
        }
    }
}

bool Overlay::logoTexture(ImTextureRef &texture, ImVec2 &size) const {
    if (rgbaTexture("logo", 0, 0, nullptr, texture, size))
        return true;
    int width = 0, height = 0, channels = 0;
    unsigned char *pixels = m_host.logo.empty() ? nullptr
                                                : stbi_load_from_memory(m_host.logo.data(), static_cast<int>(m_host.logo.size()),
                                                                        &width, &height, &channels, 4);
    const bool ok = pixels && rgbaTexture("logo", width, height, pixels, texture, size);
    if (pixels)
        stbi_image_free(pixels);
    return ok;
}

void Overlay::drawAbout() {
    ImTextureRef logo;
    ImVec2 logoSize;
    const bool hasLogo = logoTexture(logo, logoSize) && logoSize.y > 0.0f;
    if (hasLogo) {
        ImGui::Image(logo, ImVec2(em(5.6f) * logoSize.x / logoSize.y, em(5.6f)));
        ImGui::SameLine(0.0f, em(0.9f));
    }
    ImGui::BeginGroup();
    if (!hasLogo) { // the logo says the name
        ImGui::PushFont(nullptr, ImGui::GetFontSize() / ImGui::GetStyle().FontScaleMain * 1.9f);
        ImGui::TextColored(color(palette::kGold), "%s", m_host.name.c_str());
        ImGui::PopFont();
    }
    mutedText("%s", "An unofficial PC port of Rogue Galaxy");
    const auto newer = m_host.newerRelease ? m_host.newerRelease() : std::pair<std::string, std::string>{};
    if (!newer.first.empty()) {
        ImGui::TextColored(color(palette::kGold), "Version %s is out", newer.first.c_str());
        // In sight at once, and chosen: Enter or A is enough.
        if (m_host.updateGame) {
            if (iconButton(("Update to " + newer.first).c_str(), Icon::Reset, true) && !m_host.updateGame())
                SDL_OpenURL(newer.second.c_str());
        } else if (iconButton(("Get version " + newer.first).c_str(), Icon::Link, true))
            SDL_OpenURL(newer.second.c_str());
        ImGui::SetItemDefaultFocus();
    }
    // Started by RecompLauncher, which installs every release: the game's own check is off then.
    if (const char *launcher = std::getenv("RECOMPLAUNCHER"); launcher && std::strcmp(launcher, "1") == 0)
        mutedText("%s", "RecompLauncher keeps this up to date");
    ImGui::EndGroup();
    ImGui::Dummy(ImVec2(0.0f, em(0.3f)));
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted("Rogue Galaxy for PlayStation 2, recompiled to run as a PC program. It plays from your own "
                           "copy of the game, and this menu's pictures and letters are read from that copy too.");
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0.0f, em(0.3f)));
    if (beginSettings("about")) {
        settingRow("Version");
        if (m_host.revision.empty())
            ImGui::TextUnformatted(m_host.version.c_str());
        else
            ImGui::Text("%s (%s)", m_host.version.c_str(), m_host.revision.c_str());
        settingRow("Built on");
        ImGui::TextUnformatted("Rogue Galaxy Recompiled, by victor-takai");
        settingRow("Also from");
        ImGui::TextUnformatted("PS2Recomp, DQ8-Recompiled, Deck Galaxy");
        settingRow("Renderer");
        ImGui::Text("SDL GPU (%s), %u%s", m_backend.driverName().c_str(), m_backend.activeResolutionScale(), kTimes);
        const int sdl = SDL_GetVersion();
        settingRow("Libraries");
        ImGui::Text("SDL %d.%d.%d, Dear ImGui %s", SDL_VERSIONNUM_MAJOR(sdl), SDL_VERSIONNUM_MINOR(sdl),
                    SDL_VERSIONNUM_MICRO(sdl), IMGUI_VERSION);
        endSettings();
    }
    ImGui::Dummy(ImVec2(0.0f, em(0.3f)));
    if (iconButton("Project page", Icon::Link, newer.first.empty()))
        SDL_OpenURL(kProjectUrl);
    ImGui::SameLine();
    if (iconButton("Original project", Icon::Link, false))
        SDL_OpenURL(kOriginalUrl);
    ImGui::Dummy(ImVec2(0.0f, em(0.2f)));
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.84f);
    ImGui::PushTextWrapPos(0.0f);
    mutedText("%s", "Rogue Galaxy is a trademark of Sony Interactive Entertainment. This project is not "
                    "affiliated with Sony or Level-5, and includes nothing from the game.");
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
}

void Overlay::drawShortcuts() {
    const auto table = [](const char *id) {
        if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_None))
            return false;
        ImGui::TableSetupColumn("keys", ImGuiTableColumnFlags_WidthFixed, em(8.5f));
        ImGui::TableSetupColumn("what", ImGuiTableColumnFlags_WidthStretch);
        return true;
    };
    sectionHeader("Keyboard");
    if (table("##keys")) {
        static constexpr const char *kOpen[] = {"F1", "Esc"}, *kPages[] = {"Q", "E"}, *kF2[] = {"F2"}, *kF3[] = {"F3"},
                                    *kShiftF3[] = {"Shift", "F3"}, *kF4[] = {"F4"}, *kF6[] = {"F6"}, *kF11[] = {"F11"},
                                    *kF12[] = {"F12"}, *kShiftF12[] = {"Shift", "F12"};
        shortcutRow(kOpen, 2, "Open or close this menu", "/");
        shortcutRow(kPages, 2, "Previous or next page", "/");
        if (canPause())
            shortcutRow(kF2, 1, "Pause or resume the game");
        shortcutRow(kF3, 1, "Show the frame rate");
        if (canChangeSpeed())
            shortcutRow(kF4, 1, "Fast-forward");
        shortcutRow(kF6, 1, "Free camera");
        shortcutRow(kF11, 1, "Full screen");
        shortcutRow(kF12, 1, "Screenshot of the game");
        shortcutRow(kShiftF12, 2, "Screenshot with the menu");
        shortcutRow(kShiftF3, 2, "Renderer statistics");
        ImGui::EndTable();
    }
    sectionHeader("Controller");
    if (table("##pad")) {
        const SDL_GamepadType type = displayedControllerType();
        const auto row = [&](std::initializer_list<SDL_GamepadButton> buttons, const char *what, const char *joiner = "+") {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            bool first = true;
            for (const SDL_GamepadButton button : buttons) {
                if (!first) {
                    ImGui::SameLine(0.0f, em(0.3f));
                    ImGui::AlignTextToFramePadding();
                    mutedText("%s", joiner);
                    ImGui::SameLine(0.0f, em(0.3f));
                }
                first = false;
                const auto binding = gfx::PadBinding::button(button);
                const float height = std::floor(ImGui::GetFrameHeight());
                ImGui::PushFont(m_plainFont, height * 0.62f / std::max(ImGui::GetStyle().FontScaleMain, 0.01f));
                const ImVec2 min = ImGui::GetCursorScreenPos();
                drawBindingChip(ImGui::GetWindowDrawList(), binding, type, min, height);
                const float width = bindingChipWidth(binding, type, height);
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(width, height));
            }
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(what);
        };
        row({SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_BACK}, "Open or close this menu");
        row({SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}, "Previous or next page", "/");
        row({SDL_GAMEPAD_BUTTON_EAST}, "Back");
        row({SDL_GAMEPAD_BUTTON_WEST}, "Clear a button in Buttons and Keys");
        ImGui::EndTable();
    }
    ImGui::Dummy(ImVec2(0.0f, em(0.4f)));
    if (iconButton("Open the screenshots folder", Icon::Folder)) {
        std::error_code error;
        std::filesystem::create_directories(screenshotFolder(), error);
        SDL_OpenURL(("file://" + screenshotFolder()).c_str());
    }
}

void Overlay::drawStats() {
    const double time = now();
    if (m_statsAt < 0.0 || time - m_statsAt > 0.5) {
        m_statsPrevious = m_stats;
        m_stats = m_backend.stats();
        m_statsSpan = m_statsAt < 0.0 ? 0.0 : time - m_statsAt;
        m_statsAt = time;
    }
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(viewport->WorkPos.x + em(0.8f), viewport->WorkPos.y + em(0.8f)), ImGuiCond_FirstUseEver);
    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                             ImGuiWindowFlags_NoFocusOnAppearing;
    if (!m_menuOpen)
        flags |= ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em(1.0f), em(0.8f)));
    if (beginWindow("##stats", nullptr, flags)) {
        sectionHeader("Renderer");
        const double span = m_statsSpan > 0.0 ? m_statsSpan : 1.0;
        const auto rate = [&](uint64_t now, uint64_t before) {
            return m_statsSpan > 0.0 && now >= before ? static_cast<double>(now - before) / span : 0.0;
        };
        if (ImGui::BeginTable("##stats", 2, ImGuiTableFlags_None)) {
            ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, em(11.0f));
            ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthFixed, em(8.0f));
            const auto row = [&](const char *name, const char *format, double value) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                mutedText("%s", name);
                ImGui::TableNextColumn();
                ImGui::Text(format, value);
            };
            row("Frames shown", "%.0f /s", rate(m_stats.presents, m_statsPrevious.presents));
            row("Draw calls", "%.0f /s", rate(m_stats.drawCalls, m_statsPrevious.drawCalls));
            row("Triangles", "%.1f K/s", rate(m_stats.trianglesDrawn, m_statsPrevious.trianglesDrawn) / 1000.0);
            row("Render passes", "%.0f /s", rate(m_stats.renderPasses, m_statsPrevious.renderPasses));
            row("Texture cache hits", "%.1f %%", m_stats.textureHitRate() * 100.0);
            row("Textures built", "%.0f /s", rate(m_stats.textureBuilds, m_statsPrevious.textureBuilds));
            row("Target resolves", "%.0f /s", rate(m_stats.colorResolves, m_statsPrevious.colorResolves));
            row("Transfers", "%.0f KiB/s", rate(m_stats.transferBytes, m_statsPrevious.transferBytes) / 1024.0);
            row("Pipelines", "%.0f", static_cast<double>(m_stats.pipelinesCreated));
            ImGui::EndTable();
        }
        sectionHeader("Approximations");
        if (ImGui::BeginTable("##approximations", 2, ImGuiTableFlags_None)) {
            ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, em(11.0f));
            ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthFixed, em(8.0f));
            const auto row = [&](const char *name, uint64_t value) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                mutedText("%s", name);
                ImGui::TableNextColumn();
                ImGui::TextColored(color(value ? palette::kWarn : palette::kGood), "%llu",
                                   static_cast<unsigned long long>(value));
            };
            row("Inexact blends", m_stats.inexactBlends);
            row("Saturated factors", m_stats.saturatedBlendFactors);
            row("Destination alpha", m_stats.destinationAlphaFactors);
            row("Partial masks", m_stats.partialChannelMasks);
            row("Alpha fail modes", m_stats.alphaFailModes);
            ImGui::EndTable();
        }
        // The effects view and the sun's casters (sdlgpu_window.h): Insert changes the view.
        sectionHeader("Effects");
        if (ImGui::BeginTable("##effects", 2, ImGuiTableFlags_None)) {
            ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, em(11.0f));
            ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthFixed, em(8.0f));
            const auto row = [&](const char *name, const char *value) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                mutedText("%s", name);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(value);
            };
            const auto count = [&](const char *name, const std::atomic<uint32_t> &value) {
                const std::string text = std::to_string(value.load(std::memory_order_relaxed));
                row(name, text.c_str());
            };
            row("View (Insert)", gfx::effectsViewName(gfx::g_effectsView.load(std::memory_order_relaxed)));
            count("Casters drawn", gfx::g_castersDrawn);
            count("Casters kept", gfx::g_castersKept);
            count("Kept, out of sight", gfx::g_castersNeeded);
            count("Let go this place", gfx::g_castersLetGo);
            // The surface pass (native_meshes.cpp drawSurface): its draws, or off.
            const int surfaced = gfx::g_surfaceDraws.load(std::memory_order_relaxed);
            const std::string surfaceText = surfaced < 0 ? std::string("off") : std::to_string(surfaced);
            row("Surface draws", surfaceText.c_str());
            ImGui::EndTable();
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

} // namespace dq8::ui
