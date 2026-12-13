#include "travel_window.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include <smmintrin.h>

#include "fast_travel.h"
#include "fast_travel_logic.h"
#include "ps2_runtime.h"
#include "return_hook.h"

namespace rg::travelwindow
{
namespace
{

// The easy menus' memory, made once (the first L3 makes it too): EasyMenuOpen
// asks for it before LeaderSwitchMenuInit.
constexpr uint32_t kMenuEasyStackInit = 0x00206360u;
constexpr int32_t kEasyStackSize = 0x10;
constexpr uint32_t kLeaderSwitchInit = 0x0039D210u;
constexpr uint32_t kLeaderSwitchOpen = 0x0039CA50u;
// The leader switch's state machine, the flag its task draws and steps by, and
// the one the field asks whether it is up.
constexpr uint32_t kSwitchMachine = 0x00483600u;
constexpr uint32_t kSwitchShown = 0x00483620u;
constexpr uint32_t kSwitchActive = 0x0048361Cu;
constexpr uint32_t kWidgets = 0x004E9610u;
constexpr uint32_t kUiUpdateWidgets = 0x002913A0u;
constexpr uint32_t kUiDrawWidgets = 0x00291910u;
constexpr uint32_t kUiSetTextString = 0x0028F510u;
constexpr uint32_t kUiSetTextX = 0x0028F590u;
constexpr uint32_t kUiFindWidget = 0x00290460u;
constexpr uint32_t kUiSetWidgetPos = 0x00290F60u;
constexpr uint32_t kUiSetWidgetsVisibleById = 0x00291110u;
constexpr uint32_t kUiGetWidgetSprite = 0x0028FE10u;
constexpr uint32_t kUiGetWidgetText = 0x0028F620u;
constexpr uint32_t kUiWindowFitToText = 0x0028D0C0u;
// The window's widgets: the cursor's bar, the list's window (its rows are its
// texts), the title, the pointing hand.
constexpr int32_t kBar = 1;
constexpr int32_t kRows = 2;
constexpr int32_t kTitle = 3;
constexpr int32_t kHand = 4;
constexpr uint32_t kTextBytes = 64u;
constexpr uint32_t kGetMenuResGroup = 0x00206A40u;
constexpr uint32_t kResFindValueById = 0x0042C3A0u;
// UiLayoutFrameRects(frame, width, height): a one-row window's pieces.
constexpr uint32_t kUiLayoutFrameRects = 0x0028BBB0u;
constexpr uint32_t kFontMeasureString = 0x0026DAF0u;
constexpr uint32_t kSysTextStyle = 0x004E7BA0u;
constexpr uint32_t kDrawListAddTexLoad = 0x001418C0u;
constexpr uint32_t kTextStyleInitPreset = 0x0026C540u;
constexpr uint32_t kTextStyleSetRgba = 0x0026F280u;
constexpr uint32_t kFontDrawText = 0x0026CDC0u;
constexpr uint32_t kDrawContext = 0x004810A4u;
constexpr int32_t kFontTexture = 0x338;
constexpr int kShadow = 2;
// The one-row frame and its height; the screen's lines (512 by 448).
constexpr int32_t kOneRowFrame = 0x715E;
constexpr int kOneRowHeight = 0x24;
constexpr int kScreenW = 512;
constexpr int kListTop = 344;
constexpr int kTextLeft = 116; // clear of the compass
// The title fits itself centred at line 164; moved to sit over the list.
constexpr int kTitleShift = kListTop - 26 - 164;
// The full map's window (MinimapSetFullView: from line 32, 384 high) ends over the
// title: the map is put on the frame after everything else is drawn, and would
// cover the window.
constexpr int kFullMapTop = 32;
constexpr int kFullMapHeight = kListTop - 26 - 13 - 5 - kFullMapTop;
constexpr int kMinWidth = 0x60;
constexpr int kLeftClear = 128;
constexpr int kMaxWidth = 440;

PS2Runtime *g_runtime = nullptr;
// Our texts (the widgets keep a pointer): the title, the row; and the title's fit.
uint32_t g_texts = 0u;
uint32_t g_fit = 0u;
bool g_open = false;
std::string g_shownTitle;
std::string g_shownRow;
int g_width = kMinWidth;
int g_titleShiftX = 0;
uint32_t g_measure = 0u;
uint32_t g_prompt = 0u;

int envInt(const char *name, int fallback)
{
    const char *value = std::getenv(name);
    return value && *value ? std::atoi(value) : fallback;
}

uint32_t call(uint8_t *rdram, const R5900Context *caller, uint32_t address, int32_t a0 = 0, int32_t a1 = 0,
              int32_t a2 = 0, int32_t a3 = 0)
{
    PS2Runtime::RecompiledFunction fn = g_runtime ? g_runtime->lookupFunction(address) : nullptr;
    if (!fn)
    {
        return 0;
    }
    R5900Context local = *caller;
    local.r[4] = _mm_set_epi64x(0, static_cast<int64_t>(a0));
    local.r[5] = _mm_set_epi64x(0, static_cast<int64_t>(a1));
    local.r[6] = _mm_set_epi64x(0, static_cast<int64_t>(a2));
    local.r[7] = _mm_set_epi64x(0, static_cast<int64_t>(a3));
    if (!rg::hooks::runToEnd(fn, address, rdram, local, g_runtime))
    {
        if (std::getenv("RG_TW_DEBUG"))
            std::fprintf(stderr, "[travel-window] call %08x did not finish\n", address);
        return 0;
    }
    return getRegU32(&local, 2);
}

// With a fifth argument (t0) and a float one ($f12).
uint32_t callWide(uint8_t *rdram, const R5900Context *caller, uint32_t address, int32_t a0, int32_t a1, int32_t a2,
                  int32_t a3, int32_t t0, float f12 = 0.0f)
{
    PS2Runtime::RecompiledFunction fn = g_runtime ? g_runtime->lookupFunction(address) : nullptr;
    if (!fn)
    {
        return 0;
    }
    R5900Context local = *caller;
    local.r[4] = _mm_set_epi64x(0, static_cast<int64_t>(a0));
    local.r[5] = _mm_set_epi64x(0, static_cast<int64_t>(a1));
    local.r[6] = _mm_set_epi64x(0, static_cast<int64_t>(a2));
    local.r[7] = _mm_set_epi64x(0, static_cast<int64_t>(a3));
    local.r[8] = _mm_set_epi64x(0, static_cast<int64_t>(t0));
    local.f[12] = f12;
    if (!rg::hooks::runToEnd(fn, address, rdram, local, g_runtime))
    {
        return 0;
    }
    return getRegU32(&local, 2);
}

void writeText(uint8_t *rdram, uint32_t at, const std::string &text)
{
    char buffer[kTextBytes] = {};
    std::snprintf(buffer, sizeof(buffer), "%s", text.c_str());
    std::memcpy(rdram + (at & 0x1FFFFFFFu), buffer, sizeof(buffer));
}

// A text's width in the screen's lines, as the game's font draws it; 0 when it cannot be.
int measure(uint8_t *rdram, const R5900Context *ctx, const std::string &text)
{
    if (!g_measure)
    {
        return 0;
    }
    const uint32_t at = g_measure + 8u;
    writeText(rdram, at, text);
    std::memset(rdram + (g_measure & 0x1FFFFFFFu), 0, 8);
    call(rdram, ctx, kFontMeasureString, static_cast<int32_t>(kSysTextStyle), static_cast<int32_t>(at),
         static_cast<int32_t>(g_measure), static_cast<int32_t>(g_measure + 4u));
    int32_t width = 0;
    std::memcpy(&width, rdram + (g_measure & 0x1FFFFFFFu), sizeof(width));
    if (width > 4096 || width < 0)
    {
        float asFloat = 0.0f;
        std::memcpy(&asFloat, &width, sizeof(asFloat));
        width = static_cast<int32_t>(asFloat);
    }
    return std::clamp(width, 0, 1024);
}

// The prompt under the window, in the game's letters and button marks as it
// writes over the field: its shadow, then it.
void drawPrompt(uint8_t *rdram, const R5900Context *ctx, const std::string &text, int y, int centre, int red = 0xFF, int green = 0xFF,
                int blue = 0xFF)
{
    if (!g_prompt)
    {
        return;
    }
    const int width = measure(rdram, ctx, text);
    writeText(rdram, g_prompt, text);
    uint32_t drawContext = 0u;
    std::memcpy(&drawContext, rdram + kDrawContext, sizeof(drawContext));
    callWide(rdram, ctx, kDrawListAddTexLoad, static_cast<int32_t>(drawContext), kFontTexture, 0, 0, 0, 1.0f);
    call(rdram, ctx, kTextStyleInitPreset, static_cast<int32_t>(kSysTextStyle), 1);
    const int x = std::max(centre - width / 2, kTextLeft);
    for (const int layer : {0, 1})
    {
        const int shade = layer == 0 ? 0x00 : red;
        const int shift = layer == 0 ? kShadow : 0;
        callWide(rdram, ctx, kTextStyleSetRgba, static_cast<int32_t>(kSysTextStyle), shade,
                 layer ? green : 0, layer ? blue : 0, 0x80);
        call(rdram, ctx, kFontDrawText, static_cast<int32_t>(kSysTextStyle), static_cast<int32_t>(g_prompt), x + shift,
             y + shift);
    }
    call(rdram, ctx, kTextStyleInitPreset, static_cast<int32_t>(kSysTextStyle), 1);
}

void hideSwitch(uint8_t *rdram)
{
    const int16_t zero16 = 0;
    std::memcpy(rdram + kSwitchShown, &zero16, sizeof(zero16));
    rdram[kSwitchActive] = 0u;
}

// The title's window made to fit its text, as LeaderSwitchOpenState does it.
void fitTitle(uint8_t *rdram, const R5900Context *ctx)
{
    uint8_t *fit = rdram + (g_fit & 0x1FFFFFFFu);
    std::memset(fit, 0, 0x34);
    const uint32_t sprite = call(rdram, ctx, kUiGetWidgetSprite, static_cast<int32_t>(kWidgets), kTitle, 0);
    const uint32_t text = call(rdram, ctx, kUiGetWidgetText, static_cast<int32_t>(kWidgets), kTitle, 0);
    if (!sprite || !text)
    {
        return;
    }
    const uint32_t words[] = {sprite, text, 0u, 0u, 0x3Cu, 0x0Cu, 0x1Cu, 0x08u, 0u, 0u, 0x200u, 0x148u};
    std::memcpy(fit, words, sizeof(words));
    const int16_t four = 4;
    std::memcpy(fit + 0x30, &four, sizeof(four));
    call(rdram, ctx, kUiWindowFitToText, static_cast<int32_t>(g_fit), 0, 0, 0);
}

void dumpWidgets(uint8_t *rdram, const R5900Context *ctx)
{
    for (int32_t id = 1; id <= 6; ++id)
    {
        const uint32_t widget = call(rdram, ctx, kUiFindWidget, static_cast<int32_t>(kWidgets), id);
        std::fprintf(stderr, "[travel-window] widget %d at %08x:", id, widget);
        if (widget)
        {
            for (uint32_t i = 0; i < 0x40u; i += 4u)
            {
                uint32_t v = 0u;
                std::memcpy(&v, rdram + ((widget + i) & 0x1FFFFFFFu), sizeof(v));
                std::fprintf(stderr, " %08x", v);
            }
        }
        std::fprintf(stderr, "\n");
    }
}

} // namespace

int draw(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, const rg::fasttravel::List &list)
{
    g_runtime = runtime;
    if (!g_texts || !g_fit)
    {
        return -1;
    }
    const uint32_t title = g_texts;
    const uint32_t row = g_texts + kTextBytes;
    const int count = static_cast<int>(list.names.size());
    if (!g_open)
    {
        call(rdram, ctx, kMenuEasyStackInit, kEasyStackSize);
        call(rdram, ctx, kLeaderSwitchInit);
        call(rdram, ctx, kLeaderSwitchOpen, static_cast<int32_t>(kSwitchMachine), 1);
        hideSwitch(rdram);
        if (!call(rdram, ctx, kUiFindWidget, static_cast<int32_t>(kWidgets), kRows))
        {
            return -1;
        }
        // One row: ours; the others empty.
        call(rdram, ctx, kUiSetTextString, static_cast<int32_t>(kWidgets), kRows, static_cast<int32_t>(row), 0);
        call(rdram, ctx, kUiSetTextString, static_cast<int32_t>(kWidgets), kRows, 0, 1);
        call(rdram, ctx, kUiSetTextString, static_cast<int32_t>(kWidgets), kRows, 0, 2);
        call(rdram, ctx, kUiSetTextString, static_cast<int32_t>(kWidgets), kTitle, static_cast<int32_t>(title), 0);
        // The arrows say the d-pad changes it: no pointing hand.
        call(rdram, ctx, kUiSetWidgetsVisibleById, static_cast<int32_t>(kWidgets), kHand, 0, 1);
        // The window as wide as the longest name: the leader switch's frame for
        // one row (0x715E, the one it uses with one other member).
        int widest = measure(rdram, ctx, "[ar-l] No transporter here yet [ar-r]");
        for (const std::string &name : list.names)
        {
            widest = std::max(widest, measure(rdram, ctx, "[ar-l] " + name + " [ar-r]"));
        }
        g_width = std::clamp(widest + envInt("RG_TW_PAD", 40), kMinWidth, kMaxWidth);
        const uint32_t res = call(rdram, ctx, kGetMenuResGroup);
        const uint32_t frame = res ? call(rdram, ctx, kResFindValueById, static_cast<int32_t>(res), kOneRowFrame) : 0u;
        const uint32_t widget = call(rdram, ctx, kUiFindWidget, static_cast<int32_t>(kWidgets), kRows);
        if (frame && widget)
        {
            std::memcpy(rdram + ((widget + 0x20u) & 0x1FFFFFFFu), &frame, sizeof(frame));
            call(rdram, ctx, kUiLayoutFrameRects, static_cast<int32_t>(frame), g_width,
                 envInt("RG_TW_H", kOneRowHeight));
        }
        // Centred, clear of the compass in the corner.
        const int x = std::max((kScreenW - g_width) / 2, kLeftClear);
        g_titleShiftX = x + g_width / 2 - kScreenW / 2;
        const int y = envInt("RG_TW_Y", kListTop);
        call(rdram, ctx, kUiSetWidgetPos, static_cast<int32_t>(kWidgets), kBar, x, y);
        call(rdram, ctx, kUiSetWidgetPos, static_cast<int32_t>(kWidgets), kRows, x, y);
        g_shownTitle.clear();
        g_shownRow.clear();
        g_open = true;
        if (std::getenv("RG_TW_DEBUG"))
        {
            std::fprintf(stderr, "[travel-window] widest %d, width %d, frame %08x\n", widest, g_width, frame);
            dumpWidgets(rdram, ctx);
        }
    }
    const int selected = list.selected < count ? list.selected : count - 1;
    std::string titleText = list.area.empty() ? "Fast Travel" : list.area;
    std::string rowText = count == 0      ? "No transporter here yet"
                          : selected < 0 ? "[ar-l] Choose a transporter [ar-r]"
                                         : "[ar-l] " + list.names[static_cast<size_t>(selected)] + " [ar-r]";
    if (titleText != g_shownTitle)
    {
        writeText(rdram, title, titleText);
        fitTitle(rdram, ctx);
        call(rdram, ctx, kUiSetWidgetPos, static_cast<int32_t>(kWidgets), kTitle, g_titleShiftX,
             envInt("RG_TW_TITLEDY", kTitleShift));
        g_shownTitle = titleText;
    }
    if (rowText != g_shownRow)
    {
        writeText(rdram, row, rowText);
        // Centred in the row.
        const int x = std::max((g_width - measure(rdram, ctx, rowText)) / 2, 8);
        call(rdram, ctx, kUiSetTextX, static_cast<int32_t>(kWidgets), kRows, x, 0);
        g_shownRow = rowText;
    }
    call(rdram, ctx, kUiUpdateWidgets, static_cast<int32_t>(kWidgets));
    call(rdram, ctx, kUiDrawWidgets, static_cast<int32_t>(kWidgets));
    const int bottom = envInt("RG_TW_Y", kListTop) + kOneRowHeight;
    if (count > 0 && selected >= 0)
    {
        char prompt[kTextBytes] = {};
        std::snprintf(prompt, sizeof(prompt), "(X): Travel    %d/%d", selected + 1, count);
        drawPrompt(rdram, ctx, prompt, bottom + envInt("RG_TW_PROMPTDY", 5), kScreenW / 2 + g_titleShiftX);
    }
    return bottom;
}

void drawBounties(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, const std::string &bounties, bool picker)
{
    g_runtime = runtime;
    if (!bounties.empty())
        drawPrompt(rdram, ctx, "Quarry: " + bounties, kListTop + kOneRowHeight + 26,
                   kScreenW / 2 + (picker ? g_titleShiftX : 0), 0x80, 0x68, 0x58);
}

void close(uint8_t *rdram)
{
    if (g_open)
    {
        hideSwitch(rdram);
        g_open = false;
    }
}

int fullMapHeight(int gameHeight)
{
    return rg::fasttravel::logic::shortenFullMap(rg::fasttravel::enabled(), !rg::fasttravel::bountySpots().empty())
               ? kFullMapHeight
               : gameHeight;
}

void install(PS2Runtime &runtime)
{
    g_runtime = &runtime;
    g_texts = runtime.guestCalloc(2, kTextBytes);
    g_fit = runtime.guestCalloc(1, 0x40);
    g_measure = runtime.guestCalloc(1, 8u + kTextBytes);
    g_prompt = runtime.guestCalloc(1, kTextBytes);
}

} // namespace rg::travelwindow
