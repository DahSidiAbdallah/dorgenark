#pragma once

#include <cstdint>
#include <cstring>
#include <initializer_list>

#include <smmintrin.h>

#include "ps2_runtime.h"
#include "runtime/ee_scheduler.h"

namespace rg
{

// Free guest memory for a callGame callee's outputs (0x200 bytes), between the hook's frame
// and the callee's, valid until the hook returns.
inline uint32_t callScratch(const R5900Context *ctx)
{
    return ((getRegU32(ctx, 29) - 0x400u) & ~0xFu) + 0x100u;
}

// While it lives the guest's clock stands: what we ask the game is no work of the PS2's. Counted,
// a hundred questions in one frame put the clock a second ahead, and the game then waited that
// second out with its sound stopped (opening Toady's page, Dah 2026-12-17); and past the next
// deadline every turn of a loop went back to the scheduler.
class ClockStands
{
public:
    explicit ClockStands(PS2Runtime *runtime)
        // The scheduler keeps its safe points' state as a private base: only a C-style cast
        // goes there.
        : m_state((EeSafePointState &)(runtime->eeScheduler())), m_call(m_state.m_chargeCall), m_backEdge(m_state.m_chargeBackEdge)
    {
        m_state.m_chargeCall = m_state.m_chargeBackEdge = 0u;
    }
    ~ClockStands()
    {
        m_state.m_chargeCall = m_call;
        m_state.m_chargeBackEdge = m_backEdge;
    }
    ClockStands(const ClockStands &) = delete;
    ClockStands &operator=(const ClockStands &) = delete;

private:
    EeSafePointState &m_state;
    uint64_t m_call, m_backEdge;
};

// Runs a game function to its end from a hook, on a copy of the hook's context, as the
// game's own run loop would: an indirect call (jalr) or a scheduler checkpoint inside it
// comes back here with the next pc set, and is resumed until the function returns to us
// (pc 0); each turn of a loop may be such a checkpoint (clearing the Factory takes over
// 100,000). Arguments go in a0..t3 (at most eight); `stackArguments` are the ones past those,
// written where the callee finds them (its caller's sp+0, +8, ...). The callee's frame is
// made 0x400 below the hook's sp. Returns v0.
inline uint32_t callGame(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t function,
                         std::initializer_list<uint32_t> arguments,
                         std::initializer_list<uint32_t> stackArguments = {})
{
    R5900Context local = *ctx;
    const auto set = [&local](int reg, uint32_t value) {
        local.r[reg] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(value)));
    };
    int reg = 4;
    for (const uint32_t argument : arguments)
    {
        set(reg++, argument);
    }
    const uint32_t sp = (getRegU32(ctx, 29) - 0x400u) & ~0xFu;
    uint32_t at = sp & 0x1FFFFFFFu;
    for (const uint32_t argument : stackArguments)
    {
        const uint64_t wide = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(argument)));
        std::memcpy(rdram + at, &wide, sizeof(wide));
        at += 8u;
    }
    set(29, sp);
    set(31, 0u);
    local.pc = function;
    const ClockStands still(runtime);
    for (int step = 0; step < 10000000 && local.pc != 0u; ++step)
    {
        if (!runtime->hasFunction(local.pc))
        {
            return 0u;
        }
        runtime->lookupFunction(local.pc)(rdram, &local, runtime);
    }
    return getRegU32(&local, 2);
}

} // namespace rg
