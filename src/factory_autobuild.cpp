#include "factory_autobuild.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <smmintrin.h>

#include "overlay/overlay_manager.h"
#include "ps2_runtime.h"
#include "scene_timing.h"
#include "settings_pages.h"

namespace rg::factoryautobuild
{
namespace
{

// FACTORY.BIN.
constexpr uint32_t kMenuStateMain = 0x004EB4D0u;
constexpr uint32_t kMenuOpen = 0x004EC5E0u;
constexpr uint32_t kProduceCheck = 0x004EB070u;
constexpr uint32_t kProduceRun = 0x00505E00u;
constexpr uint32_t kProduceConsume = 0x004F4F80u;
constexpr uint32_t kSlotClearAll = 0x005003B0u;
constexpr uint32_t kShowNotice = 0x004EA590u;
constexpr uint32_t kPlanCancel = 0x004FB5A0u;
// The main state's step (0 waiting for input, 8 a notice up).
constexpr uint32_t kMenuStep = 0x00484A94u;
constexpr uint8_t kStepNotice = 8u;
// A message number the game's tables do not use.
constexpr uint32_t kOurMessage = 0x7F00u;
// The main ELF's.
constexpr uint32_t kMsgTableLookup = 0x0028AA30u;
// Whether the bag has room for an item, as FactoryProduceCheck asks it: the bag,
// the item's id, how many, the item's +0x14 (its bag category, as far as can be
// told; the game passes it on, or 0 when negative), 0.
constexpr uint32_t kInvHasRoom = 0x003C6460u;
// Pad 1: this frame's buttons and the lock that makes the game read none.
constexpr uint32_t kPad = 0x004B2570u;
constexpr uint32_t kPadButtons = 0x4u;
constexpr uint32_t kPadLock = 0x24Cu;
constexpr uint32_t kButtonSquare = 0x80u;

// The plans screen's object: +0x70 the plan picked.
constexpr uint32_t kPlanScreen = 0x00484A48u;
constexpr uint32_t kChosenPlan = 0x70u;
// Its dialog: 8 "has been set as the current plan", from which closing asks about
// a layout template (3), which closing leaves.
constexpr uint32_t kPlanDialog = 0x7Cu;
constexpr uint8_t kDialogPlanSet = 8u;
constexpr uint8_t kDialogTemplate = 3u;
// A plan: what it makes, how many materials, and their rows (an item, how many,
// flags, the first flag whether the plan names it).
constexpr uint32_t kPlanProduct = 0x4u;
constexpr uint32_t kProductLimit = 0x14u;
constexpr uint32_t kRowCount = 0x8u;
constexpr uint32_t kRows = 0xCu;
constexpr uint32_t kRowStride = 0x10u;
constexpr uint32_t kRowNeeded = 0x4u;
constexpr uint32_t kRowFlags = 0x8u;
constexpr uint8_t kRowNamed = 0x1u;
constexpr int kMaxRows = 4;

// The Factory: what it is asked to do (FactoryGetRequestPtr), 0 for nothing, and
// how the last production ended, 1 for success.
constexpr uint32_t kFactory = 0x004830E8u;
constexpr uint32_t kRequest = 0x4u;
constexpr uint32_t kRequestResult = 0x8u;
constexpr uint32_t kResultSuccess = 1u;
// The plan it was asked to make, and its flags, the first set while it runs.
constexpr uint32_t kRequestPlan = 0x14u;
constexpr uint32_t kRunFlags = 0x2D0u;
// The production screen's list of what to consume (FactoryProduceConsumeMaterials):
// an item's id and how many, a word each.
constexpr uint32_t kProduceConsumeList = 0x80u;

// The bag, as InvCountById counts it with no options: the party's item pool,
// each used element (a stack) in the bag's range of places and not set aside.
constexpr uint32_t kGameData = 0x004B8B30u;
constexpr uint32_t kGameDataParty = 0x18u;
constexpr uint32_t kPartyPool = 0x168u;
constexpr uint32_t kPoolElements = 0x8u;
constexpr uint32_t kPoolStride = 0x10u;
constexpr uint32_t kPoolSize = 0x14u;
constexpr uint32_t kPoolUsed = 0x20u;
constexpr uint32_t kBagFirst = 0x00465A08u;
constexpr uint32_t kBagLast = 0x00465A10u;
constexpr uint32_t kStackPlace = 0x6u;
constexpr uint32_t kStackFlags = 0xAu;
constexpr uint8_t kStackAside = 0x2u;
constexpr uint32_t kStackItem = 0x10u;
constexpr uint32_t kStackCount = 0x14u;
// An item's name.
constexpr uint32_t kItemName = 0xCu;

PS2Runtime::RecompiledFunction g_menuStateMain = nullptr;
PS2Runtime::RecompiledFunction g_menuOpen = nullptr;
PS2Runtime::RecompiledFunction g_produceCheck = nullptr;
PS2Runtime::RecompiledFunction g_planCancel = nullptr;
PS2Runtime::RecompiledFunction g_produceRun = nullptr;
PS2Runtime::RecompiledFunction g_produceConsume = nullptr;
PS2Runtime::RecompiledFunction g_lookup = nullptr;
std::atomic<bool> g_enabled{true};

// The game thread's alone: the plan last seen, once a run how Square works, a
// notice the check left for the main state to show, and the pad a frame ago.
uint32_t g_lastPlan = 0u;
bool g_introduced = false;
bool g_noticeWaiting = false;
uint32_t g_lastButtons = 0u;
// The plan built, until its materials are consumed.
uint32_t g_builtPlan = 0u;

// Our notice, in guest memory: a line break is the game's own, as in its
// longer notices (FontMapAsciiChar).
constexpr uint32_t kTextBytes = 192u;
uint32_t g_text = 0u;
constexpr const char *kOnText = "Autobuild is On.\nPick a plan, then choose Run.\n(#) turns this off.";
constexpr const char *kOffText = "Autobuild is Off.\nBuild your factory by hand.\n(#) turns it back on.";

template <typename T>
bool read(const uint8_t *rdram, uint32_t address, T &out)
{
    address &= 0x1FFFFFFFu;
    if (address == 0u || address + sizeof(T) > PS2_RAM_SIZE)
    {
        return false;
    }
    std::memcpy(&out, rdram + address, sizeof(T));
    return true;
}

template <typename T>
void write(uint8_t *rdram, uint32_t address, const T &value)
{
    address &= 0x1FFFFFFFu;
    if (address != 0u && address + sizeof(T) <= PS2_RAM_SIZE)
    {
        std::memcpy(rdram + address, &value, sizeof(T));
    }
}

// How many of an item the bag holds.
int inBag(const uint8_t *rdram, int16_t item)
{
    uint32_t party = 0u, pool = 0u, elements = 0u, stride = 0u, size = 0u, used = 0u;
    int32_t first = 0, last = -1;
    if (!read(rdram, kGameData + kGameDataParty, party) || !read(rdram, party + kPartyPool, pool) ||
        !read(rdram, pool + kPoolElements, elements) || !read(rdram, pool + kPoolStride, stride) ||
        !read(rdram, pool + kPoolSize, size) || !read(rdram, pool + kPoolUsed, used) ||
        !read(rdram, kBagFirst, first) || !read(rdram, kBagLast, last))
    {
        return 0;
    }
    int total = 0;
    for (uint32_t index = 0u; index < size && index < 4096u; ++index)
    {
        uint32_t bits = 0u;
        if (!read(rdram, used + (index >> 5u) * 4u, bits) || !(bits & (1u << (index & 31u))))
        {
            continue;
        }
        const uint32_t stack = elements + stride * index;
        int16_t place = 0, count = 0, id = 0;
        uint8_t flags = 0u;
        uint32_t definition = 0u;
        if (!read(rdram, stack + kStackPlace, place) || place < first || place > last ||
            !read(rdram, stack + kStackFlags, flags) || (flags & kStackAside))
        {
            continue;
        }
        if (read(rdram, stack + kStackItem, definition) && read(rdram, stack + kStackCount, count) &&
            read(rdram, definition, id) && id == item)
        {
            total += count;
        }
    }
    return total;
}

void setArgument(R5900Context *ctx, int reg, uint32_t value)
{
    ctx->r[reg] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(value)));
}

void setText(uint8_t *rdram, const char *text)
{
    char buffer[kTextBytes] = {};
    std::snprintf(buffer, sizeof(buffer), "%s", text);
    std::memcpy(rdram + (g_text & 0x1FFFFFFFu), buffer, sizeof(buffer));
}

// The game's notice with our text, in this frame's place; returns to the state
// machine as the state would.
void showNotice(uint8_t *rdram, R5900Context *ctx)
{
    write(rdram, kMenuStep, kStepNotice);
    setArgument(ctx, 4, kOurMessage);
    ctx->pc = kShowNotice;
}

// An item's name, as the plans screen shows it.
void itemName(const uint8_t *rdram, uint32_t item, char *name, size_t size)
{
    uint32_t text = 0u;
    name[0] = '\0';
    if (read(rdram, item + kItemName, text) && (text & 0x1FFFFFFFu) != 0u && (text & 0x1FFFFFFFu) < PS2_RAM_SIZE - size)
    {
        std::snprintf(name, size, "%s", reinterpret_cast<const char *>(rdram + (text & 0x1FFFFFFFu)));
    }
}

// Whether the bag has the plan's materials; if not, says what is short.
bool hasMaterials(uint8_t *rdram, uint32_t plan)
{
    int16_t rowCount = 0;
    uint32_t rows = 0u;
    if (!read(rdram, plan + kRowCount, rowCount) || !read(rdram, plan + kRows, rows))
    {
        return false;
    }
    for (int index = 0; index < rowCount && index < kMaxRows; ++index)
    {
        const uint32_t row = rows + static_cast<uint32_t>(index) * kRowStride;
        uint32_t item = 0u;
        int16_t id = -1, needed = 0;
        uint8_t flags = 0u;
        if (!read(rdram, row, item) || !read(rdram, item, id) || !read(rdram, row + kRowNeeded, needed) ||
            !read(rdram, row + kRowFlags, flags))
        {
            return false;
        }
        const int have = inBag(rdram, id);
        if (have >= needed)
        {
            continue;
        }
        if (!(flags & kRowNamed))
        {
            setText(rdram, "You're missing a material this plan\ndoesn't name yet.");
            return false;
        }
        char name[28], text[kTextBytes];
        itemName(rdram, item, name, sizeof(name));
        std::snprintf(text, sizeof(text), "Not enough %s.\nThis plan needs %d, you have %d.", name, needed, have);
        setText(rdram, text);
        return false;
    }
    return true;
}

void menuStateMain(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    uint32_t factory = 0u, screen = 0u, plan = 0u;
    uint32_t buttons = 0u, locked = 1u;
    uint8_t step = 1u;
    read(rdram, kPad + kPadButtons, buttons);
    read(rdram, kPad + kPadLock, locked);
    const uint32_t pressed = buttons & ~g_lastButtons;
    g_lastButtons = buttons;
    if (read(rdram, kFactory, factory) && read(rdram, kPlanScreen, screen) &&
        read(rdram, screen + kChosenPlan, plan) && read(rdram, kMenuStep, step) && getRegU32(ctx, 5) == 0u)
    {
        const bool on = g_enabled.load(std::memory_order_relaxed);
        // The check has set the step; the notice goes up here.
        if (g_noticeWaiting && step == kStepNotice)
        {
            g_noticeWaiting = false;
            showNotice(rdram, ctx);
            return;
        }
        // Only with the menu waiting for input.
        if (step == 0u)
        {
            if (locked == 0u && (pressed & kButtonSquare))
            {
                setEnabled(!on);
                rg::settingspages::requestChange("factory_autobuild", !on);
                setText(rdram, !on ? kOnText : kOffText);
                g_introduced = true;
                showNotice(rdram, ctx);
                return;
            }
            if (!g_introduced)
            {
                g_introduced = true;
                setText(rdram, on ? kOnText : kOffText);
                showNotice(rdram, ctx);
                return;
            }
            if (plan != g_lastPlan)
            {
                g_lastPlan = plan;
                if (on && plan != 0u)
                {
                    if (hasMaterials(rdram, plan))
                    {
                        setText(rdram, "You have everything for this plan.\nChoose Run to build it.");
                    }
                    showNotice(rdram, ctx);
                    return;
                }
            }
        }
    }
    g_menuStateMain(rdram, ctx, runtime);
}

// Run on the main menu: the materials and room in the bag, not the machines. No
// plan is the game's to say.
void produceCheck(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    uint32_t screen = 0u, plan = 0u;
    if (!g_enabled.load(std::memory_order_relaxed) || !read(rdram, kPlanScreen, screen) ||
        !read(rdram, screen + kChosenPlan, plan) || plan == 0u)
    {
        g_produceCheck(rdram, ctx, runtime);
        return;
    }
    uint32_t product = 0u, inventory = 0u;
    int16_t id = 0;
    int8_t limit = 0;
    if (!hasMaterials(rdram, plan) || !read(rdram, plan + kPlanProduct, product) || !read(rdram, product, id) ||
        !read(rdram, product + kProductLimit, limit) || !read(rdram, kGameData + kGameDataParty, inventory))
    {
        g_noticeWaiting = true;
        setReturnS32(ctx, 0);
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    // The game's own question about room, whose answer is this check's: with
    // none the caller sets the notice's step, and the notice goes up from there.
    setText(rdram, "Your items list is full.\nPlease rearrange your\nitems and try again.");
    g_noticeWaiting = true;
    setArgument(ctx, 4, inventory);
    setArgument(ctx, 5, static_cast<uint32_t>(static_cast<int32_t>(id)));
    setArgument(ctx, 6, 1u);
    setArgument(ctx, 7, static_cast<uint32_t>(static_cast<int32_t>(limit < 0 ? 0 : limit)));
    setArgument(ctx, 8, 0u);
    ctx->pc = kInvHasRoom;
}

// With nothing to lay out, closing "has been set" does not ask about a template:
// it closes as answering No to that would. a0 the plans screen.
void planCancel(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    uint8_t dialog = 0u;
    const uint32_t screen = getRegU32(ctx, 4);
    if (g_enabled.load(std::memory_order_relaxed) && read(rdram, screen + kPlanDialog, dialog) &&
        dialog == kDialogPlanSet)
    {
        write(rdram, screen + kPlanDialog, kDialogTemplate);
    }
    g_planCancel(rdram, ctx, runtime);
}

// A production's step, each frame while the Factory is asked for one: it has
// succeeded at once, as its last step leaves it (FactoryProduceRun, 0x506874),
// the tables cleared by the same call, which returns to the Factory's step in
// this one's place. a0 the Factory.
void produceRun(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t factory = getRegU32(ctx, 4);
    uint32_t plan = 0u, flags = 0u;
    if (!g_enabled.load(std::memory_order_relaxed) || !read(rdram, factory + kRequestPlan, plan) || plan == 0u ||
        !read(rdram, factory + kRunFlags, flags))
    {
        g_produceRun(rdram, ctx, runtime);
        return;
    }
    g_noticeWaiting = false;
    g_builtPlan = plan;
    write(rdram, factory + kRequest, 0u);
    write(rdram, factory + kRequestResult, kResultSuccess);
    write(rdram, factory + kRunFlags, flags & ~1u);
    ctx->pc = kSlotClearAll;
}

// What to consume is the plan's, not what the tables held. a0 the production
// screen.
void produceConsume(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    uint32_t list = 0u, rows = 0u;
    int16_t rowCount = 0;
    if (g_builtPlan != 0u && read(rdram, getRegU32(ctx, 4) + kProduceConsumeList, list) &&
        read(rdram, g_builtPlan + kRowCount, rowCount) && read(rdram, g_builtPlan + kRows, rows))
    {
        for (int index = 0; index < kMaxRows; ++index)
        {
            const uint32_t row = rows + static_cast<uint32_t>(index) * kRowStride;
            uint32_t item = 0u;
            int16_t id = 0, needed = 0;
            const bool has = index < rowCount && read(rdram, row, item) && read(rdram, item, id) &&
                             read(rdram, row + kRowNeeded, needed);
            write(rdram, list + static_cast<uint32_t>(index) * 8u, has ? static_cast<int32_t>(id) : 0);
            write(rdram, list + static_cast<uint32_t>(index) * 8u + 4u, has ? static_cast<int32_t>(needed) : 0);
        }
    }
    g_builtPlan = 0u;
    g_produceConsume(rdram, ctx, runtime);
}

void menuOpen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_lastPlan = 0u;
    g_noticeWaiting = false;
    g_builtPlan = 0u;
    g_menuOpen(rdram, ctx, runtime);
}

// Our message number, from the notice.
void msgTableLookup(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (getRegU32(ctx, 5) == kOurMessage && g_text != 0u)
    {
        setReturnS32(ctx, static_cast<int32_t>(g_text));
        ctx->pc = getRegU32(ctx, 31);
        return;
    }
    g_lookup(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_text = runtime.guestCalloc(1, kTextBytes);
    if (const char *value = std::getenv("RG_FACTORY_AUTOBUILD"))
    {
        g_enabled.store(*value != '0', std::memory_order_relaxed);
    }
    if (g_text == 0u || !rg::timing::hookFunction(runtime, kMsgTableLookup, &msgTableLookup, g_lookup) ||
        !rg::overlay::hookFunction("factory", kMenuStateMain, &menuStateMain, g_menuStateMain) ||
        !rg::overlay::hookFunction("factory", kMenuOpen, &menuOpen, g_menuOpen) ||
        !rg::overlay::hookFunction("factory", kProduceCheck, &produceCheck, g_produceCheck) ||
        !rg::overlay::hookFunction("factory", kPlanCancel, &planCancel, g_planCancel) ||
        !rg::overlay::hookFunction("factory", kProduceRun, &produceRun, g_produceRun) ||
        !rg::overlay::hookFunction("factory", kProduceConsume, &produceConsume, g_produceConsume))
    {
        std::fprintf(stderr, "[rg] the Factory has no Autobuild\n");
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::factoryautobuild
