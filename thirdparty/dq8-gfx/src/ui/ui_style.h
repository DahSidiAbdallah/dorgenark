// The look of the overlay's windows (messages, questions, the pages the launcher opens): the
// slate, cream and gold of the game's own menus.
#pragma once

#include <imgui.h>

#include <cstdint>
#include <vector>

namespace dq8::ui {

namespace palette {
inline constexpr ImU32 kWindow = IM_COL32(24, 30, 46, 236);
inline constexpr ImU32 kWindowSolid = IM_COL32(30, 38, 56, 250);
inline constexpr ImU32 kBorder = IM_COL32(190, 164, 118, 255);
inline constexpr ImU32 kBorderInner = IM_COL32(230, 214, 180, 40);
inline constexpr ImU32 kText = IM_COL32(226, 230, 230, 255);
inline constexpr ImU32 kTextMuted = IM_COL32(164, 174, 188, 255);
inline constexpr ImU32 kGold = IM_COL32(248, 206, 112, 255);
inline constexpr ImU32 kGoldSoft = IM_COL32(248, 206, 112, 60);
inline constexpr ImU32 kSky = IM_COL32(128, 190, 232, 255);
inline constexpr ImU32 kHover = IM_COL32(70, 132, 200, 110);
inline constexpr ImU32 kFill = IM_COL32(14, 18, 30, 70);
inline constexpr ImU32 kFillStrong = IM_COL32(14, 18, 30, 120);
inline constexpr ImU32 kGood = IM_COL32(112, 222, 142, 255);
inline constexpr ImU32 kWarn = IM_COL32(246, 182, 64, 255);
inline constexpr ImU32 kBad = IM_COL32(238, 96, 96, 255);
} // namespace palette

inline ImU32 withAlpha(ImU32 color, float alpha) {
    const auto a = static_cast<ImU32>(((color >> IM_COL32_A_SHIFT) & 0xFFu) * alpha);
    return (color & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
}

// Loads the embedded font into the current context's atlas.
ImFont *loadFonts();
// The game's letters as the menu's font, the embedded one for what they lack.
ImFont *addGameFont(std::vector<uint8_t> font);
// Rebuilds the style at a scale: the display's own times the player's choice.
void applyStyle(float scale);

// The white double edge of a menu window, drawn over a window's own
// background. Call right after Begin().
void decorateWindow(float alpha = 1.0f);
void drawFrame(ImDrawList *list, ImVec2 min, ImVec2 max, float rounding, float alpha = 1.0f);
// A soft shadow under a floating window, so it reads over a busy picture.
void drawShadow(ImDrawList *list, ImVec2 min, ImVec2 max, float rounding, float alpha = 1.0f);
// The cursor: a white triangle pointing right with its tip at `tip`, nudged
// back and forth the way the game's own cursor bobs.
void drawCursor(ImDrawList *list, ImVec2 tip, float size, float alpha = 1.0f);

// Heights scale with the font: one "unit" is the current font size.
inline float em(float units = 1.0f) { return ImGui::GetFontSize() * units; }

} // namespace dq8::ui
