// The launcher's drawing surface (ui_game_menu.cpp, ui_game_page.cpp): the game's own units
// and pictures over the window (Rogue Galaxy: added).
#pragma once

#include "ui/ui_overlay.h"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace dq8::ui {

inline constexpr float kTextSize = 22.0f;

// Where the game's 512 by 448 units are in the window, and what draws in them.
struct Overlay::Canvas {
    ImDrawList *list = nullptr;
    const std::map<std::string, MenuTexture> *art = nullptr;
    float sx = 1.0f, sy = 1.0f, ox = 0.0f, oy = 0.0f;
    float wide = 512.0f; // the window's width in units

    ImVec2 at(float x, float y) const { return {ox + x * sx, oy + y * sy}; }
    const MenuTexture *texture(const char *name) const {
        const auto found = art->find(name);
        return found != art->end() && found->second.data ? &found->second : nullptr;
    }
    // A piece of a picture (its texels u, v, uw, vh) over x, y, w, h; a negative uw or vh mirrors.
    bool piece(const char *name, float x, float y, float w, float h, float u, float v, float uw, float vh,
               ImU32 tint = IM_COL32_WHITE) const {
        const MenuTexture *picture = texture(name);
        if (!picture)
            return false;
        if (w <= 0.0f || h <= 0.0f)
            return true;
        // Half a texel in, so a neighbour on the sheet, spread by the enlarging, doesn't show.
        const float in = std::min(0.5f, std::min(std::fabs(uw), std::fabs(vh)) * 0.1f);
        const float iu = uw > 0.0f ? in : -in, iv = vh > 0.0f ? in : -in;
        list->AddImage(picture->data->GetTexRef(), at(x, y), at(x + w, y + h),
                       {(u + iu) / picture->width, (v + iv) / picture->height},
                       {(u + uw - iu) / picture->width, (v + vh - iv) / picture->height}, tint);
        return true;
    }
    // The same repeated over the box, every other one mirrored so that no seam shows, the last
    // ones cut.
    bool tile(const char *name, float x, float y, float w, float h, float u, float v, float uw, float vh,
              float times = 1.0f) const {
        if (!texture(name))
            return false;
        uw *= times;
        vh *= times;
        for (float dy = 0.0f; dy < h - 0.01f; dy += vh)
            for (float dx = 0.0f; dx < w - 0.01f; dx += uw) {
                const float pw = std::min(uw, w - dx), ph = std::min(vh, h - dy);
                const bool mx = static_cast<int>(dx / uw + 0.5f) % 2 != 0, my = static_cast<int>(dy / vh + 0.5f) % 2 != 0;
                piece(name, x + dx, y + dy, pw, ph, mx ? u + uw / times : u, my ? v + vh / times : v,
                      (mx ? -pw : pw) / times, (my ? -ph : ph) / times);
            }
        return true;
    }
    // A long button from a short one's picture: its ends as they are, its middle stretched.
    bool bar(const char *name, float x, float y, float w, float h, float u, float v, float uw, float vh, float end,
             ImU32 tint = IM_COL32_WHITE) const {
        if (!texture(name))
            return false;
        const float cap = std::min(end, w * 0.5f);
        piece(name, x, y, cap, h, u, v, end, vh, tint);
        piece(name, x + cap, y, w - cap * 2.0f, h, u + end, v, uw - end * 2.0f, vh, tint);
        piece(name, x + w - cap, y, cap, h, u + uw - end, v, end, vh, tint);
        return true;
    }
    void box(float x, float y, float w, float h, ImU32 colour, float round = 0.0f) const {
        list->AddRectFilled(at(x, y), at(x + w, y + h), colour, round * sy);
    }
    float textWidth(const char *text, float size = kTextSize) const {
        return ImGui::GetFont()->CalcTextSizeA(size * sy, FLT_MAX, 0.0f, text).x / sx;
    }
    // A line centred on `middle` in height, with the game's dark edge under it.
    void text(float x, float middle, const char *text, ImU32 colour, float size = kTextSize) const {
        const ImVec2 where(std::floor(ox + x * sx), std::floor(oy + (middle - size * 0.5f) * sy));
        const float alpha = static_cast<float>((colour >> IM_COL32_A_SHIFT) & 0xFFu) / 255.0f;
        const float edge = std::max(1.0f, sy * 0.75f);
        for (const ImVec2 off : {ImVec2(edge, edge), ImVec2(-edge * 0.6f, 0.0f), ImVec2(0.0f, -edge * 0.6f),
                                 ImVec2(edge, 0.0f), ImVec2(0.0f, edge)})
            list->AddText(ImGui::GetFont(), size * sy, {where.x + off.x, where.y + off.y},
                          IM_COL32(12, 16, 26, static_cast<int>(150.0f * alpha)), text);
        list->AddText(ImGui::GetFont(), size * sy, where, colour, text);
    }
    bool hovered(float x, float y, float w, float h) const {
        const ImVec2 min = at(x, y), max = at(x + w, y + h), mouse = ImGui::GetIO().MousePos;
        return mouse.x >= min.x && mouse.x < max.x && mouse.y >= min.y && mouse.y < max.y;
    }
};

} // namespace dq8::ui
