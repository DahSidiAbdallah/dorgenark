#include "quarry_line.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#include <smmintrin.h>

#include "ps2_runtime.h"
#include "return_hook.h"

namespace rg::quarryline
{
namespace
{

constexpr uint32_t kTextBytes = 64u;
constexpr uint32_t kFontMeasureString = 0x0026DAF0u;
constexpr uint32_t kSysTextStyle = 0x004E7BA0u;
constexpr uint32_t kDrawListAddTexLoad = 0x001418C0u;
constexpr uint32_t kTextStyleInitPreset = 0x0026C540u;
constexpr uint32_t kTextStyleSetRgba = 0x0026F280u;
constexpr uint32_t kFontDrawText = 0x0026CDC0u;
constexpr uint32_t kDrawContext = 0x004810A4u;
constexpr int32_t kFontTexture = 0x338;
constexpr int kShadow = 2;
constexpr int kScreenW = 512;
// The quarries' line, over the map: the strip there has nothing else.
constexpr int kQuarryTop = 18;
constexpr int kTextLeft = 116; // clear of the compass
PS2Runtime *g_runtime = nullptr;
uint32_t g_measure = 0u;
uint32_t g_prompt = 0u;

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

// A line in the game's letters and button marks as it
// writes over the field: its shadow, then it.
void drawLine(uint8_t *rdram, const R5900Context *ctx, const std::string &text, int y, int centre, int red, int green,
              int blue)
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

} // namespace

void draw(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, const std::string &bounties)
{
    g_runtime = runtime;
    if (!bounties.empty())
        drawLine(rdram, ctx, "Quarry: " + bounties, kQuarryTop, kScreenW / 2, 0x80, 0x68, 0x58);
}

void install(PS2Runtime &runtime)
{
    g_runtime = &runtime;
    g_measure = runtime.guestCalloc(1, 8u + kTextBytes);
    g_prompt = runtime.guestCalloc(1, kTextBytes);
}

} // namespace rg::quarryline
