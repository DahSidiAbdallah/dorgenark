#include "menu_rows.h"

#include "alchemax_almanac.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "game_call.h"
#include "menu_art.h"
#include "menu_equip.h"
#include "menu_pages.h"
#include "menu_row_art_logic.h"
#include "menu_rows_logic.h"
#include "ps2_runtime.h"
#include "scene_timing.h"
#include "typeface_letters.h"

// The game's main menu (its widgets' list at 0x4DB1B0): row i (0 to 7) is a plate 0x16 + i with
// its shadow 0x0D + i, its word 0x1E + i on it and its icon 0x39 + i in the rail. The game is
// left to run its eight rows as it does; only while the list is drawn are the rows moved closer
// together and two more put in, made of copies of the game's own.
namespace rg::menurows
{
namespace
{
using namespace logic;

constexpr uint32_t kTopOpen = 0x002969B0u, kTopSelect = 0x002953B0u, kTopClose = 0x00296380u;
constexpr uint32_t kCursorInput = 0x0028E170u, kTopSelectInputReturn = 0x002958BCu;
constexpr uint32_t kDrawWidgets = 0x00291910u;
constexpr uint32_t kLayoutEntries = 0x00294AD0u;
constexpr uint32_t kFindEntry = 0x0028EA40u;
constexpr uint32_t kLayout = 0x004DB1B0u, kEntries = 0x004DB1F0u;
constexpr uint32_t kEntryData = 4u, kEntryRow = 0x16u;
constexpr uint32_t kSavedRow = 0x00482344u;
constexpr uint32_t kRegisterPictures = 0x001594D0u;
// What the game's own rows do when they open: the rows slide off (TopMenuLayoutRows), the map
// under it all moves (widget 1), the hand goes; and back.
constexpr uint32_t kRowsAway = 0x00296790u, kMoveWidget = 0x00290E00u, kIsMoving = 0x00290D30u, kFadeAlpha = 0x00290690u;
constexpr uint32_t kSetState = 0x0028EDE0u, kMenuMachine = 0x00482350u, kTopState = 2u, kMap = 1u;
constexpr uint32_t kMapTime = 0x0047D5E4u, kHandTime = 0x0047D7BCu, kFlashTime = 0x0047D7C0u;
constexpr uint32_t kPlaceWidget = 0x00290F60u, kMoveEvenly = 0x00290F50u, kColour = 0x002905B0u, kFadeColour = 0x002904E0u;
// Where the map goes: Insectron's where the Factory's does, Toady's where Items' does, as his
// screen is reached through Items.
constexpr int kMapHome = -64;
constexpr int kMapTo[kExtras][2] = {{0, -512}, {-576, 0}};

constexpr uint32_t kNodeNext = 8u, kNodeBytes = 0x10u, kWidgetBytes = 0xA0u, kSpriteBytes = 0x20u;
constexpr uint32_t kParentId = 2u, kName = 4u, kX = 0x14u, kY = 0x18u, kFlags = 0x1Cu, kSprites = 0x20u, kParent = 0x84u;
constexpr uint32_t kSubItems = 0x24u, kTexts = 0x28u, kRed = 0x30u, kAlpha = 0x3Cu, kTextBytes = 0x10u;
constexpr uint32_t kHintStyle = 0x00020000u, kHintColour = 0xFF303030u; // as the Items screen's hints
// A sprite: x, y, width, height, its corner in the picture and its size there.
constexpr uint32_t kSpriteY = 2u, kSpriteH = 6u, kSpriteU = 8u, kSpriteV = 10u, kSpriteVh = 14u;
constexpr uint32_t kSpriteRepeatY = 0x14u, kSpriteStepY = 0x1Au;
constexpr uint32_t kMost = 0x240u;
enum Id : uint32_t
{
    kRail = 0xBu,
    kRailShadow = 0xCu,
    kShadow = 0xDu,
    kFill = 0x15u,
    kPlate = 0x16u,
    kWord = 0x1Eu,
    kFlash = 0x27u,
    kFlown = 0x41u, // the chosen row's icon, up in the round frame
    kHoles = 0x28u,
    kIcon = 0x39u,
    kRailSlots = 0x42u,
    kRailEnds = 0x43u,
    kHand = 0x227u,
    kOurs = 0x7D0u,
};

PS2Runtime::RecompiledFunction g_topOpen = nullptr, g_topSelect = nullptr, g_topClose = nullptr, g_input = nullptr,
                               g_draw = nullptr, g_register = nullptr;
std::atomic<bool> g_enabled{true};
bool g_drawing = false, g_asking = false;
int g_extra = kNone;
int g_top = 0;          // frames drawn since the top level last ran
bool g_painted = false; // the rows' icons and words are in the game's picture
std::array<bool, kExtras> g_has{};
std::array<float, kExtras + 1> g_out{}; // how far out each of ours, and System, stands
float g_handY = -1.0f;
bool g_systemOurs = false; // where System stands is ours to say
int g_opened = kNone;      // whose page is up
bool g_leaving = false;    // the map on its way back
float g_shown = 0.0f;      // how far its title and icon have come
Light g_light;             // its icon, lighting up as the game's do
std::array<bool, kExtras> g_news{};
uint32_t g_frames = 0u;
std::map<std::string, uint32_t> g_strings; // the hints' texts, each kept: the game knows them by address
std::array<uint32_t, kMost> g_widgets{}, g_nodes{};
uint32_t g_block = 0u;

template <class T> T get(const uint8_t *rdram, uint32_t at)
{
    T value{};
    at &= 0x1FFFFFFFu;
    if (at && at + sizeof(T) <= PS2_RAM_SIZE)
        std::memcpy(&value, rdram + at, sizeof(T));
    return value;
}
template <class T> void put(uint8_t *rdram, uint32_t at, T value)
{
    at &= 0x1FFFFFFFu;
    if (at && at + sizeof(T) <= PS2_RAM_SIZE)
        std::memcpy(rdram + at, &value, sizeof(T));
}

// What is changed for the drawing, to be put back after it.
struct Undo
{
    uint8_t *rdram;
    std::vector<std::pair<uint32_t, uint32_t>> was;
    void word(uint32_t at, uint32_t value)
    {
        was.push_back({at, get<uint32_t>(rdram, at)});
        put(rdram, at, value);
    }
    void number(uint32_t at, float value)
    {
        uint32_t bits = 0u;
        std::memcpy(&bits, &value, 4u);
        word(at, bits);
    }
    void half(uint32_t at, int value)
    {
        const uint32_t whole = at & ~3u, shift = (at & 2u) * 8u;
        word(whole, (get<uint32_t>(rdram, whole) & ~(0xFFFFu << shift)) | (uint32_t(uint16_t(value)) << shift));
    }
    ~Undo()
    {
        for (auto it = was.rbegin(); it != was.rend(); ++it)
            put(rdram, it->first, it->second);
    }
};

// The block our widgets live in: four for each row (its shadow, plate, word and icon), then an
// open page's title, icon and hints and the rows' "New", with their nodes and a few sprites
// each; then the rail's own longer lists and the hints' texts.
constexpr uint32_t kTitleWidget = 8u, kTitleWordWidget = 9u, kFlownWidget = 10u, kHintsWidget = 11u, kNewWidget = 12u;
constexpr uint32_t kMostHints = 24u;
constexpr uint32_t kOurWidgets = 14u, kOurSprites = 8u, kRailSprites = 14u;
constexpr uint32_t kWidgetsAt = kOurWidgets * kNodeBytes, kSpritesAt = kWidgetsAt + kOurWidgets * kWidgetBytes;
constexpr uint32_t kHolesAt = kSpritesAt + kOurWidgets * kOurSprites * kSpriteBytes;
constexpr uint32_t kSlotsAt = kHolesAt + kRailSprites * kSpriteBytes;
constexpr uint32_t kTextsAt = kSlotsAt + kRailSprites * kSpriteBytes;
constexpr uint32_t kBlockBytes = kTextsAt + (kMostHints + 1u) * kTextBytes;

uint32_t copySprites(uint8_t *rdram, uint32_t from, uint32_t to, uint32_t most)
{
    uint32_t count = 0u;
    for (; from && count + 1u < most && get<int16_t>(rdram, from + count * kSpriteBytes) != -1; ++count)
        std::memcpy(rdram + ((to + count * kSpriteBytes) & 0x1FFFFFFFu), rdram + ((from + count * kSpriteBytes) & 0x1FFFFFFFu),
                    kSpriteBytes);
    put<int16_t>(rdram, to + count * kSpriteBytes, -1);
    return count;
}

// A copy of a widget as ours number `n`, drawn right after the game's widget `after`.
uint32_t copyWidget(uint8_t *rdram, uint32_t n, uint32_t from, uint32_t after, Undo &undo)
{
    const uint32_t widget = g_block + kWidgetsAt + n * kWidgetBytes, node = g_block + n * kNodeBytes;
    std::memcpy(rdram + (widget & 0x1FFFFFFFu), rdram + (from & 0x1FFFFFFFu), 0x94u);
    put<uint16_t>(rdram, widget, uint16_t(kOurs + n));
    put(rdram, widget + 0x88u, 0u);
    put(rdram, widget + 0x8Cu, 0u);
    put(rdram, widget + 0x90u, 0u);
    const uint32_t sprites = g_block + kSpritesAt + n * kOurSprites * kSpriteBytes;
    copySprites(rdram, get<uint32_t>(rdram, from + kSprites), sprites, kOurSprites);
    put(rdram, widget + kSprites, sprites);
    put(rdram, node, widget);
    put(rdram, node + 4u, after);
    put(rdram, node + kNodeNext, get<uint32_t>(rdram, after + kNodeNext));
    undo.word(after + kNodeNext, node);
    return widget;
}

void setName(uint8_t *rdram, uint32_t widget, const char *name)
{
    char text[16] = {};
    std::snprintf(text, sizeof(text), "%s", name);
    std::memcpy(rdram + ((widget + kName) & 0x1FFFFFFFu), text, sizeof(text));
}

// One sprite as the whole widget.
void oneSprite(uint8_t *rdram, uint32_t widget, int x, int y, int w, int h, int u, int v, int uw, int vh)
{
    const uint32_t at = get<uint32_t>(rdram, widget + kSprites);
    const int16_t numbers[8] = {int16_t(x), int16_t(y), int16_t(w), int16_t(h), int16_t(u), int16_t(v), int16_t(uw), int16_t(vh)};
    std::memcpy(rdram + (at & 0x1FFFFFFFu), numbers, sizeof(numbers));
    put<int16_t>(rdram, at + kSpriteBytes, -1);
}

bool findWidgets(const uint8_t *rdram)
{
    g_widgets.fill(0u);
    g_nodes.fill(0u);
    uint32_t node = get<uint32_t>(rdram, kLayout);
    for (int n = 0; node && n < 4096; ++n, node = get<uint32_t>(rdram, node + kNodeNext))
    {
        const uint32_t widget = get<uint32_t>(rdram, node);
        if (!widget)
            break;
        const uint32_t id = get<uint16_t>(rdram, widget);
        if (id < kMost && !g_widgets[id])
        {
            g_widgets[id] = widget;
            g_nodes[id] = node;
        }
    }
    for (int row = 0; row < kGameRows; ++row)
        for (const uint32_t id : {kShadow, kPlate, kWord, kIcon})
            if (!g_widgets[id + uint32_t(row)] || !get<uint32_t>(rdram, g_widgets[id + uint32_t(row)] + kSprites))
                return false;
    for (const uint32_t id : {kRail, kRailShadow, kFill, kHoles, kRailSlots, kRailEnds, kHand, kFlash})
        if (!g_widgets[id])
            return false;
    return get<uint16_t>(rdram, g_widgets[kPlate] + kParentId) == kRail;
}

int gameRow(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t entry = callGame(rdram, ctx, runtime, kFindEntry, {kEntries, 1u});
    return entry ? get<int16_t>(rdram, entry + kEntryRow) : 0;
}

// An open page's part of the menu: its name on a plate, its icon in the round frame, and what
// the buttons do, in the column beside the rail, as the Items screen has them.
void openPage(uint8_t *rdram, uint32_t plain, Undo &undo)
{
    using namespace rg::menurowart;
    g_shown += ((g_leaving ? 0.0f : 1.0f) - g_shown) * 0.16f;
    const uint32_t last = g_nodes[kRailEnds];
    // The last put in is the first drawn: the hints, then the word over its plate.
    uint32_t widget = copyWidget(rdram, kHintsWidget, g_widgets[kPlate + plain], last, undo);
    put<uint16_t>(rdram, widget + kParentId, uint16_t(0u));
    put(rdram, widget + kParent, 0u);
    put(rdram, widget + kX, 0.0f);
    put(rdram, widget + kY, 0.0f);
    put<int16_t>(rdram, get<uint32_t>(rdram, widget + kSprites), -1);
    const uint32_t texts = g_block + kTextsAt;
    uint32_t count = 0u;
    if (g_shown > 0.9f)
        for (const rg::menupages::Hint &hint : rg::menupages::hints())
        {
            const auto kept = g_strings.find(hint.text);
            if (kept == g_strings.end() || count >= kMostHints)
                continue;
            const uint32_t at = texts + count++ * kTextBytes;
            put<int16_t>(rdram, at, int16_t(hint.x));
            put<int16_t>(rdram, at + 2u, int16_t(hint.y));
            put(rdram, at + 4u, kept->second);
            put(rdram, at + 8u, kHintStyle);
            put(rdram, at + 12u, kHintColour);
        }
    put<int16_t>(rdram, texts + count * kTextBytes, -1);
    put(rdram, widget + kTexts, texts);

    // Where the game draws an opened row's: behind the round frame and the rail.
    widget = copyWidget(rdram, kTitleWordWidget, g_widgets[kWord + plain], g_nodes[kWord + uint32_t(kSystem)], undo);
    put<uint16_t>(rdram, widget + kParentId, uint16_t(kOurs + kTitleWidget));
    put(rdram, widget + kParent, g_block + kWidgetsAt + kTitleWidget * kWidgetBytes);
    put(rdram, widget + kX, 19.3f);
    put(rdram, widget + kY, 5.0f);
    setName(rdram, widget, "Itm_05");
    const bool insects = g_opened == kInsectron;
    oneSprite(rdram, widget, 0, 0, insects ? kInsectWidth : kToadyWidth, kWordHeight, kSheetLeft + (insects ? kInsectX : kToadyX), kWordTop,
              insects ? kInsectWidth : kToadyWidth, kWordHeight);
    widget = copyWidget(rdram, kTitleWidget, g_widgets[kPlate + plain], g_nodes[kPlate + uint32_t(kSystem)], undo);
    put(rdram, widget + kX, 90.0f);
    put(rdram, widget + kY, -42.0f + (kTitleY + 43.0f) * g_shown); // where the game's titles stand (Help's, measured)

    widget = copyWidget(rdram, kFlownWidget, g_widgets[kIcon + 1u], g_nodes[kFlown], undo);
    setName(rdram, widget, "Itm_05");
    oneSprite(rdram, widget, 0x30, 0xF, 40, 40, kSheetLeft + g_opened * 2 * rg::menurowart::kIcon, kSheetTop, 31, 31);
    const float left = g_leaving ? g_shown : 1.0f;
    for (uint32_t channel = 0u; channel < 3u; ++channel)
        put(rdram, widget + kRed + channel * 4u, g_light.frame);
    put(rdram, widget + kAlpha, g_light.frameAlpha * left);
}

void rearrange(uint8_t *rdram, int row, Undo &undo)
{
    const auto sprites = [&](uint32_t id) { return get<uint32_t>(rdram, g_widgets[id] + kSprites); };
    // The rail: its shadow repeats one piece, the slots and the holes under the icons are lists.
    const uint32_t shadow = sprites(kRailShadow);
    undo.half(shadow + kSpriteH, kPitch);
    undo.half(shadow + kSpriteV, 75);
    undo.half(shadow + kSpriteVh, kPitch);
    undo.number(shadow + kSpriteRepeatY, float(kRows));
    undo.half(shadow + kSpriteStepY, kPitch);
    const int railEnd = kRailTop + kRows * kPitch;
    undo.half(shadow + kSpriteBytes + kSpriteY, railEnd - 1);
    undo.half(sprites(kRailEnds) + kSpriteBytes + kSpriteY, railEnd);
    const uint32_t holes = g_block + kHolesAt, slots = g_block + kSlotsAt;
    const uint32_t gameHoles = sprites(kHoles), gameSlots = sprites(kRailSlots);
    for (int slot = 0; slot < kRows; ++slot)
    {
        const uint32_t hole = holes + uint32_t(slot) * kSpriteBytes, piece = slots + uint32_t(slot) * kSpriteBytes;
        std::memcpy(rdram + (hole & 0x1FFFFFFFu), rdram + (gameHoles & 0x1FFFFFFFu), kSpriteBytes);
        put<int16_t>(rdram, hole + kSpriteY, int16_t(kRailTop + slot * kPitch + 1));
        std::memcpy(rdram + (piece & 0x1FFFFFFFu), rdram + (gameSlots & 0x1FFFFFFFu), kSpriteBytes);
        put<int16_t>(rdram, piece + kSpriteY, int16_t(kRailTop + slot * kPitch));
        put<int16_t>(rdram, piece + kSpriteH, int16_t(kPitch));
        put<int16_t>(rdram, piece + kSpriteV, 75);
        put<int16_t>(rdram, piece + kSpriteVh, int16_t(kPitch));
    }
    std::memcpy(rdram + ((holes + uint32_t(kRows) * kSpriteBytes) & 0x1FFFFFFFu),
                rdram + ((gameHoles + uint32_t(kGameRows) * kSpriteBytes) & 0x1FFFFFFFu), kSpriteBytes);
    put<int16_t>(rdram, holes + uint32_t(kRows + 1) * kSpriteBytes, -1);
    put<int16_t>(rdram, slots + uint32_t(kRows) * kSpriteBytes, -1);
    undo.word(g_widgets[kHoles] + kSprites, holes);
    undo.word(g_widgets[kRailSlots] + kSprites, slots);

    const auto y = [&](uint32_t id) { return get<float>(rdram, g_widgets[id] + kY); };
    for (int i = 0; i < kGameRows; ++i)
    {
        const int by = newY(slotOf(i)) - oldY(i);
        // An open page's plate is the chosen row's, flown up to the title's place: the move
        // fades as it leaves its row, so the title stands where the game puts it (moved with
        // its row, it went off the top or under the round frame, 2026-12-18).
        const float plateY = y(kPlate + uint32_t(i));
        const float moved = float(by) * titleShare(plateY, i);
        undo.number(g_widgets[kPlate + uint32_t(i)] + kY, plateY + moved);
        undo.number(g_widgets[kShadow + uint32_t(i)] + kY, y(kShadow + uint32_t(i)) + moved);
        const uint32_t icon = sprites(kIcon + uint32_t(i));
        undo.half(icon + kSpriteY, get<int16_t>(rdram, icon + kSpriteY) + by);
    }
    if (g_light.stage == Light::Off) // ours is sent from where its row is
        undo.number(g_widgets[kFlash] + kY, flight(y(kFlash), std::clamp<int>(get<int16_t>(rdram, kSavedRow), 0, kGameRows - 1)));

    // A row at rest to copy: of those above, the one furthest in, as one or two may still be
    // sliding out or back (copied, ours would sway with them).
    uint32_t plain = kFactory;
    for (uint32_t i = kFactory - 3u; i <= uint32_t(kFactory); ++i)
        if (int(i) != row && (int(plain) == row || get<float>(rdram, g_widgets[kPlate + i] + kX) < get<float>(rdram, g_widgets[kPlate + plain] + kX)))
            plain = i;
    // On the way to Toady's screen the game has its rows come in and go again, for Items: they
    // stay away.
    constexpr float kAway = -200.0f;
    const bool away = rg::alchemaxalmanac::visiting();
    if (away)
        for (uint32_t i = 0u; i < uint32_t(kGameRows); ++i)
        {
            undo.number(g_widgets[kPlate + i] + kX, kAway);
            undo.number(g_widgets[kShadow + i] + kX, kAway);
        }
    const float plainX = get<float>(rdram, g_widgets[kPlate + plain] + kX);
    const float plainShadowX = get<float>(rdram, g_widgets[kShadow + plain] + kX);
    const bool onTop = g_top > 0 && g_opened == kNone;
    for (int i = 0; i <= kExtras; ++i)
    {
        const bool chosen = onTop && (i < kExtras ? g_extra == i : row == kSystem && g_extra == kNone);
        float &out = g_out[size_t(i)];
        out += ((chosen ? 10.0f : 0.0f) - out) * 0.35f;
        if (std::fabs((chosen ? 10.0f : 0.0f) - out) < 0.3f)
            out = chosen ? 10.0f : 0.0f;
    }
    if (onTop)
    {
        const float to = float(newY(g_extra != kNone ? slotOfExtra(g_extra) : slotOf(row)) + 14);
        g_handY = g_handY < 0.0f ? to : g_handY + (to - g_handY) * 0.5f;
        undo.number(g_widgets[kHand] + kY, g_handY);
    }
    else if (g_opened != kNone && g_light.stage != Light::Off && g_handY >= 0.0f)
        undo.number(g_widgets[kHand] + kY, g_handY); // it goes out where it was
    else
        g_handY = -1.0f;

    const uint32_t system = uint32_t(kSystem);
    const uint32_t openPlate = g_widgets[kPlate + system], openSprites = get<uint32_t>(rdram, openPlate + kSprites);
    for (int i = 0; i < kExtras; ++i)
    {
        const uint32_t n = uint32_t(i) * 4u;
        const int top = newY(slotOfExtra(i));
        const bool chosen = g_extra == i, has = g_has[size_t(i)];
        uint32_t widget = copyWidget(rdram, n, g_widgets[kShadow + plain], g_nodes[kShadow + system], undo);
        put(rdram, widget + kX, plainShadowX + g_out[size_t(i)]);
        put(rdram, widget + kY, float(top + 3));
        widget = copyWidget(rdram, n + 1u, g_widgets[kPlate + plain], g_nodes[kPlate + system], undo);
        put(rdram, widget + kX, plainX + g_out[size_t(i)]);
        put(rdram, widget + kY, float(top));
        if (chosen)
        {
            // The chosen plate has its first sprite away, for the blue one the game puts in it.
            copySprites(rdram, openSprites, get<uint32_t>(rdram, widget + kSprites), kOurSprites);
            undo.half(g_widgets[kFill] + kParentId, int(kOurs + n + 1u));
            undo.word(g_widgets[kFill] + kParent, widget);
        }
        const uint32_t plate = widget;
        widget = copyWidget(rdram, n + 2u, g_widgets[kWord + plain], g_nodes[kWord + system], undo);
        put<uint16_t>(rdram, widget + kParentId, uint16_t(kOurs + n + 1u));
        put(rdram, widget + kParent, plate);
        put(rdram, widget + kX, 22.0f);
        put(rdram, widget + kY, has ? 5.0f : 6.0f);
        setName(rdram, widget, "Itm_05");
        using namespace rg::menurowart;
        const int wordX = !has ? kLockedX : i == kInsectron ? kInsectX : kToadyX;
        const int wordW = !has ? kLockedWidth : i == kInsectron ? kInsectWidth : kToadyWidth;
        const int wordH = has ? kWordHeight : kLockedHeight;
        oneSprite(rdram, widget, 0, 0, wordW, wordH, kSheetLeft + wordX, has ? kWordTop : kLockedTop, wordW, wordH);
        if (g_news[size_t(i)] && has && g_opened == kNone)
        {
            // Something to see there: the word swells as Revelation's does, and the game's "New".
            const float beat = 0.5f + 0.5f * std::sin(float(g_frames) * 0.1f);
            for (uint32_t channel = 0u; channel < 3u; ++channel)
                put(rdram, widget + kRed + channel * 4u, 1.0f + 0.5f * beat);
            const uint32_t mark = copyWidget(rdram, kNewWidget + uint32_t(i), g_widgets[kWord + plain], g_nodes[kIcon + system], undo);
            put<uint16_t>(rdram, mark + kParentId, uint16_t(kOurs + n + 1u));
            put(rdram, mark + kParent, plate);
            put(rdram, mark + kX, 88.0f);
            put(rdram, mark + kY, -3.0f);
            setName(rdram, mark, "topmenu_01");
            oneSprite(rdram, mark, 0, 0, 26, 12, 143, 36, 26, 12);
        }
        const bool lit = g_light.stage != Light::Off && (g_opened == i || (g_light.flaring() && chosen));
        if (g_opened == i && (g_leaving || g_light.railAlpha <= 0.0f))
            continue; // its icon is up in the round frame
        widget = copyWidget(rdram, n + 3u, g_widgets[kIcon + 1u], g_nodes[kIcon + system], undo);
        if (has)
        {
            setName(rdram, widget, "Itm_05");
            if (lit)
            {
                for (uint32_t channel = 0u; channel < 3u; ++channel)
                    put(rdram, widget + kRed + channel * 4u, g_light.rail);
                put(rdram, widget + kAlpha, g_light.railAlpha);
            }
            oneSprite(rdram, widget, 9, top - 2, 32, 32, kSheetLeft + (i * 2 + (chosen ? 0 : 1)) * rg::menurowart::kIcon, rg::menurowart::kSheetTop, 31, 31);
        }
        else
        {
            setName(rdram, widget, "topmenu_06a");
            oneSprite(rdram, widget, 9, top - 2, 32, 32, 0x60, 0x60, 32, 32);
        }
    }
    // While ours are chosen, and until System has come to rest after them, where it stands is
    // ours: the game takes it for chosen all along.
    const float gameX = get<float>(rdram, openPlate + kX), out = g_out[kExtras];
    if (g_extra != kNone && row == kSystem)
        g_systemOurs = true;
    else if (!onTop || (row == kSystem ? out >= 10.0f : std::fabs(gameX - plainX) < 0.01f))
        g_systemOurs = false;
    if (g_systemOurs)
    {
        undo.number(openPlate + kX, plainX + out);
        undo.number(g_widgets[kShadow + system] + kX, plainShadowX + out);
        if (g_extra != kNone)
        {
            undo.word(openPlate + kSprites, get<uint32_t>(rdram, g_widgets[kPlate + plain] + kSprites));
            undo.half(sprites(kIcon + system) + kSpriteU, 224);
        }
    }
    if (g_opened != kNone)
        openPage(rdram, plain, undo);
}

void drawWidgets(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_drawing || getRegU32(ctx, 4) != kLayout || !g_enabled.load(std::memory_order_relaxed) || !g_painted || !findWidgets(rdram))
    {
        g_draw(rdram, ctx, runtime);
        return;
    }
    if (!g_block)
        g_block = runtime->guestCalloc(1u, kBlockBytes, 16u);
    if (!g_block)
    {
        g_draw(rdram, ctx, runtime);
        return;
    }
    const int row = gameRow(rdram, ctx, runtime);
    ++g_frames;
    R5900Context call = *ctx;
    {
        Undo undo{rdram, {}};
        rearrange(rdram, row, undo);
        g_drawing = true; // the call comes back through this hook
        callGame(rdram, &call, runtime, kDrawWidgets, {kLayout});
        g_drawing = false;
    }
    if (g_top > 0)
        --g_top;
    else if (g_opened != kNone && rg::menupages::page() == nullptr && !rg::alchemaxalmanac::visiting())
    {
        g_opened = kNone; // the menu has gone on to another screen, and the page with it
        g_light = Light{};
    }
    ctx->pc = getRegU32(ctx, 31);
}

// A widget moved over time: the time goes in a float register, as the game hands it.
void moveMap(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, int x, int y)
{
    R5900Context call = *ctx;
    call.f[12] = get<float>(rdram, kMapTime);
    call.f[13] = 0.0f;
    callGame(rdram, &call, runtime, kMoveWidget, {kLayout, kMap, uint32_t(x), uint32_t(y), 3u});
}

// The page that has just opened, or is closing: what the game does for its own.
void followPage(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    const int page = rg::menupages::shown();
    // The light on its way up the rail, as far as it has come.
    const auto colour = [&](uint32_t id, float value) {
        R5900Context call = *ctx;
        call.f[12] = call.f[13] = call.f[14] = call.f[15] = value;
        callGame(rdram, &call, runtime, kColour, {kLayout, id});
    };
    // Quick Menus doubles the fades and slides asked for through callGame, where the game's own
    // of this light go by it: twice as fast as the other rows' (Dah 2026-12-18).
    const rg::menuequip::PlainSpeed plain;
    if (page != kNone && g_opened == kNone && g_light.stage == Light::Off)
    {
        g_light.start();
        colour(kFlash, 1.0f);
        R5900Context call = *ctx;
        call.f[12] = 0.0f;
        call.f[13] = get<float>(rdram, kHandTime);
        call.f[14] = -1.0f;
        callGame(rdram, &call, runtime, kFadeAlpha, {kLayout, kHand});
    }
    const bool leaves = g_light.step(g_opened != kNone && g_widgets[kFlash] && get<float>(rdram, g_widgets[kFlash] + kY) <= 0.0f);
    if (leaves && page != kNone)
    {
        R5900Context call = *ctx;
        callGame(rdram, &call, runtime, kPlaceWidget, {kLayout, kFlash, 0u, uint32_t(newY(slotOfExtra(page)))});
        call = *ctx;
        call.f[12] = get<float>(rdram, kFlashTime);
        callGame(rdram, &call, runtime, kMoveEvenly, {kLayout, kFlash, 0u, 0u, 0u});
        call = *ctx;
        call.f[12] = call.f[13] = call.f[14] = call.f[15] = 1.0f;
        call.f[16] = get<float>(rdram, kFlashTime);
        callGame(rdram, &call, runtime, kFadeColour, {kLayout, kFlash});
    }
    if (page != kNone && g_opened == kNone && !g_light.flaring())
    {
        g_opened = page;
        g_leaving = false;
        g_shown = 0.0f;
        callGame(rdram, ctx, runtime, kRowsAway, {});
        moveMap(rdram, ctx, runtime, kMapTo[page][0], kMapTo[page][1]);
    }
    if (g_opened != kNone && !g_leaving && rg::menupages::closing())
    {
        g_leaving = true;
        moveMap(rdram, ctx, runtime, kMapHome, kMapHome);
    }
    for (const rg::menupages::Hint &hint : rg::menupages::hints())
    {
        uint32_t &kept = g_strings[hint.text];
        if (!kept && (kept = runtime->guestCalloc(1u, uint32_t(hint.text.size() + 1u))) != 0u)
            std::memcpy(rdram + (kept & 0x1FFFFFFFu), hint.text.c_str(), hint.text.size() + 1u);
    }
    static const bool log = std::getenv("RG_MENU_ROWS_LOG") != nullptr;
    if (log && g_opened != kNone)
        std::fprintf(stderr, "[rows] page %d leaving %d map %g,%g to %g,%g\n", page, int(g_leaving), double(get<float>(rdram, g_widgets[kMap] + kX)), double(get<float>(rdram, g_widgets[kMap] + kY)), double(get<float>(rdram, g_widgets[kMap] + 0x60u)), double(get<float>(rdram, g_widgets[kMap] + 0x64u)));
    if (g_leaving && page == kNone && callGame(rdram, ctx, runtime, kIsMoving, {kLayout, kMap}) == 0u)
    {
        // The menu's top again, from its start: its rows come back in.
        g_opened = kNone;
        g_leaving = false;
        g_light = Light{};
        callGame(rdram, ctx, runtime, kSetState, {kMenuMachine, kTopState, 1u});
    }
}

// Which of ours the player has, and where there is something to see.
void askOwned(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    for (int i = 0; i < kExtras; ++i)
    {
        g_has[size_t(i)] = rg::menupages::unlocked(rdram, ctx, runtime, i);
        g_news[size_t(i)] = g_has[size_t(i)] && rg::menupages::news(rdram, ctx, runtime, i);
    }
}

void topOpen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (getRegU32(ctx, 5) != 0u)
    {
        g_extra = kNone;
        g_opened = kNone;
        g_light = Light{};
        askOwned(rdram, ctx, runtime);
    }
    g_topOpen(rdram, ctx, runtime);
}

void topSelect(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (getRegU32(ctx, 5) != 0u)
    {
        g_extra = rg::menupages::returning(g_extra);
        // Back from a screen one of ours sent the menu to: on that row again.
        const R5900Context look = *ctx;
        if (const uint32_t entry = g_extra != kNone ? callGame(rdram, &look, runtime, kFindEntry, {kEntries, 1u}) : 0u)
            put<int16_t>(rdram, entry + kEntryRow, int16_t(kSystem));
        askOwned(rdram, ctx, runtime);
        g_opened = kNone;
        g_leaving = false;
        g_light = Light{};
    }
    g_top = 2;
    rg::menupages::frame(rdram, ctx, runtime);
    const R5900Context look = *ctx;
    g_topSelect(rdram, ctx, runtime);
    followPage(rdram, &look, runtime);
}

void topClose(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_top = 0;
    g_topClose(rdram, ctx, runtime);
}

void cursorInput(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t back = getRegU32(ctx, 31);
    if (g_asking || back != kTopSelectInputReturn || getRegU32(ctx, 4) != kEntries || !g_enabled.load(std::memory_order_relaxed) || !g_painted)
    {
        g_input(rdram, ctx, runtime);
        return;
    }
    const rg::menupages::Exit exit = rg::menupages::takeExit();
    if (exit != rg::menupages::Exit::None)
    {
        // As the player would: Cross on Items, or Circle.
        if (exit == rg::menupages::Exit::Items)
        {
            const R5900Context look = *ctx;
            const uint32_t entry = callGame(rdram, &look, runtime, kFindEntry, {kEntries, 1u});
            if (entry)
            {
                put<int16_t>(rdram, entry + kEntryRow, 0);
                callGame(rdram, &look, runtime, kLayoutEntries, {entry + kEntryData, 0u});
            }
            g_extra = kNone;
        }
        ctx->r[2] = _mm_set_epi64x(0, exit == rg::menupages::Exit::Items ? 1 : 2);
        ctx->pc = back;
        return;
    }
    if (rg::menupages::open() || g_opened != kNone)
    {
        ctx->r[2] = _mm_setzero_si128(); // nothing pressed
        ctx->pc = back;
        return;
    }
    const R5900Context look = *ctx;
    const uint32_t entry = callGame(rdram, &look, runtime, kFindEntry, {kEntries, 1u});
    const Cursor before{entry ? get<int16_t>(rdram, entry + kEntryRow) : 0, g_extra};
    // With ours chosen the game is asked from a row in the middle, where a press is always one
    // step, held or not.
    constexpr int kMiddle = 3;
    if (entry && before.extra != kNone)
        put<int16_t>(rdram, entry + kEntryRow, int16_t(kMiddle));
    // To its end: it stops on the way wherever it calls back, and comes here again (g_asking).
    g_asking = true;
    const uint32_t answer = callGame(rdram, &look, runtime, kCursorInput, {kEntries, getRegU32(ctx, 5), getRegU32(ctx, 6), getRegU32(ctx, 7)});
    g_asking = false;
    ctx->r[2] = _mm_set_epi64x(0, static_cast<int32_t>(answer));
    ctx->pc = back;
    if (!entry)
        return;
    const int row = get<int16_t>(rdram, entry + kEntryRow);
    const Cursor now = before.extra != kNone ? step(before, row - kMiddle) : afterGame(before, row);
    g_extra = now.extra;
    if (now.row != row)
    {
        put<int16_t>(rdram, entry + kEntryRow, int16_t(now.row));
        R5900Context call = *ctx;
        callGame(rdram, &call, runtime, kLayoutEntries, {entry + kEntryData, 0u});
    }
    if (g_extra != kNone && getRegU32(ctx, 2) == 1u)
    {
        // Cross on ours: its page, or nothing while it reads "? ? ?".
        if (g_has[size_t(g_extra)])
            rg::menupages::show(g_extra);
        ctx->r[2] = _mm_setzero_si128();
    }
}

// The icons and the words, put into Itm_05 as the menu's pictures are registered: the letters
// come from topmenu_02a, which is registered before it.
constexpr uint32_t kArchiveEntries = 0x10u, kArchiveStride = 0x40u, kArchivePicture = 0x24u, kPictureHead = 0x10u;
std::vector<uint8_t> g_letters;
std::array<rg::menurowart::Colour, 16> g_letterColours{};
constexpr size_t kLitLetter = 7u, kLetterEdge = 2u; // of those: a letter's inside, and the dark round it

uint32_t pictureIn(const uint8_t *rdram, uint32_t archive, const char *name)
{
    archive &= 0x1FFFFFFFu;
    if (!archive || archive + kArchiveEntries > PS2_RAM_SIZE || std::memcmp(rdram + archive, "IM3", 4) != 0)
        return 0u;
    const uint32_t count = get<uint32_t>(rdram, archive + 8u);
    for (uint32_t i = 0; i < count && i < 256u; ++i)
    {
        const uint32_t entry = archive + kArchiveEntries + i * kArchiveStride;
        if (entry + kArchiveStride > PS2_RAM_SIZE)
            break;
        if (std::strncmp(reinterpret_cast<const char *>(rdram + entry), name, 0x20u) != 0)
            continue;
        const uint32_t tim = archive + get<uint32_t>(rdram, entry + kArchivePicture);
        return tim + 0x40u <= PS2_RAM_SIZE && std::memcmp(rdram + tim, "TIM2", 4) == 0 ? tim : 0u;
    }
    return 0u;
}

void paint(uint8_t *rdram, uint32_t archive)
{
    using namespace rg::menurowart;
    struct Picture
    {
        uint32_t pixels = 0u, palette = 0u;
    };
    const auto open = [&](const char *name, uint8_t type, Picture &out) {
        const uint32_t tim = pictureIn(rdram, archive, name);
        const uint32_t head = tim + kPictureHead;
        if (!tim || get<uint8_t>(rdram, head + 0x13u) != type || get<uint16_t>(rdram, head + 0x14u) != 256u ||
            get<uint16_t>(rdram, head + 0x16u) != 128u)
            return false;
        out.pixels = head + get<uint16_t>(rdram, head + 0xCu);
        out.palette = out.pixels + get<uint32_t>(rdram, head + 8u);
        return out.palette + 1024u <= PS2_RAM_SIZE;
    };
    Picture from, to;
    if (open("topmenu_02a", 4u, from))
    {
        g_letters.assign(rdram + from.pixels, rdram + from.pixels + 256u * 128u / 2u);
        std::memcpy(g_letterColours.data(), rdram + from.palette, 64u);
    }
    if (g_letters.empty() || !open("Itm_05", 5u, to))
        return;
    // The words, in the colours of the game's: its letters' lightest and their dark edge.
    const auto word = [&](int which, int width) {
        Image out(width, kWordHeight);
        const std::vector<uint8_t> drawn = rg::typeface::ownWord(which, uint32_t(width), uint32_t(kWordHeight),
                                                                 g_letterColours[kLitLetter].data(), g_letterColours[kLetterEdge].data());
        if (drawn.size() == out.at.size() * 4u)
            std::memcpy(out.at.data(), drawn.data(), drawn.size());
        return out;
    };
    const Image art = sheet(g_letterColours, [](int x, int y) {
        const size_t at = size_t(y) * 256u + size_t(x);
        return (g_letters[at / 2u] >> (4u * (at & 1u))) & 15;
    }, word(kInsectron, kInsectWidth), word(kToady, kToadyWidth), rg::menuart::toady());
    std::vector<uint8_t> picture(256u * 128u);
    std::array<Colour, 256> colours;
    for (int y = 0; y < 128; ++y)
        for (int x = 0; x < 256; ++x)
            picture[size_t(y) * 256u + size_t(x)] = rdram[to.pixels + swizzled(x, y, 256)];
    for (size_t i = 0; i < 256u; ++i)
        std::memcpy(&colours[i], rdram + to.palette + clutEntry(i) * 4u, 4u);
    // Already there: the same copy registered again.
    const bool ours = colours[picture[size_t(kSheetTop + 15) * 256u + size_t(kSheetLeft + 15)]][3] != 0u;
    if (!ours)
    {
        constexpr int kColours = 60;
        const Palette shared = share(colours, picture, art, kColours);
        for (int y = 0; y < 128; ++y)
            for (int x = 0; x < 256; ++x)
            {
                const int u = x - kSheetLeft, v = y - kSheetTop;
                const uint8_t index = u >= 0 && v >= 0 && u < art.width && v < art.height && art.pixel(u, v)[3] != 0u
                                          ? shared.sheet[size_t(v) * size_t(art.width) + size_t(u)]
                                          : shared.remap[picture[size_t(y) * 256u + size_t(x)]];
                rdram[to.pixels + swizzled(x, y, 256)] = index;
            }
        for (size_t i = 0; i < 256u; ++i)
            std::memcpy(rdram + to.palette + clutEntry(i) * 4u, &shared.colours[i], 4u);
    }
    // As they lie in the picture now, for Sharp Letters to know them.
    const uint64_t hash = rg::typeface::paletteHash256(rdram + to.palette);
    for (const auto &[which, left, width] : {std::array<int, 3>{kInsectron, kInsectX, kInsectWidth}, {kToady, kToadyX, kToadyWidth}})
    {
        std::vector<uint8_t> box(size_t(width) * size_t(kWordHeight) * 4u);
        for (int y = 0; y < kWordHeight; ++y)
            for (int x = 0; x < width; ++x)
            {
                const uint8_t index = rdram[to.pixels + swizzled(kSheetLeft + left + x, kWordTop + y, 256)];
                std::memcpy(&box[(size_t(y) * size_t(width) + size_t(x)) * 4u], rdram + to.palette + clutEntry(index) * 4u, 4u);
            }
        rg::typeface::noteOwnWord(which, hash, uint16_t(kSheetLeft + left), uint16_t(kWordTop), uint16_t(width), uint16_t(kWordHeight), box.data());
    }
    if (!g_painted)
        std::fprintf(stderr, "[rg] the main menu's Insectron and Toady rows drawn into its pictures\n");
    g_painted = true;
}

void registerPictures(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    paint(rdram, getRegU32(ctx, 5));
    g_register(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (const char *value = std::getenv("RG_MENU_ROWS"))
        g_enabled.store(*value != '0', std::memory_order_relaxed);
    if (!rg::timing::hookFunction(runtime, kDrawWidgets, &drawWidgets, g_draw) ||
        !rg::timing::hookFunction(runtime, kTopOpen, &topOpen, g_topOpen) ||
        !rg::timing::hookFunction(runtime, kTopSelect, &topSelect, g_topSelect) ||
        !rg::timing::hookFunction(runtime, kTopClose, &topClose, g_topClose) ||
        !rg::timing::hookFunction(runtime, kCursorInput, &cursorInput, g_input) ||
        !rg::timing::hookFunction(runtime, kRegisterPictures, &registerPictures, g_register))
    {
        std::fprintf(stderr, "[rg] the main menu keeps the game's eight rows\n");
        g_enabled.store(false, std::memory_order_relaxed);
    }
}

void setEnabled(bool on)
{
    if (std::getenv("RG_MENU_ROWS") == nullptr)
        g_enabled.store(on, std::memory_order_relaxed);
}
bool enabled()
{
    return g_enabled.load(std::memory_order_relaxed);
}
bool mainMenuInput(uint32_t list, uint32_t back)
{
    return list == kEntries && (g_asking || back == kTopSelectInputReturn);
}
bool pointerStep(int y, int row, int &step)
{
    if (!enabled() || !g_painted)
        return false;
    step = g_opened != kNone ? 0 : towardsPointer(y, {row, g_extra});
    return true;
}

} // namespace rg::menurows
