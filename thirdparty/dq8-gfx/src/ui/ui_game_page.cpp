// The game's main menu's Insectron and Toady pages (ui_game_page.h) (Rogue Galaxy: added): a
// panel with tabs, a list, and what the selected row is about next to it, over the game's own
// menu, whose map, rail, title and button hints go on under it (menu_rows.cpp). So it is drawn
// as the game draws its menus: in 512 by 448, stretched over the whole picture. Nothing here
// takes a button: the game side reads them as the game does and hands over the page as it stands.
#include "ui/ui_canvas.h"
#include "ui/ui_style.h"
#include "ui/ui_widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>

namespace dq8::ui {
namespace {

constexpr ImU32 kLetter = IM_COL32(222, 226, 226, 255);
constexpr ImU32 kFaint = IM_COL32(136, 146, 156, 255);
constexpr ImU32 kCaption = IM_COL32(158, 154, 206, 255);
constexpr ImU32 kGold = IM_COL32(248, 206, 112, 255);
constexpr ImU32 kGood = IM_COL32(142, 214, 150, 255);
constexpr ImU32 kBad = IM_COL32(240, 138, 116, 255);
constexpr ImU32 kNavy = IM_COL32(27, 33, 51, 255);
constexpr ImU32 kShape = IM_COL32(40, 52, 80, 255); // dark and blue, hardly its colours

constexpr float kPanelX = 103.0f, kPanelY = 74.0f, kPanelWidth = 398.0f, kPanelHeight = 362.0f;
constexpr float kIn = 31.0f; // the panel's frame
constexpr float kRow = 37.0f;

ImU32 toneColour(Tone tone) {
    switch (tone) {
    case Tone::Dim: return kFaint;
    case Tone::Good: return kGood;
    case Tone::Gold: return kGold;
    case Tone::Bad: return kBad;
    case Tone::Plain: break;
    }
    return kLetter;
}

float toward(float value, float target, float rate) {
    const float next = value + (target - value) * (1.0f - std::exp(-rate * ImGui::GetIO().DeltaTime));
    return std::fabs(target - next) < 0.05f ? target : next;
}

void bar(ImDrawList *list, ImVec2 min, ImVec2 max, float part, ImU32 colour) {
    const float round = (max.y - min.y) * 0.5f;
    list->AddRectFilled(min, max, IM_COL32(10, 13, 22, 255), round);
    part = std::clamp(part, 0.0f, 1.0f);
    if (part > 0.0f)
        list->AddRectFilled(min, {min.x + std::max((max.x - min.x) * part, max.y - min.y), max.y}, colour, round);
    list->AddRect(min, max, IM_COL32(96, 104, 116, 255), round);
}

} // namespace

bool Overlay::drawItemIcon(const Canvas &c, int icon, float x, float y, float size, ImU32 tint) const {
    if (!m_bestiaryAtlasReady || icon < 0 || m_bestiaryAtlasSize.x <= 0.0f || m_bestiaryAtlasSize.y <= 0.0f)
        return false;
    // The sheets as rg::bestiary lays them out: thousands the group, hundreds the page.
    const int group = icon / 1000, page = (icon % 1000) / 100;
    int at = icon % 100 - 1;
    if (at < 0 || at >= 65)
        at = 0;
    int left = 0, top = 0;
    if (group == 1) {
        const int p = page >= 1 && page < 10 ? page - 1 : 0;
        left = (p & 3) * 256;
        top = ((p >> 2) + 1) * 256;
    } else if (group == 2 || group == 3) {
        left = (page >= 1 && page < 6 ? page - 1 : 0) * 256;
        top = group == 3 ? 768 : 0;
    } else {
        return false;
    }
    const float cell = icon == 0x8FD ? 40.0f : 32.0f;
    const float u = static_cast<float>(left) + static_cast<float>(at & 7) * cell;
    const float v = static_cast<float>(top) + static_cast<float>((at >> 3) & 7) * cell;
    const ImVec2 sheet = m_bestiaryAtlasSize;
    if (u + cell > sheet.x || v + cell > sheet.y)
        return false;
    // As tall as wide on the screen.
    const ImVec2 min = c.at(x, y), max(min.x + size * c.sy, min.y + size * c.sy);
    c.list->AddImage(m_bestiaryAtlasTex, min, max, {u / sheet.x, v / sheet.y}, {(u + cell) / sheet.x, (v + cell) / sheet.y}, tint);
    return true;
}

// The game's bubble (HostServices::gameCaption) over its own screen, in its letters: the game's
// 512 by 448 units laid over the picture as the game lays its menus, as wide as the picture.
void Overlay::drawGameCaption() {
    GameCaption caption;
    if (m_gamePage || !m_host.gameCaption || !m_host.gameCaption(caption) || caption.text.empty())
        return;
    ImVec2 pictureMin, pictureMax;
    pictureBounds(pictureMin, pictureMax);
    if (pictureMax.x <= pictureMin.x || pictureMax.y <= pictureMin.y)
        return;
    Canvas c = screenCanvas();
    c.sx = (pictureMax.x - pictureMin.x) / 512.0f;
    c.sy = (pictureMax.y - pictureMin.y) / 448.0f;
    c.ox = pictureMin.x;
    c.oy = pictureMin.y;
    constexpr float kSize = 17.0f, kAcross = 8.0f, kDown = 4.0f, kGap = 2.0f;
    const float w = c.textWidth(caption.text.c_str(), kSize) + 2.0f * kAcross, h = kSize + 2.0f * kDown;
    const float x = std::clamp(caption.x - w * 0.5f, 6.0f, std::max(6.0f, 506.0f - w));
    const float y = caption.above ? caption.y - kGap - h : caption.y + kGap;
    c.box(x, y, w, h, IM_COL32(6, 10, 20, 215), 5.0f);
    c.list->AddRect(c.at(x, y), c.at(x + w, y + h), IM_COL32(176, 216, 240, 120), 5.0f * c.sy, 0, std::max(1.0f, c.sy * 0.6f));
    c.text(x + kAcross, y + h * 0.5f, caption.text.c_str(), IM_COL32(240, 216, 176, 255), kSize);
}

void Overlay::drawGamePage() {
    const std::shared_ptr<const GamePage> page = m_host.gamePage ? m_host.gamePage() : nullptr;
    if (!page) {
        m_gamePage.reset();
        return;
    }
    if (!m_gamePage) {
        m_gamePageAt = now();
        m_gamePageLeaving = -1.0;
        m_gameRowShown = -1.0f;
        m_gameTabShown = -1;
        m_gameMouse = ImGui::GetIO().MousePos;
        m_gameMouseUsed = false;
    }
    m_gamePage = page;
    const GamePage &p = *page;
    if (p.closing && m_gamePageLeaving < 0.0)
        m_gamePageLeaving = now();
    else if (!p.closing)
        m_gamePageLeaving = -1.0;
    loadItemIcons();

    // Over the game's picture, in its own units; everything is drawn at a television's shape,
    // then pulled as wide as the game's menus are.
    ImVec2 pictureMin, pictureMax;
    pictureBounds(pictureMin, pictureMax);
    Canvas c = screenCanvas();
    c.list = ImGui::GetBackgroundDrawList();
    c.sy = (pictureMax.y - pictureMin.y) / 448.0f;
    c.sx = c.sy * (4.0f / 3.0f) / (512.0f / 448.0f);
    c.ox = 0.0f;
    c.oy = pictureMin.y;
    c.wide = 512.0f;
    const float stretch = (pictureMax.x - pictureMin.x) / (512.0f * c.sx);
    const int firstVertex = c.list->VtxBuffer.Size;

    // In from the right once the map is on its way, and out again.
    constexpr float kWait = 0.0f, kSlide = 0.26f;
    const auto ease = [](float t) {
        t = 1.0f - std::clamp(t, 0.0f, 1.0f);
        return 1.0f - t * t * t;
    };
    float away = 1.0f - ease((static_cast<float>(now() - m_gamePageAt) - kWait) / kSlide);
    if (m_gamePageLeaving >= 0.0)
        away = std::max(away, ease(static_cast<float>(now() - m_gamePageLeaving) / kSlide));
    const float shift = away * 430.0f;
    const float panelX = kPanelX + shift, right = panelX + kPanelWidth;

    struct Hit {
        GamePagePart part;
        int index;
        float x, y, w, h;
    };
    std::vector<Hit> hits;

    // The tabs, as the bag's stand on its panel.
    if (!p.tabs.empty()) {
        const float gap = 3.0f, pad = 9.0f, room = kPanelWidth - 26.0f;
        float size = 17.0f, total = 0.0f;
        const auto measure = [&] {
            total = -gap;
            for (const std::string &tab : p.tabs)
                total += c.textWidth(tab.c_str(), size) + pad * 2.0f + gap;
        };
        measure();
        while (total > room && size > 10.0f) {
            size -= 0.5f;
            measure();
        }
        float x = panelX + 14.0f;
        const float spread = std::min(8.0f, (room - total) / static_cast<float>(p.tabs.size()));
        for (size_t i = 0; i < p.tabs.size(); ++i) {
            const bool on = static_cast<int>(i) == p.tab;
            const float wide = c.textWidth(p.tabs[i].c_str(), size) + pad * 2.0f, top = on ? 48.0f : 52.0f, foot = kPanelY + 14.0f;
            const auto shape = [&](float in, ImU32 colour) {
                const ImVec2 a = c.at(x + in, top + in), b = c.at(x + wide - in, foot);
                c.list->AddRectFilled(a, b, colour, 8.0f * c.sy, ImDrawFlags_RoundCornersTop);
            };
            shape(-1.6f, IM_COL32(40, 28, 20, 255));
            shape(0.0f, on ? IM_COL32(204, 182, 138, 255) : IM_COL32(150, 134, 104, 255));
            shape(2.2f, on ? IM_COL32(112, 50, 24, 255) : IM_COL32(44, 40, 44, 255));
            shape(on ? 5.0f : 3.6f, on ? IM_COL32(62, 76, 92, 255) : IM_COL32(38, 46, 62, 255));
            c.text(x + pad, 64.0f, p.tabs[i].c_str(), on ? kLetter : kFaint, size);
            hits.push_back({GamePagePart::Tab, static_cast<int>(i), x, top, wide, 24.0f});
            x += wide + gap + spread;
        }
    }

    drawPanel(c, panelX, kPanelY, kPanelWidth, kPanelHeight);
    const float left = panelX + kIn, inner = kPanelWidth - kIn * 2.0f, top = kPanelY + 30.0f, bottom = kPanelY + kPanelHeight - 31.0f;
    const float listWide = std::floor(inner * 0.46f), side = left + listWide + 12.0f, sideWide = left + inner - side;
    c.box(left + listWide + 5.0f, top + 2.0f, 1.2f, bottom - top - 4.0f, IM_COL32(22, 28, 40, 255));
    c.box(left + listWide + 6.2f, top + 2.0f, 0.8f, bottom - top - 4.0f, IM_COL32(98, 110, 124, 160));

    const auto fitted = [&](float x, float y, const std::string &text, ImU32 colour, float size, float room) {
        const float wide = c.textWidth(text.c_str(), size);
        c.text(x, y, text.c_str(), colour, wide > room ? size * room / wide : size);
    };
    const auto picture = [&](const GamePageItem &item, float x, float y, float size) {
        const float wide = size * c.sy / c.sx;
        c.box(x, y, wide, size, IM_COL32(18, 24, 38, 210), 4.0f);
        const ImU32 tint = item.shadow ? kShape : IM_COL32_WHITE;
        bool drawn = false;
        if (!item.model.empty())
            drawn = drawModelIcon(c, item.model, x, y, size, tint);
        else if (item.icon >= 0)
            drawn = drawItemIcon(c, item.icon, x, y, size, tint);
        // The beetle stands for one whose model can't be drawn, not for one still to come.
        const bool coming = !item.model.empty() && m_bestiaryMonsterIcons.find(item.model) == m_bestiaryMonsterIcons.end();
        if (item.icon == -3 && !drawn && !coming && !item.shadow)
            c.piece("menu_rows", x + 1.0f, y + 1.0f, wide - 2.0f, size - 2.0f, 0.0f, 0.0f, 31.0f, 31.0f);
        if (item.shadow ? item.name == "? ? ?" : item.icon == -1) {
            const float mark = c.textWidth("?", size * 0.7f);
            c.text(x + (wide - mark) * 0.5f, y + size * 0.5f, "?", item.shadow ? kLetter : kFaint, size * 0.7f);
        }
        return wide;
    };
    // Text broken over the room there is; where the next line goes.
    const auto wrapped = [&](float x, float y, const GamePageLine &line, float size, float room) {
        const ImU32 colour = toneColour(line.tone);
        if (line.meter >= 0.0f) {
            const float meterWide = 46.0f;
            fitted(x, y, line.text, colour, size, room - meterWide - 6.0f);
            bar(c.list, c.at(x + room - meterWide, y - 3.5f), c.at(x + room, y + 3.5f), line.meter,
                line.meter >= 1.0f ? kGood : IM_COL32(86, 160, 216, 255));
            return y + size + 4.0f;
        }
        std::string run;
        size_t at = 0;
        while (at < line.text.size()) {
            const size_t space = line.text.find(' ', at);
            const std::string word = line.text.substr(at, space == std::string::npos ? std::string::npos : space - at);
            const std::string next = run.empty() ? word : run + " " + word;
            if (!run.empty() && c.textWidth(next.c_str(), size) > room) {
                c.text(x, y, run.c_str(), colour, size);
                y += size;
                run = word;
            } else
                run = next;
            at = space == std::string::npos ? line.text.size() : space + 1u;
        }
        if (!run.empty())
            fitted(x, y, run, colour, size, room);
        return y + size + 3.5f;
    };

    // The list.
    const int count = static_cast<int>(p.rows.size());
    const int visible = std::max(1, static_cast<int>((bottom - top) / kRow));
    if (m_gameTabShown != p.tab) {
        m_gameTabShown = p.tab;
        m_gameRowShown = -1.0f;
        m_gameScroll = 0;
    }
    if (count > 0) {
        const int row = std::clamp(p.row, 0, count - 1);
        m_gameScroll = std::clamp(std::clamp(m_gameScroll, row - visible + 1, row), 0, std::max(0, count - visible));
        const float target = static_cast<float>(row - m_gameScroll);
        m_gameRowShown = m_gameRowShown < 0.0f ? target : toward(m_gameRowShown, target, 28.0f);
        const float listRoom = listWide - (count > visible ? 7.0f : 0.0f);
        const float glow = 0.86f + 0.14f * std::sin(static_cast<float>(now()) * 4.0f);
        const float barY = top + kRow * m_gameRowShown;
        if (!c.piece("topmenu_05a", left, barY, listRoom, kRow - 2.0f, 53.0f, 31.0f, 74.0f, 22.0f,
                     IM_COL32(255, 255, 255, static_cast<int>(225.0f * glow))))
            c.box(left, barY, listRoom, kRow - 2.0f, IM_COL32(70, 130, 190, static_cast<int>(200.0f * glow)));
        for (int i = 0; i < visible && i + m_gameScroll < count; ++i) {
            const GamePageItem &item = p.rows[static_cast<size_t>(i + m_gameScroll)];
            const float y = top + kRow * static_cast<float>(i);
            // A row of words alone (-2) has no picture.
            const float wide = item.icon == -2 ? 0.0f : picture(item, left + 2.0f, y + 2.5f, 30.0f);
            const float x = left + wide + 6.0f, room = left + listRoom - x - 3.0f;
            const bool two = !item.note.empty() || item.meter >= 0.0f;
            fitted(x, y + (two ? 11.5f : 17.5f), item.name, item.shadow ? kFaint : kLetter, 17.0f, room);
            if (item.meter >= 0.0f) {
                bar(c.list, c.at(x, y + 23.5f), c.at(x + 30.0f, y + 29.5f), item.meter,
                    item.meter >= 1.0f ? kGood : IM_COL32(86, 160, 216, 255));
                fitted(x + 34.0f, y + 26.5f, item.note, toneColour(item.tone), 13.5f, room - 34.0f);
            } else if (two)
                fitted(x, y + 26.5f, item.note, toneColour(item.tone), 13.5f, room);
            if (i + 1 < visible && i + 1 + m_gameScroll < count)
                c.box(left + 2.0f, y + kRow - 1.5f, listRoom - 4.0f, 1.0f, IM_COL32(24, 32, 44, 200));
            hits.push_back({GamePagePart::Row, i + m_gameScroll, left, y, listRoom, kRow});
        }
        if (count > visible) {
            const float x = left + listWide - 4.0f, tall = bottom - top;
            c.box(x, top, 3.0f, tall, IM_COL32(18, 24, 38, 255), 1.5f);
            c.box(x, top + tall * static_cast<float>(m_gameScroll) / static_cast<float>(count), 3.0f,
                  tall * static_cast<float>(visible) / static_cast<float>(count), IM_COL32(196, 172, 128, 255), 1.5f);
        }
        if (p.ask.empty() && !m_gameMouseUsed)
            drawHand(c, left - 17.0f, barY + 12.0f);
    } else {
        float y = top + 14.0f;
        for (const GamePageLine &line : p.empty)
            y = wrapped(left + 3.0f, y, line, 16.0f, listWide - 8.0f);
    }

    // What it is about.
    float y = top + 9.0f;
    if (!p.heading.empty()) {
        fitted(side, y, p.heading, kCaption, 15.5f, sideWide);
        y += 16.0f;
    }
    if (p.parts.size() >= 3u) {
        // The two weapons, and what they become.
        const float size = 42.0f, wide = size * c.sy / c.sx, column = sideWide / 3.0f;
        const char *between[] = {"+", "="};
        for (size_t i = 0; i < 3u; ++i) {
            const GamePageItem &item = p.parts[i];
            const float x = side + column * static_cast<float>(i), middle = x + (column - 6.0f) * 0.5f;
            if (i == 2u)
                c.box(x - 1.0f, y - 2.0f, column, 92.0f, IM_COL32(44, 104, 168, 90), 5.0f);
            picture(item, middle - wide * 0.5f, y + 2.0f, size);
            if (i < 2u) {
                const float mark = c.textWidth(between[i], 20.0f);
                c.text(x + column - 3.0f - mark * 0.5f, y + 23.0f, between[i], kGold, 20.0f);
            }
            const auto centred = [&](const std::string &text, float ty, ImU32 colour, float fontSize) {
                const float natural = c.textWidth(text.c_str(), fontSize), room = column - 5.0f;
                const float shown = natural > room ? fontSize * room / natural : fontSize;
                c.text(middle - std::min(natural, room) * 0.5f, ty, text.c_str(), colour, shown);
            };
            // A long name on two lines.
            const ImU32 nameColour = item.shadow ? kFaint : kLetter;
            size_t split = std::string::npos;
            if (c.textWidth(item.name.c_str(), 14.0f) > column - 5.0f)
                for (size_t at = item.name.find(' '); at != std::string::npos; at = item.name.find(' ', at + 1u))
                    if (split == std::string::npos || std::max(at, item.name.size() - at) < std::max(split, item.name.size() - split))
                        split = at;
            if (split == std::string::npos)
                centred(item.name, y + 54.0f, nameColour, 14.0f);
            else {
                centred(item.name.substr(0, split), y + 50.0f, nameColour, 13.0f);
                centred(item.name.substr(split + 1u), y + 61.0f, nameColour, 13.0f);
            }
            if (item.meter >= 0.0f)
                bar(c.list, c.at(middle - 20.0f, y + 69.0f), c.at(middle + 20.0f, y + 75.0f), item.meter,
                    item.meter >= 1.0f ? kGood : IM_COL32(86, 160, 216, 255));
            centred(item.note, y + 82.0f, toneColour(item.tone), 13.0f);
        }
        y += 102.0f;
    } else if (!p.parts.empty()) {
        const GamePageItem &item = p.parts.front();
        const float size = item.model.empty() ? 44.0f : 64.0f;
        const float wide = picture(item, side, y - 4.0f, size), x = side + wide + 7.0f;
        fitted(x, y + size * 0.5f - 13.0f, item.name, item.shadow ? kFaint : kLetter, 18.0f, side + sideWide - x);
        wrapped(x, y + size * 0.5f + 4.0f, {item.note, item.tone, -1.0f}, 13.5f, side + sideWide - x);
        y += size + 10.0f;
    }
    for (const GamePageLine &line : p.lines) {
        if (y > bottom - 5.0f)
            break;
        if (line.text.empty()) {
            y += 6.0f;
            continue;
        }
        y = wrapped(side, y, line, 14.5f, sideWide);
    }

    // What just happened.
    if (!p.said.empty()) {
        const float wide = std::min(c.textWidth(p.said.c_str(), 17.0f) + 44.0f, kPanelWidth - 20.0f);
        const float x = panelX + (kPanelWidth - wide) * 0.5f, py = kPanelY + kPanelHeight - 50.0f;
        drawPlate(c, x, py, wide, 25.0f, true, true, 1.0f);
        fitted(x + 22.0f, py + 12.5f, p.said, toneColour(p.saidTone), 17.0f, wide - 44.0f);
    }

    if (!p.ask.empty()) {
        hits.clear();
        c.box(0.0f, 0.0f, 512.0f, 448.0f, IM_COL32(8, 10, 20, 120));
        const float lineTall = 27.0f;
        float wide = c.textWidth(p.ask.c_str(), 17.0f);
        for (const std::string &answer : p.answers)
            wide = std::max(wide, c.textWidth(answer.c_str(), 19.0f) + 34.0f);
        wide = std::min(wide + 28.0f, kPanelWidth - 20.0f);
        const float tall = 40.0f + lineTall * static_cast<float>(p.answers.size());
        const float x = panelX + (kPanelWidth - wide) * 0.5f, py = 232.0f - tall * 0.5f;
        c.box(x + 3.0f, py + 4.0f, wide, tall, IM_COL32(6, 8, 14, 120), 6.0f);
        c.box(x, py, wide, tall, kNavy, 6.0f);
        c.list->AddRect(c.at(x, py), c.at(x + wide, py + tall), IM_COL32(60, 40, 24, 255), 6.0f * c.sy, 3.6f * c.sy);
        c.list->AddRect(c.at(x, py), c.at(x + wide, py + tall), IM_COL32(196, 172, 128, 255), 6.0f * c.sy, 1.8f * c.sy);
        fitted(x + 14.0f, py + 18.0f, p.ask, kCaption, 17.0f, wide - 28.0f);
        for (size_t i = 0; i < p.answers.size(); ++i) {
            const float ay = py + 32.0f + lineTall * static_cast<float>(i);
            const bool on = static_cast<int>(i) == p.answer;
            if (on && !c.piece("topmenu_05a", x + 8.0f, ay, wide - 16.0f, lineTall - 2.0f, 53.0f, 31.0f, 74.0f, 22.0f))
                c.box(x + 8.0f, ay, wide - 16.0f, lineTall - 2.0f, IM_COL32(70, 130, 190, 220), 3.0f);
            fitted(x + 26.0f, ay + lineTall * 0.5f - 1.0f, p.answers[i], on ? kLetter : kFaint, 19.0f, wide - 36.0f);
            if (on && !m_gameMouseUsed)
                drawHand(c, x - 6.0f, ay + 8.0f);
            hits.push_back({GamePagePart::Answer, static_cast<int>(i), x, ay, wide, lineTall});
        }
    }

    for (int i = firstVertex; i < c.list->VtxBuffer.Size; ++i)
        c.list->VtxBuffer[i].pos.x = pictureMin.x + c.list->VtxBuffer[i].pos.x * stretch;

    // The mouse: the part it has moved onto goes to the game side, which moves the cursor there.
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (mouse.x != m_gameMouse.x || mouse.y != m_gameMouse.y) {
        m_gameMouse = mouse;
        const float mx = (mouse.x - pictureMin.x) / (stretch * c.sx), my = (mouse.y - c.oy) / c.sy;
        GamePagePart part = GamePagePart::None;
        int index = -1;
        for (const Hit &hit : hits)
            if (mx >= hit.x && mx < hit.x + hit.w && my >= hit.y && my < hit.y + hit.h) {
                part = hit.part;
                index = hit.index;
            }
        m_gameMouseUsed = true;
        if (m_host.gamePagePointed)
            m_host.gamePagePointed(part, index);
    }
    if (ImGui::GetIO().MouseDelta.x == 0.0f && m_lastInputPad)
        m_gameMouseUsed = false;
}

} // namespace dq8::ui
