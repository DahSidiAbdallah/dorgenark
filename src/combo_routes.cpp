#include "combo_routes.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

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
// - each link into hit 3, 4 or 5 of the string is preceded by the same link into the
//   step-in strike: mid-string, attacking toward the target dashes in;
// - the step-in strike's link to hit 1 is preceded by one to hit 3: after the dash the
//   string carries on from its middle;
// - the down attack's link to hit 1 is preceded by one to the step-in strike.
// Simon (c003) has no sword string and is left as he is. Ability-sword sets map these
// names through their own tables (ABLT_NAME), so they follow too.
namespace rg::comboroutes
{
namespace
{

constexpr uint32_t kActCfgLoadText = 0x0023B1D0u;

// Shift-JIS.
const std::string kAttack = "\x8D\x55\x8C\x82";
const std::string kStep = "\x83\x58\x83\x65\x83\x62\x83\x76\x8D\x55\x8C\x82";
const std::string kDown = "\x83\x5F\x83\x45\x83\x93\x8D\x55\x8C\x82";

PS2Runtime::RecompiledFunction g_load = nullptr;
std::atomic<bool> g_enabled{true};

// The first quoted string after `key` on the line, or "".
std::string quotedAfter(const std::string &line, size_t from)
{
    const size_t open = line.find('"', from);
    if (open == std::string::npos)
        return {};
    const size_t close = line.find('"', open + 1);
    return close == std::string::npos ? std::string{} : line.substr(open + 1, close - open - 1);
}

std::string lastQuoted(const std::string &line)
{
    const size_t close = line.rfind('"');
    if (close == std::string::npos || close == 0u)
        return {};
    const size_t open = line.rfind('"', close - 1);
    return open == std::string::npos ? std::string{} : line.substr(open + 1, close - open - 1);
}

std::string transform(const std::string &text, int &added)
{
    std::set<std::string> actions;
    for (size_t at = text.find("ACT_DEFINE_START"); at != std::string::npos;
         at = text.find("ACT_DEFINE_START", at + 1))
    {
        const size_t end = text.find('\n', at);
        actions.insert(quotedAfter(text.substr(at, end == std::string::npos ? std::string::npos : end - at), 0));
    }
    const bool hasStep = actions.count(kStep) != 0u;
    const bool hasThird = actions.count(kAttack + "3") != 0u;
    std::string out;
    out.reserve(text.size() + 4096u);
    std::string act;
    added = 0;
    size_t start = 0;
    while (start < text.size())
    {
        size_t end = text.find('\n', start);
        end = end == std::string::npos ? text.size() : end + 1;
        const std::string line = text.substr(start, end - start);
        start = end;
        // Comment lines go: the edited text then fits where the original was.
        const size_t first = line.find_first_not_of(" \t\r\n");
        if (first == std::string::npos || line.compare(first, 2, "//") == 0)
            continue;
        if (const size_t at = line.find("ACT_DEFINE_START"); at != std::string::npos)
            act = quotedAfter(line, at);
        const size_t cnct = line.find("TIME_CNCT");
        const size_t comment = line.find("//");
        if (cnct != std::string::npos && (comment == std::string::npos || comment > cnct))
        {
            const std::string target = lastQuoted(line);
            std::string next;
            if (hasStep && (target == kAttack + "3" || target == kAttack + "4" || target == kAttack + "5"))
                next = kStep;
            else if (act == kStep && hasThird && target == kAttack + "1")
                next = kAttack + "3";
            else if (act == kDown && hasStep && target == kAttack + "1")
                next = kStep;
            if (!next.empty())
            {
                std::string copy = line;
                const std::string quoted = "\"" + target + "\"";
                copy.replace(copy.rfind(quoted), quoted.size(), "\"" + next + "\"");
                out += copy;
                ++added;
            }
        }
        out += line;
    }
    return out;
}

void load(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t text = getRegU32(ctx, 4) & 0x1FFFFFFFu;
    const uint32_t size = getRegU32(ctx, 5);
    if (g_enabled.load(std::memory_order_relaxed) && text != 0u && size > 0u && text + size <= PS2_RAM_SIZE)
    {
        int added = 0;
        const std::string edited =
            transform(std::string(reinterpret_cast<const char *>(rdram + text), size), added);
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
    if (!rg::timing::hookFunction(runtime, kActCfgLoadText, &load, g_load))
    {
        std::fprintf(stderr, "[rg] more combos: not installed\n");
    }
}

void setEnabled(bool on)
{
    g_enabled.store(on, std::memory_order_relaxed);
}

} // namespace rg::comboroutes
