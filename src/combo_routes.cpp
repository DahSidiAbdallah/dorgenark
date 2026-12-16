#include "combo_routes.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

#include "combo_routes_logic.h"
#include "ps2_runtime.h"
#include "scene_timing.h"

// More melee combos, from the moves each character already has.
//
// A character's actions are a text file, act.cfg in chara\pc\c00N_base1.chr
// (Shift-JIS): each attack (ACT_DEFINE_START "攻撃1".."攻撃5", the step-in strike
// "ステップ攻撃", the down attack "ダウン攻撃", ...) and, in its motions, the links
// to what may follow ("TIME_CNCT start, end, ..., \"next\""), tried in order. The
// step-in strike's input is the attack with the stick toward the locked enemy
// (INFO_CMND "ATTACK_1|LOCKON|MOVE_CHR_F"), the plain swing's the attack alone.
//
// ActCfgLoadText (0x23B1D0: a0 the text, a1 its size) parses it in one go when the
// character is built. With more combos on, the text is edited where it lies (its
// comment lines dropped, which leaves more room than the links take, the rest blanked):
// - the link into hit 3 of the string is preceded by the same link into the step-in
//   strike: after hit 2, attacking toward the target dashes in;
// - the step-in strike's link to hit 1 is preceded by one to hit 4: after the dash the
//   string carries on to its end;
// - the down attack's link to hit 1 is preceded by one to the step-in strike;
// - a heavy finisher: the down attack copied as a new action, started by the attack
//   with the stick away from the target (MOVE_CHR_B), in place of the string's hit 5;
// - a launcher: the string's last hit allows a jump from 35% of its swing, into the
//   jump attacks.
// - the step-in strike may go straight into the heavy finisher;
// - a shot (gun, satellite, disc, stars) or a kick links into the step-in strike;
// - shorter recovery after each blow (quickerRecovery).
// The leader's swings also wind up and recover faster (attackPace, for the character's clock
// in field_pace.cpp), the blow itself at the game's own speed so it keeps its weight.
// Simon (c003) has no sword string and is left as he is. Ability-sword sets map these
// names through their own tables (ABLT_NAME), so they follow too.
namespace rg::comboroutes
{
namespace
{

using logic::kAttack;

constexpr uint32_t kActCfgLoadText = 0x0023B1D0u;

PS2Runtime::RecompiledFunction g_load = nullptr;
std::atomic<bool> g_enabled{true};

// When each motion's first blow begins, the soonest of the party's: its wind-up's end.
// Game thread only.
std::map<std::string, float> g_windUp;

// chara\common.cfg's jump ignores movement across the ground for the first tenth of its
// motion (TIME_ATTR 0.000, 0.100, "LAND|IGNORE_XZ"), so a running jump sticks to the spot
// for 3 frames. That part of the line is blanked; the landing's own one, later, stays.
void jumpKeepsMoving(char *text, uint32_t size)
{
    static const std::string kJump = "\"#\x83\x57\x83\x83\x83\x93\x83\x76\""; // "#ジャンプ"
    static const std::string kFrozen = "\"LAND|IGNORE_XZ\"";
    char *const end = text + size;
    char *const jump = std::search(text, end, kJump.begin(), kJump.end());
    if (jump == end)
        return;
    char *const line = std::search(jump, std::min(end, jump + 700), kFrozen.begin(), kFrozen.end());
    if (line == std::min(end, jump + 700))
        return;
    std::memcpy(line, "\"LAND\";          ", kFrozen.size() + 1u); // the line's own ; too
    std::fprintf(stderr, "[combos] a running jump keeps moving\n");
}

void load(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t text = getRegU32(ctx, 4) & 0x1FFFFFFFu;
    const uint32_t size = getRegU32(ctx, 5);
    if (text != 0u && size > 0u && text + size <= PS2_RAM_SIZE && std::getenv("RG_FEEL_ORIGINAL") == nullptr)
    {
        jumpKeepsMoving(reinterpret_cast<char *>(rdram + text), size);
    }
    if (g_enabled.load(std::memory_order_relaxed) && text != 0u && size > 0u && text + size <= PS2_RAM_SIZE)
    {
        int added = 0;
        const std::string edited =
            logic::transform(std::string(reinterpret_cast<const char *>(rdram + text), size), added, g_windUp);
        // In place, the rest blanked: the game's own buffer, read once here.
        if (added > 0 && edited.size() <= size)
        {
            std::memcpy(rdram + text, edited.data(), edited.size());
            std::memset(rdram + text + edited.size(), ' ', size - edited.size());
            std::fprintf(stderr, "[combos] %d links added\n", added);
        }
    }
    g_load(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (const char *value = std::getenv("RG_MORE_COMBOS"))
        g_enabled.store(*value != '0', std::memory_order_relaxed);
    if (!rg::timing::hookFunction(runtime, kActCfgLoadText, &load, g_load))
    {
        std::fprintf(stderr, "[rg] more combos: not installed\n");
    }
}

bool enabled()
{
    return g_enabled.load(std::memory_order_relaxed);
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

float attackPace(const char *motion, float at)
{
    if (!g_enabled.load(std::memory_order_relaxed) || std::strstr(motion, kAttack.c_str()) == nullptr)
        return 1.0f;
    const auto known = g_windUp.find(motion);
    const float begins = known == g_windUp.end() ? 0.18f : known->second;
    return at < begins - 0.04f ? 1.35f : at > std::max(0.45f, begins + 0.25f) ? 1.2f : 1.0f;
}

} // namespace rg::comboroutes
