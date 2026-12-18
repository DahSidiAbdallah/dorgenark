#include "pc_saves.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <string>
#include <utility>

#include <smmintrin.h>

#include "game_call.h"
#include "overlay/overlay_manager.h"
#include "runtime/ee_scheduler.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "save_marks_logic.h"
#include "scene_timing.h"
#include "square_minimap.h"

namespace rg::pcsaves
{
namespace
{

constexpr uint32_t kSaveModeDispatch = 0x00375DF0u;
constexpr uint32_t kSaveMsgBoxShow = 0x00376BF0u;
// a0 the message: its one line jumps to MsgTableLookup, past the function table.
constexpr uint32_t kSaveMenuMsgLookup = 0x00376B30u;
constexpr int kRepeat = 24;

// The two screens that ask for a memory card slot: the title's Load and the
// transporter's Save, each with the same callbacks.
struct PortScreen
{
    const char *overlay;
    uint32_t open;
    uint32_t enter;
    uint32_t tick;
    uint32_t confirm;
    uint32_t cancel;
    uint32_t listCancel;
    uint32_t error;
};
constexpr PortScreen kTitle{"title",    0x004EEDC0u, 0x004EE1E0u, 0x004EE190u,
                            0x004EE120u, 0x004EE0C0u, 0x004EE8C0u, 0x004EEB70u};
constexpr PortScreen kNormal{"normal",   0x0051A3C0u, 0x00519900u, 0x005198B0u,
                             0x00519830u, 0x005197A0u, 0x00519C20u, 0x0051A000u};
// Frames for the slot list's grid to settle before the answer.
constexpr int kPortWait = 2;

constexpr int kMsgChecking = 3;
constexpr int kMsgChooseSlot = 24;
constexpr int kMsgCheckingCards = 200;
// "Saving" and "Loading" with their warnings, and "Formatting": a PC doesn't wait.
constexpr int kMsgSaving = 6;
constexpr int kMsgLoading = 7;
constexpr int kMsgFormatting = 16;
constexpr uint32_t kTitleProgress = 0x004EDE10u;
constexpr uint32_t kNormalProgress = 0x00519E50u;
constexpr int kMsgLoadThis = 21;
constexpr int kMsgLoaded = 22;
// The title's load: its steps (1 asks Yes or No, 4 waits on "loaded"), answered as
// if Cross were pressed, which keeps the game's own path and any error.
constexpr uint32_t kTitleLoadConfirm = 0x004EE2C0u;
constexpr uint32_t kTitleLoadStep = 0x0048420Cu;
constexpr uint32_t kPad = 0x004B2570u;
constexpr uint32_t kPadButtons = 0x4u;
constexpr uint32_t kPadPrevious = 0x5Cu;
constexpr uint32_t kCross = 0x40u;
// The memory card slot tabs: a0 the slot, a1 their picture widget, a2 their frame,
// on the save screens' layout; SaveSetPort is what the rest of the game needs.
constexpr uint32_t kTitlePortDraw = 0x004EDE70u;
constexpr uint32_t kNormalPortDraw = 0x00519E80u;
constexpr uint32_t kSaveSetPort = 0x0037B7C0u;
constexpr uint32_t kSaveLayout = 0x004831D4u;
constexpr uint32_t kWidgetFlags = 0x1Cu;
// The black screens: the title's first state with something to show, the title's
// file list, and the field.
constexpr uint32_t kTitleEnterState = 0x004EBDF0u;
constexpr uint32_t kTitleListEnter = 0x004EE9C0u;
constexpr uint32_t kModeField = 6u;
// The rows and the folders: the card's folder names are all made by these. The folder
// path's maker copies its format first, so its slot has to change before that.
constexpr uint32_t kSprintf = 0x001343B8u;
constexpr uint32_t kBuildSaveDir = 0x00376460u;
constexpr uint32_t kFolderFormats[] = {0x00463900u, 0x00463920u, 0x00463A00u};
constexpr int kSlots = 50;
constexpr int kAutosaveRow = 0;
constexpr int kAutosaveFolder = kSlots - 1;
// A row's file number, set from inside these (by their return addresses).
constexpr uint32_t kSubItemValue = 0x00291250u;
constexpr uint32_t kRowNumberReturn = 0x0037863Cu;
constexpr uint32_t kOtherRowNumberReturns[] = {0x00377CC0u, 0x0037AE14u};
constexpr int kRegRow = 16;   // s0
constexpr int kRegTitle = 18; // s2: the row's title line
constexpr int kVisibleRows = 3;
constexpr uint32_t kTitleRefresh = 0x004EDEB0u;
constexpr uint32_t kNormalRefresh = 0x00518A80u;
// Each row's two lines of text, 0x100 apart.
constexpr uint32_t kRowText = 0x004831F8u;
constexpr uint32_t kRowTextBytes = 0x100u;
constexpr uint32_t kSaveManager = 0x004831D0u;
constexpr uint32_t kSlotEntries = 0x78u;
constexpr uint16_t kAutosaveTitleX = 0x10u;
constexpr uint16_t kAutosaveTitleY = 8u;
constexpr uint32_t kTitleColour = 0xFF303030u;
constexpr const char *kAutosaveName = "Autosave";
[[maybe_unused]] constexpr const char *kAutosavePrefix = "Autosave: ";
constexpr const char *kAutosaveEmpty = "No autosave yet.";
constexpr uint32_t kSecondLineText = 0x80u;
constexpr uint32_t kTextEntryBytes = 0x10u;
constexpr int kEmptyTextX = 155;
constexpr int kEmptyTextY = 0x38;
// The message box's file number, and its strings' way of saying so.
constexpr uint32_t kSlotInfoReturn = 0x00376BD4u;
constexpr uint32_t kMessageTextBytes = 256u;
// The Save list: a new file's first question, Yes starting at 2.
constexpr uint32_t kNormalNewFileTick = 0x00519020u;
constexpr uint32_t kNewFileStep = 0x00484810u;
constexpr int16_t kNewFileMade = 2;
constexpr uint32_t kNormalListEnter = 0x00519D50u;
constexpr uint32_t kListCursor = 0x12u;
constexpr uint32_t kListTop = 0x16u;
// A row chosen in the Save list, and the menus' sounds (PlayMenuSeThunk: 6 says no).
constexpr uint32_t kNormalListConfirm = 0x00519C60u;
constexpr uint32_t kPlayMenuSe = 0x00376B20u;
constexpr uint32_t kRefusedSe = 6u;
// The manager's mode and its result (SaveGetResultStatus), and the slot it is at.
constexpr uint32_t kSaveMgrSetMode = 0x0037B9E0u;
constexpr uint32_t kSaveResult = 0x0037B970u;
constexpr uint32_t kManagerSlot = 0x4EEu;

struct Message
{
    int id;
    const char *text;
};
constexpr Message kMessages[] = {
    {4, "Save data isn't set up yet.\nCreate a new save file?"},
    {10, "No save data found."},
    {11, "Couldn't read the save data."},
    {12, "Not enough space for a new file.\nAt least <SIZE1> KB is needed."},
    {13, "Not enough space to save.\nAt least <SIZE1> KB is needed."},
    {14, "Couldn't set up the save data."},
    {20, "Save data isn't set up yet.\nAt least <SIZE1> KB is needed.\nCreate a new save file?"},
    {23, "No Rogue Galaxy saves found."},
    {201, "No save data found.\nAt least <SIZE1> KB is needed to save.\nBegin the game anyway?"},
    {202, "Not enough space to save.\nAt least <SIZE1> KB is needed.\nBegin the game anyway?"},
    {203, "Not enough space to save.\nAt least <SIZE1> KB is needed.\nBegin the game anyway?"},
};

PS2Runtime::RecompiledFunction g_dispatch = nullptr;
PS2Runtime::RecompiledFunction g_show = nullptr;
PS2Runtime::RecompiledFunction g_lookup = nullptr;
PS2Runtime::RecompiledFunction g_titleProgress = nullptr;
PS2Runtime::RecompiledFunction g_normalProgress = nullptr;
PS2Runtime::RecompiledFunction g_loadConfirm = nullptr;
PS2Runtime::RecompiledFunction g_titlePortDraw = nullptr;
PS2Runtime::RecompiledFunction g_normalPortDraw = nullptr;
PS2Runtime::RecompiledFunction g_titleEnterState = nullptr;
PS2Runtime::RecompiledFunction g_titleListEnter = nullptr;
PS2Runtime::RecompiledFunction g_sprintf = nullptr;
PS2Runtime::RecompiledFunction g_buildSaveDir = nullptr;
PS2Runtime::RecompiledFunction g_subItemValue = nullptr;
PS2Runtime::RecompiledFunction g_titleRefresh = nullptr;
PS2Runtime::RecompiledFunction g_normalRefresh = nullptr;
PS2Runtime::RecompiledFunction g_normalNewFileTick = nullptr;
PS2Runtime::RecompiledFunction g_normalListEnter = nullptr;
PS2Runtime::RecompiledFunction g_normalListConfirm = nullptr;
PS2Runtime::RecompiledFunction g_setMode = nullptr;
PS2Runtime::RecompiledFunction g_saveResult = nullptr;
savemarks::logic::SaveWatch g_saveWatch; // the game thread's

struct PortOriginals
{
    PS2Runtime::RecompiledFunction open = nullptr;
    PS2Runtime::RecompiledFunction enter = nullptr;
    PS2Runtime::RecompiledFunction tick = nullptr;
    PS2Runtime::RecompiledFunction confirm = nullptr;
    PS2Runtime::RecompiledFunction cancel = nullptr;
    PS2Runtime::RecompiledFunction listCancel = nullptr;
    PS2Runtime::RecompiledFunction error = nullptr;
};
PortOriginals g_title;
PortOriginals g_normal;

std::atomic<bool> g_enabled{true};
// A wait with nothing to look at: from boot to the title, into the file list, and
// from a loaded save to the field.
std::atomic<bool> g_hurry{true};
uint32_t g_strings[std::size(kMessages)] = {};

// The repeated step (the game's thread).
bool g_repeating = false;
int g_stepsLeft = 0;
uint32_t g_stepReturn = 0u;
uint32_t g_stepObject = 0u;

// The slot question: frames left before answering it, whether to back out instead,
// and whether a card error has handed it to the player.
int g_portWait = 0;
bool g_portLeaving = false;
bool g_portManual = false;

// The rows on screen, from the refresh: their file, number and title line.
struct Row
{
    int slot = -1;
    uint32_t number = 0u;
    uint32_t title = 0u;
    bool numberHidden = false;
    // The title's own list, while it holds a second line saying the row is empty.
    uint32_t titleTexts = 0u;
};
Row g_rows[kVisibleRows];
// The message box being shown names the Autosave, not a file.
bool g_messageIsAutosave = false;
uint32_t g_messageText = 0u;
// The empty Autosave's title line and message.
uint32_t g_emptyTexts = 0u;
uint32_t g_autosaveLabel = 0u;
// The Save list's first look: it starts on File 1, not the Autosave.
bool g_saveListNew = false;

// The PC saves' hooks all in place (install): without the one that maps the Autosave row to
// its own folder, the row's save would go to File 1's folder.
bool g_hooked = false;

bool enabled()
{
    return g_hooked && g_enabled.load(std::memory_order_relaxed);
}

void setReg(R5900Context *ctx, int reg, uint32_t value)
{
    ctx->r[reg] = _mm_set_epi64x(0, value);
}

uint32_t readU32(const uint8_t *rdram, uint32_t address)
{
    uint32_t value = 0u;
    address &= 0x1FFFFFFFu;
    if (address != 0u && address + sizeof(value) <= PS2_RAM_SIZE)
    {
        std::memcpy(&value, rdram + address, sizeof(value));
    }
    return value;
}

int folderOf(int slot)
{
    return slot == kAutosaveRow ? kAutosaveFolder : slot - 1;
}

// a0 the buffer, a1 the format, a2 the first value.
void folderSprintf(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (enabled())
    {
        const uint32_t format = getRegU32(ctx, 5);
        const int slot = static_cast<int>(getRegU32(ctx, 6));
        if (slot >= 0 && slot < kSlots && std::find(std::begin(kFolderFormats), std::end(kFolderFormats), format) !=
                                              std::end(kFolderFormats))
        {
            setReg(ctx, 6, static_cast<uint32_t>(folderOf(slot)));
        }
    }
    g_sprintf(rdram, ctx, runtime);
}

// a0 the buffer, a1 the slot.
void buildSaveDir(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const int slot = static_cast<int>(getRegU32(ctx, 5));
    if (enabled() && slot >= 0 && slot < kSlots)
    {
        setReg(ctx, 5, static_cast<uint32_t>(folderOf(slot)));
    }
    g_buildSaveDir(rdram, ctx, runtime);
}

// a1 the widget, a3 the value: for a file's row, its slot + 1. The first row is the
// Autosave, so a slot is its own file number.
void subItemValue(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (enabled())
    {
        const uint32_t from = getRegU32(ctx, 31);
        const bool list = from == kRowNumberReturn;
        if (list || std::find(std::begin(kOtherRowNumberReturns), std::end(kOtherRowNumberReturns), from) !=
                        std::end(kOtherRowNumberReturns))
        {
            const int slot = static_cast<int>(getRegU32(ctx, 7)) - 1;
            setReg(ctx, 7, static_cast<uint32_t>(slot));
            const uint32_t row = getRegU32(ctx, kRegRow);
            if (list && row < kVisibleRows)
            {
                g_rows[row].slot = slot;
                g_rows[row].number = getRegU32(ctx, 5);
                g_rows[row].title = getRegU32(ctx, kRegTitle);
            }
        }
    }
    g_subItemValue(rdram, ctx, runtime);
}

// a0 the save manager; v0 says whether its mode changed. Coming back here between
// steps, by the return address: a step can stop for the scheduler and go on later.
// A step that returns here without stopping comes back inside this call (the
// mode's step is reached by a jump through a register, which runs in place since
// patch 0056): its caller would take the save manager's entry for a stub's return
// and go on as if the steps were done, so the next round starts here instead. That
// cut the start-up check short and showed "No save data found" (2026-12-18).
void dispatch(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    for (;;)
    {
        if (!g_repeating)
        {
            if (!enabled())
            {
                g_dispatch(rdram, ctx, runtime);
                return;
            }
            g_repeating = true;
            g_stepsLeft = kRepeat;
            g_stepReturn = getRegU32(ctx, 31);
            g_stepObject = getRegU32(ctx, 4);
        }
        else if (getRegU32(ctx, 2) != 0u || --g_stepsLeft <= 0)
        {
            g_repeating = false;
            setReg(ctx, 31, g_stepReturn);
            ctx->pc = g_stepReturn;
            return;
        }
        else
        {
            setReg(ctx, 4, g_stepObject);
        }
        setReg(ctx, 31, kSaveModeDispatch);
        const uint64_t unwinds = runtime->eeScheduler().guestUnwindSerial();
        g_dispatch(rdram, ctx, runtime);
        // A step that stopped for the scheduler goes back to it, as before.
        if (ctx->pc != kSaveModeDispatch || runtime->isStopRequested() ||
            runtime->eeScheduler().guestUnwoundSince(unwinds))
        {
            return;
        }
    }
}

// a0 the message, -1 for none.
void show(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const int32_t id = static_cast<int32_t>(getRegU32(ctx, 4));
    if (enabled() && (id == kMsgChecking || id == kMsgCheckingCards || id == kMsgLoadThis || id == kMsgLoaded ||
                      id == kMsgSaving || id == kMsgLoading || id == kMsgFormatting ||
                      (id == kMsgChooseSlot && !g_portManual)))
    {
        ctx->r[4] = _mm_set_epi64x(0, -1);
    }
    g_messageIsAutosave = false;
    if (enabled() && getRegU32(ctx, 31) == kSlotInfoReturn)
    {
        // Its second value, the file's number.
        const uint32_t values = (getRegU32(ctx, 6) & 0x1FFFFFFFu) + 4u;
        int32_t number = 0;
        std::memcpy(&number, rdram + values, sizeof(number));
        --number;
        std::memcpy(rdram + values, &number, sizeof(number));
        g_messageIsAutosave = number == kAutosaveRow;
    }
    g_show(rdram, ctx, runtime);
}

// v0 the message's string: where it says which file, it says the Autosave.
void autosaveWording(uint8_t *rdram, R5900Context *ctx, PS2Runtime *, uint32_t)
{
    const uint32_t found = getRegU32(ctx, 2) & 0x1FFFFFFFu;
    if (found == 0u || found >= PS2_RAM_SIZE || g_messageText == 0u)
    {
        return;
    }
    const std::string text(reinterpret_cast<const char *>(rdram + found));
    std::string worded = text;
    for (const auto &[from, to] : {std::pair<const char *, const char *>{"in file <ID2>", "in the Autosave"},
                                   std::pair<const char *, const char *>{"file <ID2>", "the Autosave"},
                                   std::pair<const char *, const char *>{"File <ID2>", "Autosave"}})
    {
        const size_t at = worded.find(from);
        if (at != std::string::npos)
        {
            worded.replace(at, std::strlen(from), to);
            break;
        }
    }
    if (worded != text && worded.size() < kMessageTextBytes)
    {
        std::memcpy(rdram + (g_messageText & 0x1FFFFFFFu), worded.c_str(), worded.size() + 1u);
        setReg(ctx, 2, g_messageText);
    }
}

// a0 the message; returns the string.
void lookup(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (enabled())
    {
        const int32_t id = static_cast<int32_t>(getRegU32(ctx, 4));
        for (size_t index = 0u; index < std::size(kMessages); ++index)
        {
            if (kMessages[index].id == id && g_strings[index] != 0u)
            {
                setReg(ctx, 2, g_strings[index]);
                ctx->pc = getRegU32(ctx, 31);
                return;
            }
        }
    }
    if (enabled() && g_messageIsAutosave)
    {
        rg::hooks::callThen(g_lookup, rdram, ctx, runtime, &autosaveWording, 0u);
        return;
    }
    g_lookup(rdram, ctx, runtime);
}

// The progress bar's window: nothing to watch.
void titleProgress(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (enabled())
    {
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    g_titleProgress(rdram, ctx, runtime);
}

void normalProgress(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (enabled())
    {
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    g_normalProgress(rdram, ctx, runtime);
}

[[maybe_unused]] uint32_t findWidget(const uint8_t *rdram, uint32_t layout, uint32_t id)
{
    uint32_t node = readU32(rdram, layout);
    for (int guard = 0; node != 0u && guard < 4096; ++guard)
    {
        const uint32_t widget = readU32(rdram, node);
        if (widget == 0u)
        {
            return 0u;
        }
        uint16_t widgetId = 0u;
        std::memcpy(&widgetId, rdram + (widget & 0x1FFFFFFFu), sizeof(widgetId));
        if (widgetId == id)
        {
            return widget;
        }
        node = readU32(rdram, node + 8u);
    }
    return 0u;
}

// Only ever the one card: the tabs are hidden, and the slot still set. Each screen
// has a small function naming its two widgets and jumping to SavePortSelectDraw, a
// jump that doesn't pass through the function table.
void setHidden(uint8_t *rdram, uint32_t id, bool hidden)
{
    const uint32_t layout = readU32(rdram, kSaveLayout);
    uint32_t node = readU32(rdram, layout);
    for (int guard = 0; node != 0u && guard < 4096; ++guard)
    {
        const uint32_t widget = readU32(rdram, node) & 0x1FFFFFFFu;
        uint16_t widgetId = 0u, parent = 0u;
        std::memcpy(&widgetId, rdram + widget, sizeof(widgetId));
        std::memcpy(&parent, rdram + widget + 2u, sizeof(parent));
        if (widgetId == id || parent == id)
        {
            uint16_t flags = 0u;
            std::memcpy(&flags, rdram + widget + kWidgetFlags, sizeof(flags));
            flags = hidden ? (flags | 1u) : (flags & ~1u);
            std::memcpy(rdram + widget + kWidgetFlags, &flags, sizeof(flags));
        }
        node = readU32(rdram, node + 8u);
    }
}

// The Autosave's row says so, where the others say FILE and their number: its title
// line, moved left, with its chapter when there's a save in it.
void labelRow(uint8_t *rdram, int index, bool load)
{
    Row &row = g_rows[index];
    if (row.slot != kAutosaveRow)
    {
        if (row.numberHidden)
        {
            setHidden(rdram, row.number, false);
            row.numberHidden = false;
        }
        return;
    }
    setHidden(rdram, row.number, true);
    row.numberHidden = true;
    const uint32_t manager = readU32(rdram, kSaveManager) & 0x1FFFFFFFu;
    const uint32_t texts = readU32(rdram, kRowText) & 0x1FFFFFFFu;
    const uint32_t title = row.title & 0x1FFFFFFFu;
    if (manager == 0u || texts == 0u || title == 0u)
    {
        return;
    }
    const bool saved = rdram[manager + kSlotEntries + kAutosaveRow * 2u] == 1u &&
                       rdram[manager + kSlotEntries + kAutosaveRow * 2u + 1u] == 0u;
    uint16_t flags = 0u;
    std::memcpy(&flags, rdram + title + kWidgetFlags, sizeof(flags));
    flags &= ~1u;
    std::memcpy(rdram + title + kWidgetFlags, &flags, sizeof(flags));
    const uint32_t entry = readU32(rdram, title + 0x28u) & 0x1FFFFFFFu;
    if (entry == 0u || g_emptyTexts == 0u || g_autosaveLabel == 0u)
    {
        return;
    }
    // "Autosave" where the others have FILE and their number, the chapter where theirs
    // is, after the bar; empty, its message under it as the game's empty rows have.
    const uint32_t list = g_emptyTexts & 0x1FFFFFFFu;
    std::memcpy(rdram + list, rdram + entry, kTextEntryBytes);
    std::memcpy(rdram + list, &kAutosaveTitleX, sizeof(kAutosaveTitleX));
    std::memcpy(rdram + list + 2u, &kAutosaveTitleY, sizeof(kAutosaveTitleY));
    std::memcpy(rdram + list + 4u, &g_autosaveLabel, sizeof(g_autosaveLabel));
    std::memcpy(rdram + list + 0xCu, &kTitleColour, sizeof(kTitleColour));
    uint32_t next = list + kTextEntryBytes;
    if (saved)
    {
        std::memcpy(rdram + next, rdram + entry, kTextEntryBytes);
        next += kTextEntryBytes;
    }
    else if (load)
    {
        std::memcpy(rdram + next, rdram + entry, kTextEntryBytes);
        const int16_t x = kEmptyTextX, y = kEmptyTextY;
        const uint32_t message = readU32(rdram, kRowText) + static_cast<uint32_t>(index) * kRowTextBytes + kSecondLineText;
        std::memcpy(rdram + next, &x, sizeof(x));
        std::memcpy(rdram + next + 2u, &y, sizeof(y));
        std::memcpy(rdram + next + 4u, &message, sizeof(message));
        std::snprintf(reinterpret_cast<char *>(rdram + (message & 0x1FFFFFFFu)), kRowTextBytes / 2u, "%s", kAutosaveEmpty);
        next += kTextEntryBytes;
    }
    const int16_t end = -1;
    std::memcpy(rdram + next, &end, sizeof(end));
    row.titleTexts = entry;
    std::memcpy(rdram + title + 0x28u, &g_emptyTexts, sizeof(g_emptyTexts));
}
// The title lines back in their own lists, for the game to write in.
void beforeRefresh(uint8_t *rdram)
{
    for (Row &row : g_rows)
    {
        if (row.titleTexts != 0u && (readU32(rdram, row.title + 0x28u) & 0x1FFFFFFFu) == (g_emptyTexts & 0x1FFFFFFFu))
        {
            std::memcpy(rdram + (row.title & 0x1FFFFFFFu) + 0x28u, &row.titleTexts, sizeof(row.titleTexts));
        }
        row.titleTexts = 0u;
    }
}

void afterRefresh(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t load)
{
    if (enabled())
    {
        for (int index = 0; index < kVisibleRows; ++index)
        {
            labelRow(rdram, index, load != 0u);
        }
    }
}

void titleRefresh(uint8_t *r, R5900Context *c, PS2Runtime *p) { beforeRefresh(r); rg::hooks::callThen(g_titleRefresh, r, c, p, &afterRefresh, 1u); }
void normalRefresh(uint8_t *r, R5900Context *c, PS2Runtime *p) { beforeRefresh(r); rg::hooks::callThen(g_normalRefresh, r, c, p, &afterRefresh, 0u); }

// Saving to an empty file has nothing to ask: on to making it, as Yes does.
void normalNewFileTick(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (enabled())
    {
        int16_t step = 0;
        std::memcpy(&step, rdram + kNewFileStep, sizeof(step));
        if (step == 0)
        {
            std::memcpy(rdram + kNewFileStep, &kNewFileMade, sizeof(kNewFileMade));
        }
    }
    g_normalNewFileTick(rdram, ctx, runtime);
}

// a0 the list.
void normalListEnter(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (enabled() && g_saveListNew)
    {
        g_saveListNew = false;
        const uint32_t list = getRegU32(ctx, 4) & 0x1FFFFFFFu;
        int16_t cursor = 0, top = 0;
        std::memcpy(&cursor, rdram + list + kListCursor, sizeof(cursor));
        std::memcpy(&top, rdram + list + kListTop, sizeof(top));
        if (cursor + top == kAutosaveRow)
        {
            const int16_t first = 1;
            std::memcpy(rdram + list + kListCursor, &first, sizeof(first));
        }
    }
    g_normalListEnter(rdram, ctx, runtime);
}

// a0 the list. The Autosave is the transporters' own: the next one stepped on would write
// over a save the player put there, so the Save list refuses it as it does a file it can't
// use (the sound, and 0).
void normalListConfirm(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t list = getRegU32(ctx, 4) & 0x1FFFFFFFu;
    if (enabled() && list != 0u && list + kListTop + 2u <= PS2_RAM_SIZE)
    {
        int16_t cursor = 0, top = 0;
        std::memcpy(&cursor, rdram + list + kListCursor, sizeof(cursor));
        std::memcpy(&top, rdram + list + kListTop, sizeof(top));
        if (cursor + top == kAutosaveRow)
        {
            rg::callGame(rdram, ctx, runtime, kPlayMenuSe, {kRefusedSe});
            std::fprintf(stderr, "[rg] saving: the Autosave row is the transporters' own\n");
            setReg(ctx, 2, 0u);
            ctx->pc = getRegU32(ctx, 31);
            return;
        }
    }
    g_normalListConfirm(rdram, ctx, runtime);
}

// a0 the mode. The folder is told now: the slot can't change while the mode runs.
void saveMgrSetMode(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t manager = readU32(rdram, kSaveManager) & 0x1FFFFFFFu;
    int16_t slot = -1;
    if (manager != 0u && manager + kManagerSlot + sizeof(slot) <= PS2_RAM_SIZE)
        std::memcpy(&slot, rdram + manager + kManagerSlot, sizeof(slot));
    const bool known = slot >= 0 && slot < kSlots;
    g_saveWatch.modeSet(known ? static_cast<int>(getRegU32(ctx, 4)) : -1, enabled() ? folderOf(slot) : slot);
    g_setMode(rdram, ctx, runtime);
}

void saveResult(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_saveResult(rdram, ctx, runtime);
    int folder = -1;
    switch (g_saveWatch.result(static_cast<int>(getRegU32(ctx, 2)), folder))
    {
    case savemarks::logic::Event::Saved:
        rg::squareminimap::gameSaved(folder);
        break;
    case savemarks::logic::Event::Loaded:
        rg::squareminimap::gameLoaded(folder);
        break;
    case savemarks::logic::Event::None:
        break;
    }
}

void hideTabs(uint8_t *rdram, R5900Context *ctx, uint32_t tabs, uint32_t frame)
{
    const uint32_t layout = readU32(rdram, kSaveLayout);
    uint32_t node = readU32(rdram, layout);
    for (int guard = 0; node != 0u && guard < 4096; ++guard)
    {
        const uint32_t widget = readU32(rdram, node) & 0x1FFFFFFFu;
        uint16_t id = 0u, parent = 0u;
        std::memcpy(&id, rdram + widget, sizeof(id));
        std::memcpy(&parent, rdram + widget + 2u, sizeof(parent));
        if (id == tabs || id == frame || parent == tabs)
        {
            uint16_t flags = 0u;
            std::memcpy(&flags, rdram + widget + kWidgetFlags, sizeof(flags));
            flags |= 1u;
            std::memcpy(rdram + widget + kWidgetFlags, &flags, sizeof(flags));
        }
        node = readU32(rdram, node + 8u);
    }
    ctx->pc = kSaveSetPort;
}

void titlePortDraw(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (enabled())
    {
        hideTabs(rdram, ctx, 0x19u, 0x18u);
        return;
    }
    g_titlePortDraw(rdram, ctx, runtime);
}

void normalPortDraw(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (enabled())
    {
        hideTabs(rdram, ctx, 0x759Eu, 0x755Au);
        return;
    }
    g_normalPortDraw(rdram, ctx, runtime);
}

void titleEnterState(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_hurry.store(false, std::memory_order_relaxed);
    g_titleEnterState(rdram, ctx, runtime);
}

void titleListEnter(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_hurry.store(false, std::memory_order_relaxed);
    g_titleListEnter(rdram, ctx, runtime);
}

void loadConfirm(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t step = readU32(rdram, kTitleLoadStep);
    if (enabled() && step == 4u)
    {
        g_hurry.store(true, std::memory_order_relaxed);
    }
    if (enabled() && (step == 1u || step == 4u))
    {
        const uint32_t buttons = readU32(rdram, kPad + kPadButtons) | kCross;
        const uint32_t previous = readU32(rdram, kPad + kPadPrevious) & ~kCross;
        std::memcpy(rdram + kPad + kPadButtons, &buttons, sizeof(buttons));
        std::memcpy(rdram + kPad + kPadPrevious, &previous, sizeof(previous));
    }
    g_loadConfirm(rdram, ctx, runtime);
}

void portEnter(PS2Runtime::RecompiledFunction original, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_portWait = enabled() && !g_portManual ? kPortWait : 0;
    original(rdram, ctx, runtime);
}

// a0 the slot list's entry. The answer takes the tick's place: same arguments, and it
// returns to the tick's caller.
void portTick(const PortScreen &screen, PS2Runtime::RecompiledFunction original, uint8_t *rdram, R5900Context *ctx,
              PS2Runtime *runtime)
{
    if (g_portWait > 0 && --g_portWait == 0)
    {
        const bool leaving = g_portLeaving;
        g_portLeaving = false;
        const int16_t slotOne = 0;
        const uint32_t row = (getRegU32(ctx, 4) + 0x12u) & 0x1FFFFFFFu;
        if (!leaving && row + sizeof(slotOne) <= PS2_RAM_SIZE)
        {
            std::memcpy(rdram + row, &slotOne, sizeof(slotOne));
        }
        ctx->pc = leaving ? screen.cancel : screen.confirm;
        return;
    }
    original(rdram, ctx, runtime);
}

void listCancel(PS2Runtime::RecompiledFunction original, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_portLeaving = enabled() && !g_portManual;
    original(rdram, ctx, runtime);
}

void portError(PS2Runtime::RecompiledFunction original, uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_portManual = true;
    g_portWait = 0;
    original(rdram, ctx, runtime);
}

// One copy of each for the two screens: a hook has no room to say which it is.
void hideTitleTabs(uint8_t *r, R5900Context *c, PS2Runtime *, uint32_t)
{
    if (enabled())
    {
        const uint32_t pc = c->pc;
        hideTabs(r, c, 0x19u, 0x18u);
        c->pc = pc;
    }
}

void hideNormalTabs(uint8_t *r, R5900Context *c, PS2Runtime *, uint32_t)
{
    if (enabled())
    {
        const uint32_t pc = c->pc;
        hideTabs(r, c, 0x759Eu, 0x755Au);
        c->pc = pc;
    }
}

void titleOpen(uint8_t *r, R5900Context *c, PS2Runtime *p)
{
    g_hurry.store(true, std::memory_order_relaxed);
    g_portManual = false;
    g_portLeaving = false;
    g_portWait = 0;
    rg::hooks::callThen(g_title.open, r, c, p, &hideTitleTabs, 0u);
}
void titleEnter(uint8_t *r, R5900Context *c, PS2Runtime *p) { portEnter(g_title.enter, r, c, p); }
void titleTick(uint8_t *r, R5900Context *c, PS2Runtime *p) { portTick(kTitle, g_title.tick, r, c, p); }
void titleListCancel(uint8_t *r, R5900Context *c, PS2Runtime *p) { listCancel(g_title.listCancel, r, c, p); }
void titleError(uint8_t *r, R5900Context *c, PS2Runtime *p)
{
    g_hurry.store(false, std::memory_order_relaxed);
    portError(g_title.error, r, c, p);
}
void normalOpen(uint8_t *r, R5900Context *c, PS2Runtime *p)
{
    g_saveListNew = true;
    g_portManual = false;
    g_portLeaving = false;
    g_portWait = 0;
    rg::hooks::callThen(g_normal.open, r, c, p, &hideNormalTabs, 0u);
}
void normalEnter(uint8_t *r, R5900Context *c, PS2Runtime *p) { portEnter(g_normal.enter, r, c, p); }
void normalTick(uint8_t *r, R5900Context *c, PS2Runtime *p) { portTick(kNormal, g_normal.tick, r, c, p); }
void normalListCancel(uint8_t *r, R5900Context *c, PS2Runtime *p) { listCancel(g_normal.listCancel, r, c, p); }
void normalError(uint8_t *r, R5900Context *c, PS2Runtime *p) { portError(g_normal.error, r, c, p); }

} // namespace

void install(PS2Runtime &runtime)
{
    uint8_t *const rdram = runtime.memory().getRDRAM();
    for (size_t index = 0u; index < std::size(kMessages); ++index)
    {
        const size_t size = std::strlen(kMessages[index].text) + 1u;
        g_strings[index] = runtime.guestCalloc(1, static_cast<uint32_t>(size));
        if (g_strings[index] != 0u)
        {
            std::memcpy(rdram + (g_strings[index] & 0x1FFFFFFFu), kMessages[index].text, size);
        }
    }
    g_messageText = runtime.guestCalloc(1, kMessageTextBytes);
    g_emptyTexts = runtime.guestCalloc(3, kTextEntryBytes);
    g_autosaveLabel = runtime.guestCalloc(1, 16u);
    if (g_autosaveLabel != 0u)
    {
        std::memcpy(runtime.memory().getRDRAM() + (g_autosaveLabel & 0x1FFFFFFFu), kAutosaveName, std::strlen(kAutosaveName) + 1u);
    }
    if (const char *value = std::getenv("RG_PC_SAVES"))
    {
        setEnabled(*value != '0');
    }
    if (!rg::timing::hookFunction(runtime, kSaveMgrSetMode, &saveMgrSetMode, g_setMode) ||
        !rg::timing::hookFunction(runtime, kSaveResult, &saveResult, g_saveResult))
    {
        std::fprintf(stderr, "[rg] saves: the maps' marks can't follow their save\n");
    }
    if (!rg::timing::hookFunction(runtime, kSaveModeDispatch, &dispatch, g_dispatch) ||
        !rg::timing::hookFunction(runtime, kSaveMsgBoxShow, &show, g_show) ||
        !rg::timing::hookFunction(runtime, kSaveMenuMsgLookup, &lookup, g_lookup) ||
        !rg::timing::hookFunction(runtime, kSprintf, &folderSprintf, g_sprintf) ||
        !rg::timing::hookFunction(runtime, kBuildSaveDir, &buildSaveDir, g_buildSaveDir) ||
        !rg::timing::hookFunction(runtime, kSubItemValue, &subItemValue, g_subItemValue))
    {
        std::fprintf(stderr, "[rg] saving keeps the console's screens\n");
        return;
    }
    g_hooked = true;
    using rg::overlay::hookFunction;
    if (!hookFunction(kTitle.overlay, kTitleRefresh, &titleRefresh, g_titleRefresh) ||
        !hookFunction(kNormal.overlay, kNormalRefresh, &normalRefresh, g_normalRefresh) ||
        !hookFunction(kNormal.overlay, kNormalNewFileTick, &normalNewFileTick, g_normalNewFileTick) ||
        !hookFunction(kNormal.overlay, kNormalListConfirm, &normalListConfirm, g_normalListConfirm) ||
        !hookFunction(kNormal.overlay, kNormalListEnter, &normalListEnter, g_normalListEnter) ||
        !hookFunction(kTitle.overlay, kTitleLoadConfirm, &loadConfirm, g_loadConfirm) ||
        !hookFunction(kTitle.overlay, kTitlePortDraw, &titlePortDraw, g_titlePortDraw) ||
        !hookFunction(kTitle.overlay, kTitleProgress, &titleProgress, g_titleProgress) ||
        !hookFunction(kNormal.overlay, kNormalProgress, &normalProgress, g_normalProgress) ||
        !hookFunction(kNormal.overlay, kNormalPortDraw, &normalPortDraw, g_normalPortDraw) ||
        !hookFunction(kTitle.overlay, kTitleEnterState, &titleEnterState, g_titleEnterState) ||
        !hookFunction(kTitle.overlay, kTitleListEnter, &titleListEnter, g_titleListEnter) ||
        !hookFunction(kTitle.overlay, kTitle.open, &titleOpen, g_title.open) ||
        !hookFunction(kTitle.overlay, kTitle.enter, &titleEnter, g_title.enter) ||
        !hookFunction(kTitle.overlay, kTitle.tick, &titleTick, g_title.tick) ||
        !hookFunction(kTitle.overlay, kTitle.listCancel, &titleListCancel, g_title.listCancel) ||
        !hookFunction(kTitle.overlay, kTitle.error, &titleError, g_title.error) ||
        !hookFunction(kNormal.overlay, kNormal.open, &normalOpen, g_normal.open) ||
        !hookFunction(kNormal.overlay, kNormal.enter, &normalEnter, g_normal.enter) ||
        !hookFunction(kNormal.overlay, kNormal.tick, &normalTick, g_normal.tick) ||
        !hookFunction(kNormal.overlay, kNormal.listCancel, &normalListCancel, g_normal.listCancel) ||
        !hookFunction(kNormal.overlay, kNormal.error, &normalError, g_normal.error))
    {
        std::fprintf(stderr, "[rg] the memory card slot is still asked for\n");
    }
}

int autosaveSlot()
{
    return enabled() ? kAutosaveRow : kAutosaveFolder;
}

bool hurrying(uint32_t mode)
{
    if (!enabled() || !g_hurry.load(std::memory_order_relaxed))
    {
        return false;
    }
    if (mode == kModeField)
    {
        g_hurry.store(false, std::memory_order_relaxed);
        return false;
    }
    return true;
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::pcsaves
