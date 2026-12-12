#include "game_options.h"

#include <atomic>
#include <cstring>

#include "ps2_runtime.h"
#include "return_hook.h"
#include "runtime/ps2_memory.h"
#include "settings_pages.h"

namespace rg::gameoptions
{
namespace
{

// GetGameData() is this address; its options are the ones MenuOptionLoadValue reads
// (0x350240) and the OptionsSet... functions write (0x3D5F60 on), each a halfword.
constexpr uint32_t kOptionsPointer = 0x004B8B30u + 0xCu;
// Puts them to use: the sound's output and the rest the game keeps elsewhere.
constexpr uint32_t kOptionsApply = 0x001FE350u;

struct Option
{
    const char *key;
    uint32_t at;
    uint16_t bit; // of a halfword they share, or 0 for one of its own
};
constexpr Option kOptions[] = {
    {"game_battle_camera", 0x1Au, 1u}, // set: Low
    {"game_auto_lock", 0x22u, 0u},
    {"game_sound_output", 0x12u, 0u}, // set: Mono
    {"game_cursor_memory", 0x26u, 0u},
    {"game_compass", 0x2Au, 0u},
    {"game_minimap", 0x28u, 0u},
    {"game_camera_y", 0x1Au, 2u}, // set: Reversed
    {"game_camera_x", 0x1Au, 4u},
    {"game_battle_messages", 0x2Cu, 0u},
    {"game_active_chat", 0x20u, 0u},
};
constexpr size_t kCount = sizeof(kOptions) / sizeof(kOptions[0]);

std::atomic<uint8_t *> g_rdram{nullptr};
// What was asked for, until the game's thread does it; -1 nothing.
std::atomic<int> g_asked[kCount] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1};

int find(const char *key)
{
    for (size_t at = 0; at < kCount; ++at)
    {
        if (std::strcmp(kOptions[at].key, key) == 0)
        {
            return static_cast<int>(at);
        }
    }
    return -1;
}

uint32_t optionsAt(const uint8_t *rdram)
{
    uint32_t address = 0u;
    std::memcpy(&address, rdram + kOptionsPointer, sizeof(address));
    address &= 0x1FFFFFFFu;
    return address != 0u && address + 0x40u <= PS2_RAM_SIZE ? address : 0u;
}

// Battle Camera's names are Low and High: its first is the one set.
bool namedFirstSet(const Option &option)
{
    return option.bit == 1u;
}

} // namespace

bool known(const char *key)
{
    return find(key) >= 0;
}

int value(const char *key)
{
    const int at = find(key);
    if (at < 0)
    {
        return 0;
    }
    if (const int asked = g_asked[at].load(std::memory_order_relaxed); asked >= 0)
    {
        return asked;
    }
    const uint8_t *rdram = g_rdram.load(std::memory_order_acquire);
    const uint32_t options = rdram ? optionsAt(rdram) : 0u;
    if (options == 0u)
    {
        return 0;
    }
    uint16_t held = 0u;
    std::memcpy(&held, rdram + options + kOptions[at].at, sizeof(held));
    const bool on = (kOptions[at].bit ? held & kOptions[at].bit : held) != 0u;
    return namedFirstSet(kOptions[at]) ? (on ? 0 : 1) : (on ? 1 : 0);
}

void set(const char *key, int value)
{
    if (const int at = find(key); at >= 0)
    {
        g_asked[at].store(value != 0 ? 1 : 0, std::memory_order_relaxed);
    }
}

void tick(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    g_rdram.store(rdram, std::memory_order_release);
    const uint32_t options = optionsAt(rdram);
    if (options == 0u)
    {
        return;
    }
    bool changed = false;
    for (size_t at = 0; at < kCount; ++at)
    {
        const int asked = g_asked[at].load(std::memory_order_relaxed);
        if (asked < 0)
        {
            continue;
        }
        const Option &option = kOptions[at];
        const bool on = namedFirstSet(option) ? asked == 0 : asked != 0;
        uint16_t held = 0u;
        std::memcpy(&held, rdram + options + option.at, sizeof(held));
        held = option.bit ? static_cast<uint16_t>(on ? held | option.bit : held & ~option.bit)
                          : static_cast<uint16_t>(on ? 1u : 0u);
        std::memcpy(rdram + options + option.at, &held, sizeof(held));
        int same = asked;
        g_asked[at].compare_exchange_strong(same, -1, std::memory_order_relaxed);
        changed = true;
    }
    if (!changed)
    {
        return;
    }
    if (const PS2Runtime::RecompiledFunction apply = runtime->lookupFunction(kOptionsApply))
    {
        R5900Context local = *ctx;
        rg::hooks::runToEnd(apply, kOptionsApply, rdram, local, runtime);
    }
    rg::settingspages::gameChanged();
}

} // namespace rg::gameoptions
