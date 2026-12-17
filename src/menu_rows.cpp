#include "menu_rows.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "game_call.h"
#include "menu_art.h"
#include "menu_pages.h"
#include "menu_row_art_logic.h"
#include "menu_rows_logic.h"
#include "ps2_runtime.h"
#include "scene_timing.h"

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

constexpr uint32_t kNodeNext = 8u, kNodeBytes = 0x10u, kWidgetBytes = 0xA0u, kSpriteBytes = 0x20u;
constexpr uint32_t kParentId = 2u, kName = 4u, kX = 0x14u, kY = 0x18u, kFlags = 0x1Cu, kSprites = 0x20u, kParent = 0x84u;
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

// The block our widgets live in: eight of them with their nodes and a few sprites each, then
// the rail's own longer lists.
constexpr uint32_t kOurWidgets = 8u, kOurSprites = 8u, kRailSprites = 14u;
constexpr uint32_t kWidgetsAt = kOurWidgets * kNodeBytes, kSpritesAt = kWidgetsAt + kOurWidgets * kWidgetBytes;
constexpr uint32_t kHolesAt = kSpritesAt + kOurWidgets * kOurSprites * kSpriteBytes;
constexpr uint32_t kSlotsAt = kHolesAt + kRailSprites * kSpriteBytes;
constexpr uint32_t kBlockBytes = kSlotsAt + kRailSprites * kSpriteBytes;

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
        undo.number(g_widgets[kPlate + uint32_t(i)] + kY, y(kPlate + uint32_t(i)) + float(by));
        undo.number(g_widgets[kShadow + uint32_t(i)] + kY, y(kShadow + uint32_t(i)) + float(by));
        const uint32_t icon = sprites(kIcon + uint32_t(i));
        undo.half(icon + kSpriteY, get<int16_t>(rdram, icon + kSpriteY) + by);
    }
    undo.number(g_widgets[kFlash] + kY, flight(y(kFlash), std::clamp<int>(get<int16_t>(rdram, kSavedRow), 0, kGameRows - 1)));

    // A row that isn't chosen, to copy; the Factory's, or Allies' when that is.
    const uint32_t plain = row == kFactory ? 1u : uint32_t(kFactory);
    const float plainX = get<float>(rdram, g_widgets[kPlate + plain] + kX);
    const float plainShadowX = get<float>(rdram, g_widgets[kShadow + plain] + kX);
    const bool onTop = g_top > 0;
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
        put(rdram, widget + kY, 6.0f);
        setName(rdram, widget, "Itm_05");
        using namespace rg::menurowart;
        const int wordX = !has ? kLockedX : i == kInsectron ? kInsectX : kToadyX;
        const int wordW = !has ? kLockedWidth : i == kInsectron ? kInsectWidth : kToadyWidth;
        oneSprite(rdram, widget, 0, 0, wordW, kWordHeight, kSheetLeft + wordX, has ? kWordTop : kLockedTop, wordW, kWordHeight);
        widget = copyWidget(rdram, n + 3u, g_widgets[kIcon + 1u], g_nodes[kIcon + system], undo);
        if (has)
        {
            setName(rdram, widget, "Itm_05");
            oneSprite(rdram, widget, 9, top - 2, 32, 32, kSheetLeft + (i * 2 + (chosen ? 0 : 1)) * rg::menurowart::kIcon, rg::menurowart::kSheetTop, 31, 31);
        }
        else
        {
            setName(rdram, widget, "topmenu_06a");
            oneSprite(rdram, widget, 9, top - 2, 32, 32, 0x60, 0x60, 32, 32);
        }
    }
    if (row == kSystem && g_extra != kNone)
    {
        // The game has System chosen under ours: drawn as one that isn't.
        undo.word(openPlate + kSprites, get<uint32_t>(rdram, g_widgets[kPlate + plain] + kSprites));
        undo.number(openPlate + kX, plainX + g_out[kExtras]);
        undo.number(g_widgets[kShadow + system] + kX, plainShadowX + g_out[kExtras]);
        undo.half(sprites(kIcon + system) + kSpriteU, 224);
    }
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
    ctx->pc = getRegU32(ctx, 31);
}

void topOpen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (getRegU32(ctx, 5) != 0u)
        g_extra = kNone;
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
        for (int i = 0; i < kExtras; ++i)
            g_has[size_t(i)] = rg::menupages::unlocked(rdram, ctx, runtime, i);
    }
    g_top = 2;
    rg::menupages::frame(rdram, ctx, runtime);
    g_topSelect(rdram, ctx, runtime);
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
    if (rg::menupages::open())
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
    const Image art = sheet(g_letterColours, [](int x, int y) {
        const size_t at = size_t(y) * 256u + size_t(x);
        return (g_letters[at / 2u] >> (4u * (at & 1u))) & 15;
    }, rg::menuart::toady());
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

} // namespace rg::menurows
