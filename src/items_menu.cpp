#include "items_menu.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "game_call.h"
#include "ps2_runtime.h"
#include "scene_timing.h"

namespace rg::itemsmenu
{
namespace
{

// The item description box's name line. MenuItemInfoPopupShow (0x2A33E0) has the item
// (its s2) write its name into the buffer at 0x4DB390 (its virtual +0x4C), then shows it
// with UiSetTextString(list, widget, text, 0), returning to 0x2A3590. There the name gains
// how many the bag and the storage hold: InvCountById(party, item, kind, 0), kind 0 the bag
// and 10 the bag then the storage.
constexpr uint32_t kSetTextString = 0x0028F510u;
constexpr uint32_t kNameShownReturn = 0x002A3590u;
constexpr uint32_t kNameBuffer = 0x004DB390u;
constexpr uint32_t kInvCountById = 0x003C78D0u;
constexpr uint32_t kGameData = 0x004B8B30u;
constexpr uint32_t kGameDataParty = 0x18u;
constexpr uint32_t kStackItem = 0x10u;
constexpr int32_t kKindBag = 0, kKindBagThenStorage = 10;
constexpr uint32_t kNameBytes = 96u;

PS2Runtime::RecompiledFunction g_setTextString = nullptr;
std::atomic<bool> g_enabled{true};

uint32_t readWord(const uint8_t *rdram, uint32_t address)
{
    uint32_t value = 0u;
    address &= 0x1FFFFFFFu;
    if (address != 0u && address + 4u <= PS2_RAM_SIZE)
    {
        std::memcpy(&value, rdram + address, sizeof(value));
    }
    return value;
}

void setTextString(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_enabled.load(std::memory_order_relaxed) && getRegU32(ctx, 31) == kNameShownReturn &&
        (getRegU32(ctx, 6) & 0x1FFFFFFFu) == kNameBuffer)
    {
        const uint32_t stack = getRegU32(ctx, 18);
        const uint32_t item = readWord(rdram, stack + kStackItem);
        const uint32_t party = readWord(rdram, kGameData + kGameDataParty);
        int16_t id = -1;
        if (item && party && (item & 0x1FFFFFFFu) + 2u <= PS2_RAM_SIZE)
        {
            std::memcpy(&id, rdram + (item & 0x1FFFFFFFu), sizeof(id));
        }
        if (id >= 0)
        {
            const auto count = [&](int32_t kind) {
                return static_cast<int32_t>(callGame(rdram, ctx, runtime, kInvCountById,
                                                     {party, static_cast<uint32_t>(id),
                                                      static_cast<uint32_t>(kind), 0u}));
            };
            const int32_t bag = count(kKindBag);
            const int32_t stored = count(kKindBagThenStorage) - bag;
            char *name = reinterpret_cast<char *>(rdram + kNameBuffer);
            const size_t length = strnlen(name, kNameBytes - 1u);
            if (bag > 0 || stored > 0)
            {
                std::snprintf(name + length, kNameBytes - length, "   Bag %d  Storage %d", bag,
                              stored > 0 ? stored : 0);
            }
        }
    }
    g_setTextString(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (const char *value = std::getenv("RG_ITEMS_MENU"))
    {
        g_enabled.store(*value != '0', std::memory_order_relaxed);
    }
    if (!rg::timing::hookFunction(runtime, kSetTextString, &setTextString, g_setTextString))
    {
        std::fprintf(stderr, "[rg] Items menu: a hook is missing, see above\n");
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::itemsmenu
