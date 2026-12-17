// The game's main menu's Insectron and Toady pages (ui_game_page.h): the launcher's map and
// panel, with the main menu's own rail of ten beside them, tabs, a list, and what the selected
// row is about next to it (Rogue Galaxy: added). Nothing here takes a button: the game side
// reads them as the game does and hands over the page as it stands.
#include "ui/ui_canvas.h"
#include "ui/ui_style.h"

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
constexpr ImU32 kShape = IM_COL32(62, 78, 116, 255); // dark and blue, hardly its colours

constexpr float kPanelX = 64.0f, kPanelY = 62.0f, kPanelHeight = 358.0f;
constexpr float kIn = 31.0f; // the panel's frame
constexpr float kRow = 36.0f;
constexpr int kRows = 10; // of the rail
constexpr float kRailTop = 74.0f, kRailPitch = 35.0f;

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

void Overlay::drawGamePage() {
    const std::shared_ptr<const GamePage> page = m_host.gamePage ? m_host.gamePage() : nullptr;
    if (!page) {
        m_gamePage.reset();
        return;
    }
    if (!m_gamePage) {
        m_gamePageAt = now();
        m_gameRowShown = -1.0f;
        m_gameTabShown = -1;
    }
    m_gamePage = page;
    loadItemIcons();
    Canvas c = screenCanvas();
    c.list = ImGui::GetBackgroundDrawList();
    const GamePage &p = *page;
    drawMap(c);

    // The rail, as the main menu has it with its ten rows.
    const float foot = 448.0f, end = kRailTop + kRailPitch * kRows;
    c.box(4.0f, 0.0f, 44.0f, foot, IM_COL32(14, 18, 32, 255));
    if (c.texture("topmenu_01")) {
        for (float x = 105.0f; x < c.wide; x += 64.0f)
            c.piece("topmenu_01", x, -1.0f, std::min(64.0f, c.wide - x), 20.0f, 107.0f, 0.0f, 64.0f, 20.0f);
        c.piece("topmenu_01", 0.0f, -1.0f, 106.0f, 75.0f, 1.0f, 0.0f, 106.0f, 75.0f);
        for (int slot = 0; slot < kRows; ++slot)
            c.piece("topmenu_01", 0.0f, kRailTop + kRailPitch * slot, 56.0f, kRailPitch, 1.0f, 75.0f, 56.0f, 35.0f);
        c.piece("topmenu_01", 0.0f, end, 56.0f, foot - end + 1.0f, 1.0f, 112.0f, 56.0f, foot - end + 1.0f);
    } else {
        c.box(0.0f, 0.0f, 50.0f, foot, IM_COL32(106, 46, 22, 255));
        c.box(0.0f, 0.0f, c.wide, 14.0f, IM_COL32(106, 46, 22, 255));
    }
    const int chosen = 7 + p.picture;
    for (int slot = 0; slot < kRows; ++slot) {
        if (slot == chosen)
            continue;
        const float y = kRailTop + 2.0f + kRailPitch * slot;
        if (slot == 7 || slot == 8)
            c.piece("menu_rows", 9.0f, y, 31.0f, 31.0f, (slot - 7) * 64.0f + 32.0f, 0.0f, 31.0f, 31.0f);
        else {
            const int icon = slot == 9 ? 7 : slot;
            c.piece("topmenu_01", 9.0f, y, 31.0f, 31.0f, (icon / 2) * 64.0f + 32.0f, 193.0f + (icon % 2) * 32.0f, 31.0f, 31.0f);
        }
    }
    const float pop = 38.0f * (1.0f + 0.16f * std::max(0.0f, 1.0f - static_cast<float>(now() - m_gamePageAt) / 0.18f));
    c.box(51.0f, 16.0f, 36.0f, 36.0f, kNavy, 18.0f);
    c.piece("menu_rows", 69.0f - pop * 0.5f, 34.0f - pop * 0.5f, pop, pop, p.picture * 64.0f, 0.0f, 31.0f, 31.0f);

    // Its name, then the tabs between the buttons that turn them.
    const float plate = std::max(c.textWidth(p.title.c_str()) + 34.0f, 96.0f);
    c.box(103.0f, 15.0f, plate - 10.0f, 25.0f, kNavy, 4.0f);
    c.piece("topmenu_01", 103.0f, 12.0f, plate - 14.0f, 31.0f, 76.0f, 119.0f, 8.0f, 32.0f);
    c.piece("topmenu_01", 89.0f + plate, 12.0f, 14.0f, 31.0f, 84.0f, 119.0f, 15.0f, 32.0f);
    c.text(110.0f, 27.0f, p.title.c_str(), kLetter);
    const float right = c.wide - 14.0f;
    if (!p.tabs.empty()) {
        const float from = 103.0f + plate + 8.0f;
        float size = 17.0f, total = 0.0f;
        const auto measure = [&] {
            total = drawLine(c, 0.0f, 0.0f, "[l1][r1]", kLetter, 20.0f, false) + 12.0f;
            for (const std::string &tab : p.tabs)
                total += c.textWidth(tab.c_str(), size) + 13.0f;
        };
        measure();
        if (total > right - from) {
            size *= std::max(0.6f, (right - from - 60.0f) / (total - 60.0f));
            measure();
        }
        float x = std::max(from, right - total);
        x += drawLine(c, x, 32.0f, "[l1]", kLetter, 20.0f, true) + 6.0f;
        for (size_t i = 0; i < p.tabs.size(); ++i) {
            const float wide = c.textWidth(p.tabs[i].c_str(), size);
            const bool on = static_cast<int>(i) == p.tab;
            c.box(x, 21.0f, wide + 10.0f, 22.0f, on ? IM_COL32(44, 104, 168, 255) : IM_COL32(27, 33, 51, 225), 4.0f);
            if (on)
                c.box(x + 2.0f, 41.0f, wide + 6.0f, 2.0f, kGold, 1.0f);
            c.text(x + 5.0f, 31.5f, p.tabs[i].c_str(), on ? kLetter : kFaint, size);
            x += wide + 13.0f;
        }
        drawLine(c, x + 2.0f, 32.0f, "[r1]", kLetter, 20.0f, true);
    }

    const float width = right - kPanelX;
    drawPanel(c, kPanelX, kPanelY, width, kPanelHeight);
    const float left = kPanelX + kIn, inner = width - kIn * 2.0f, top = kPanelY + 30.0f, bottom = kPanelY + kPanelHeight - 31.0f;
    const float listWide = std::floor(inner * 0.47f), side = left + listWide + 14.0f, sideWide = left + inner - side;
    c.box(left + listWide + 6.0f, top + 2.0f, 1.2f, bottom - top - 4.0f, IM_COL32(22, 28, 40, 255));
    c.box(left + listWide + 7.2f, top + 2.0f, 0.8f, bottom - top - 4.0f, IM_COL32(98, 110, 124, 160));

    const auto fitted = [&](float x, float y, const std::string &text, ImU32 colour, float size, float room) {
        const float wide = drawLine(c, 0.0f, 0.0f, text, colour, size, false);
        drawLine(c, x, y, text, colour, wide > room ? size * room / wide : size, true);
    };
    const auto picture = [&](const GamePageItem &item, float x, float y, float size) {
        const float wide = size * c.sy / c.sx;
        c.box(x, y, wide, size, IM_COL32(18, 24, 38, 210), 4.0f);
        drawItemIcon(c, item.icon, x, y, size, item.shadow ? kShape : IM_COL32_WHITE);
        if (item.icon == -3 && !item.shadow)
            c.piece("menu_rows", x + 1.0f, y + 1.0f, wide - 2.0f, size - 2.0f, 0.0f, 0.0f, 31.0f, 31.0f);
        else if (item.shadow ? item.name == "? ? ?" : item.icon < 0) {
            const float mark = c.textWidth("?", size * 0.7f);
            c.text(x + (wide - mark) * 0.5f, y + size * 0.5f, "?", item.shadow ? kLetter : kFaint, size * 0.7f);
        }
        return wide;
    };
    // Text broken over the room there is; where the next line goes.
    const auto wrapped = [&](float x, float y, const GamePageLine &line, float size, float room) {
        const ImU32 colour = toneColour(line.tone);
        if (line.meter >= 0.0f) {
            const float meterWide = 62.0f;
            fitted(x, y, line.text, colour, size, room - meterWide - 8.0f);
            bar(c.list, c.at(x + room - meterWide, y - 4.0f), c.at(x + room, y + 4.0f), line.meter,
                line.meter >= 1.0f ? kGood : IM_COL32(86, 160, 216, 255));
            return y + size + 4.0f;
        }
        std::string run;
        size_t at = 0;
        while (at < line.text.size()) {
            const size_t space = line.text.find(' ', at);
            const std::string word = line.text.substr(at, space == std::string::npos ? std::string::npos : space - at);
            const std::string next = run.empty() ? word : run + " " + word;
            if (!run.empty() && drawLine(c, 0.0f, 0.0f, next, colour, size, false) > room) {
                drawLine(c, x, y, run, colour, size, true);
                y += size + 1.0f;
                run = word;
            } else
                run = next;
            at = space == std::string::npos ? line.text.size() : space + 1u;
        }
        if (!run.empty())
            fitted(x, y, run, colour, size, room);
        return y + size + 4.0f;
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
        const float listRoom = listWide - (count > visible ? 8.0f : 0.0f);
        const float glow = 0.86f + 0.14f * std::sin(static_cast<float>(now()) * 4.0f);
        const float barY = top + kRow * m_gameRowShown;
        if (!c.piece("topmenu_05a", left, barY, listRoom, kRow - 2.0f, 53.0f, 31.0f, 74.0f, 22.0f,
                     IM_COL32(255, 255, 255, static_cast<int>(225.0f * glow))))
            c.box(left, barY, listRoom, kRow - 2.0f, IM_COL32(70, 130, 190, static_cast<int>(200.0f * glow)));
        for (int i = 0; i < visible && i + m_gameScroll < count; ++i) {
            const GamePageItem &item = p.rows[static_cast<size_t>(i + m_gameScroll)];
            const float y = top + kRow * i;
            // A row of words alone (-2) has no picture.
            const float wide = item.icon == -2 ? 0.0f : picture(item, left + 3.0f, y + 2.0f, 30.0f);
            const float x = left + wide + 9.0f, room = left + listRoom - x - 4.0f;
            const bool two = !item.note.empty() || item.meter >= 0.0f;
            fitted(x, y + (two ? 11.0f : 17.0f), item.name, item.shadow ? kFaint : kLetter, 18.0f, room);
            if (item.meter >= 0.0f) {
                bar(c.list, c.at(x, y + 22.0f), c.at(x + 46.0f, y + 29.0f), item.meter,
                    item.meter >= 1.0f ? kGood : IM_COL32(86, 160, 216, 255));
                fitted(x + 51.0f, y + 26.0f, item.note, toneColour(item.tone), 14.0f, room - 51.0f);
            } else if (two)
                fitted(x, y + 26.0f, item.note, toneColour(item.tone), 14.0f, room);
            if (i + 1 < visible && i + 1 + m_gameScroll < count)
                c.box(left + 2.0f, y + kRow - 1.5f, listRoom - 4.0f, 1.0f, IM_COL32(24, 32, 44, 200));
        }
        if (count > visible) {
            const float x = left + listWide - 4.0f, tall = bottom - top;
            c.box(x, top, 3.0f, tall, IM_COL32(18, 24, 38, 255), 1.5f);
            c.box(x, top + tall * m_gameScroll / count, 3.0f, tall * visible / count, IM_COL32(196, 172, 128, 255), 1.5f);
        }
        if (m_gameRowShown >= 0.0f && p.ask.empty())
            drawHand(c, left - 16.0f, barY + 12.0f);
    } else {
        float y = top + 14.0f;
        for (const GamePageLine &line : p.empty)
            y = wrapped(left + 4.0f, y, line, 17.0f, listWide - 10.0f);
    }

    // What it is about.
    float y = top + 10.0f;
    if (!p.heading.empty()) {
        fitted(side, y, p.heading, kCaption, 17.0f, sideWide);
        y += 18.0f;
    }
    if (p.parts.size() >= 3u) {
        // The two weapons, and what they become.
        const float size = 44.0f, wide = size * c.sy / c.sx, column = sideWide / 3.0f;
        const char *between[] = {"+", "="};
        for (size_t i = 0; i < 3u; ++i) {
            const GamePageItem &item = p.parts[i];
            const float x = side + column * i, middle = x + (column - 8.0f) * 0.5f;
            if (i == 2u)
                c.box(x - 1.0f, y - 2.0f, column, 92.0f, IM_COL32(44, 104, 168, 90), 5.0f);
            picture(item, middle - wide * 0.5f, y + 3.0f, size);
            if (i < 2u) {
                const float mark = c.textWidth(between[i], 22.0f);
                c.text(x + column - 4.0f - mark * 0.5f, y + 25.0f, between[i], kGold, 22.0f);
            }
            const auto centred = [&](const std::string &text, float ty, ImU32 colour, float fontSize) {
                const float natural = c.textWidth(text.c_str(), fontSize), room = column - 8.0f;
                const float shown = natural > room ? fontSize * room / natural : fontSize;
                c.text(middle - std::min(natural, room) * 0.5f, ty, text.c_str(), colour, shown);
            };
            centred(item.name, y + 57.0f, item.shadow ? kFaint : kLetter, 15.0f);
            if (item.meter >= 0.0f)
                bar(c.list, c.at(middle - 24.0f, y + 66.0f), c.at(middle + 24.0f, y + 72.0f), item.meter,
                    item.meter >= 1.0f ? kGood : IM_COL32(86, 160, 216, 255));
            centred(item.note, y + 80.0f, toneColour(item.tone), 13.0f);
        }
        y += 104.0f;
    } else if (!p.parts.empty()) {
        const GamePageItem &item = p.parts.front();
        const float wide = picture(item, side, y - 4.0f, 44.0f), x = side + wide + 8.0f;
        fitted(x, y + 8.0f, item.name, item.shadow ? kFaint : kLetter, 20.0f, side + sideWide - x);
        fitted(x, y + 27.0f, item.note, toneColour(item.tone), 15.0f, side + sideWide - x);
        y += 54.0f;
    }
    for (const GamePageLine &line : p.lines) {
        if (y > bottom - 6.0f)
            break;
        if (line.text.empty()) {
            y += 7.0f;
            continue;
        }
        y = wrapped(side, y, line, 16.0f, sideWide);
    }

    // The foot: what just happened, and the buttons.
    const float keysWide = drawLine(c, 0.0f, 0.0f, p.keys, kLetter, 16.0f, false);
    const float keysRoom = right - kPanelX - 8.0f;
    const float keysSize = keysWide > keysRoom ? 16.0f * keysRoom / keysWide : 16.0f;
    drawLine(c, right - std::min(keysWide, keysRoom), 433.0f, p.keys, kLetter, keysSize, true);
    if (!p.said.empty()) {
        const float wide = std::min(drawLine(c, 0.0f, 0.0f, p.said, kLetter, 18.0f, false) + 44.0f, width - 20.0f);
        const float x = kPanelX + (width - wide) * 0.5f, py = kPanelY + kPanelHeight - 50.0f;
        drawPlate(c, x, py, wide, 25.0f, true, true, 1.0f);
        fitted(x + 22.0f, py + 12.5f, p.said, toneColour(p.saidTone), 18.0f, wide - 44.0f);
    }

    if (!p.ask.empty()) {
        c.list->AddRectFilled({0.0f, 0.0f}, ImGui::GetMainViewport()->Size, IM_COL32(8, 10, 20, 120));
        const float lineTall = 27.0f;
        float wide = drawLine(c, 0.0f, 0.0f, p.ask, kLetter, 18.0f, false);
        for (const std::string &answer : p.answers)
            wide = std::max(wide, c.textWidth(answer.c_str(), 20.0f) + 34.0f);
        wide = std::min(wide + 28.0f, width - 20.0f);
        const float tall = 40.0f + lineTall * static_cast<float>(p.answers.size());
        const float x = kPanelX + (width - wide) * 0.5f, py = 224.0f - tall * 0.5f;
        c.box(x + 3.0f, py + 4.0f, wide, tall, IM_COL32(6, 8, 14, 120), 6.0f);
        c.box(x, py, wide, tall, kNavy, 6.0f);
        c.list->AddRect(c.at(x, py), c.at(x + wide, py + tall), IM_COL32(60, 40, 24, 255), 6.0f * c.sy, 3.6f * c.sy);
        c.list->AddRect(c.at(x, py), c.at(x + wide, py + tall), IM_COL32(196, 172, 128, 255), 6.0f * c.sy, 1.8f * c.sy);
        fitted(x + 14.0f, py + 18.0f, p.ask, kCaption, 18.0f, wide - 28.0f);
        for (size_t i = 0; i < p.answers.size(); ++i) {
            const float ay = py + 32.0f + lineTall * static_cast<float>(i);
            const bool on = static_cast<int>(i) == p.answer;
            if (on && !c.piece("topmenu_05a", x + 8.0f, ay, wide - 16.0f, lineTall - 2.0f, 53.0f, 31.0f, 74.0f, 22.0f))
                c.box(x + 8.0f, ay, wide - 16.0f, lineTall - 2.0f, IM_COL32(70, 130, 190, 220), 3.0f);
            fitted(x + 26.0f, ay + lineTall * 0.5f - 1.0f, p.answers[i], on ? kLetter : kFaint, 20.0f, wide - 36.0f);
            if (on)
                drawHand(c, x - 6.0f, ay + 8.0f);
        }
    }
    // In from dark, as the game's pages are.
    const float fade = 1.0f - std::min(static_cast<float>(now() - m_gamePageAt) / 0.16f, 1.0f);
    if (fade > 0.0f)
        c.list->AddRectFilled({0.0f, 0.0f}, ImGui::GetMainViewport()->Size, IM_COL32(0, 0, 0, static_cast<int>(255.0f * fade)));
}

} // namespace dq8::ui
