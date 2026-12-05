#include "combo_routes.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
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
// - the link into hit 3 of the string is preceded by the same link into the step-in
//   strike: after hit 2, attacking toward the target dashes in;
// - the step-in strike's link to hit 1 is preceded by one to hit 4: after the dash the
//   string carries on to its end;
// - the down attack's link to hit 1 is preceded by one to the step-in strike;
// - a heavy finisher: the down attack copied as a new action, started by the attack
//   with the stick away from the target (MOVE_CHR_B), in place of the string's hit 5;
// - a launcher: the string's last hit allows a jump from 35% of its swing, into the
//   jump attacks.
// - shorter recovery after each blow (quickerRecovery).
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
const std::string kHeavy = "\x8B\xAD\x8D\x55\x8C\x82"; // the heavy finisher
const std::string kGeneric = "\x94\xC4\x97\x70\x8D\x55\x8C\x82"; // the string's shared motions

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

// The lines of the action block named `name` (ACT_DEFINE_START to ACT_DEFINE_END), "" if none.
std::string actionBlock(const std::string &text, const std::string &name)
{
    for (size_t at = text.find("ACT_DEFINE_START"); at != std::string::npos;
         at = text.find("ACT_DEFINE_START", at + 1))
    {
        const size_t lineEnd = text.find('\n', at);
        if (quotedAfter(text.substr(at, lineEnd == std::string::npos ? std::string::npos : lineEnd - at), 0) != name)
            continue;
        const size_t blockEnd = text.find("ACT_DEFINE_END", at);
        if (blockEnd == std::string::npos)
            return {};
        const size_t after = text.find('\n', blockEnd);
        return text.substr(at, (after == std::string::npos ? text.size() : after + 1) - at);
    }
    return {};
}

// Shorter recovery: in an attack, the windows that open once the swing is over (moving
// and jumping, "TIME_PRMT 0.700, 1.000, ..., \"MOVE|JUMP\"", and the links that start
// over or fire the gun, "TIME_CNCT 0.700, 1.000, ...") open 0.15 of the motion sooner
// (never before 0.45), so the fighter is free sooner after each blow. Same width: the
// text keeps its size.
bool quickerRecovery(std::string &line)
{
    const size_t prmt = line.find("TIME_PRMT");
    const size_t cnct = line.find("TIME_CNCT");
    const size_t key = prmt != std::string::npos ? prmt : cnct;
    if (key == std::string::npos)
        return false;
    if (prmt != std::string::npos && line.find("MOVE") == std::string::npos)
        return false;
    const size_t number = line.find_first_of("0123456789", key + 9u);
    const size_t comma = number == std::string::npos ? std::string::npos : line.find(',', number);
    if (comma == std::string::npos || comma - number != 5u)
        return false;
    const float from = std::strtof(line.c_str() + number, nullptr);
    const size_t second = line.find_first_of("0123456789", comma);
    if (second == std::string::npos || std::strtof(line.c_str() + second, nullptr) < 0.99f || from < 0.6f)
        return false;
    char text[8];
    std::snprintf(text, sizeof(text), "%.3f", std::max(0.45f, from - 0.15f));
    line.replace(number, 5u, text, 5u);
    return true;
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
    const bool hasFourth = actions.count(kAttack + "4") != 0u;
    // The heavy finisher: a copy of the character's down attack under a name of its own,
    // started by the attack with the stick away from the target.
    const std::string downBlock = actionBlock(text, kDown);
    const bool hasHeavy = !downBlock.empty() && actions.count(kHeavy) == 0u;
    std::string out;
    out.reserve(text.size() + 8192u);
    std::string act, motion;
    added = 0;
    int stringLinks = 0;
    size_t start = 0;
    while (start < text.size())
    {
        size_t end = text.find('\n', start);
        end = end == std::string::npos ? text.size() : end + 1;
        std::string line = text.substr(start, end - start);
        start = end;
        // Comment lines go: the edited text then fits where the original was.
        const size_t first = line.find_first_not_of(" \t\r\n");
        if (first == std::string::npos || line.compare(first, 2, "//") == 0)
            continue;
        if (const size_t at = line.find("ACT_DEFINE_START"); at != std::string::npos)
            act = quotedAfter(line, at);
        if (const size_t at = line.find("MTN_DEFINE_START"); at != std::string::npos)
            motion = quotedAfter(line, at);
        if (act.find(kAttack) != std::string::npos && quickerRecovery(line))
            ++added;
        const auto copyWith = [&](const std::string &from, const std::string &to) {
            std::string copy = line;
            const std::string quoted = "\"" + from + "\"";
            copy.replace(copy.rfind(quoted), quoted.size(), "\"" + to + "\"");
            out += copy;
            ++added;
        };
        // The launcher: the string's last hit may jump from 35% of its swing.
        if (line.find("TIME_PRMT") != std::string::npos && lastQuoted(line) == "MOVE|JUMP" &&
            act.compare(0, kGeneric.size(), kGeneric) == 0 && motion.size() >= kAttack.size() + 1u &&
            motion.compare(motion.size() - kAttack.size() - 1u, std::string::npos, kAttack + "5") == 0)
        {
            const size_t number = line.find("TIME_PRMT") + 9u;
            const size_t comma = line.find(',', number);
            if (comma != std::string::npos)
            {
                std::string copy = "\t\tTIME_PRMT\t0.350" + line.substr(comma);
                const std::string quoted = "\"MOVE|JUMP\"";
                copy.replace(copy.rfind(quoted), quoted.size(), "\"JUMP\"");
                out += copy;
                ++added;
            }
        }
        const size_t cnct = line.find("TIME_CNCT");
        const size_t comment = line.find("//");
        if (cnct != std::string::npos && (comment == std::string::npos || comment > cnct))
        {
            const std::string target = lastQuoted(line);
            // Once a string each, so that holding the stick toward the enemy (or away)
            // while attacking, as players do, still runs the string to its end: the
            // dash-in in place of hit 3, carrying on into hit 4; the heavy finisher in
            // place of hit 5.
            if (target == kAttack + "3" && hasStep)
            {
                copyWith(target, kStep);
                ++stringLinks;
            }
            else if (target == kAttack + "5" && hasHeavy)
            {
                copyWith(target, kHeavy);
                ++stringLinks;
            }
            else if (act == kStep && hasFourth && target == kAttack + "1")
                copyWith(target, kAttack + "4");
            else if (act == kDown && hasStep && target == kAttack + "1")
                copyWith(target, kStep);
        }
        out += line;
        // The heavy finisher's input, beside the step-in strike's.
        if (hasHeavy && line.find("INFO_CMND") != std::string::npos && quotedAfter(line, 0) == kStep)
        {
            out += "\tINFO_CMND\t\"" + kHeavy + "\",\t\"ATTACK_1|LOCKON|MOVE_CHR_B\";\r\n";
            ++added;
        }
    }
    if (hasHeavy && stringLinks > 0)
    {
        std::string block;
        size_t from = 0;
        while (from < downBlock.size())
        {
            size_t to = downBlock.find('\n', from);
            to = to == std::string::npos ? downBlock.size() : to + 1;
            const std::string line = downBlock.substr(from, to - from);
            from = to;
            const size_t lead = line.find_first_not_of(" \t\r\n");
            if (lead != std::string::npos && line.compare(lead, 2, "//") != 0)
                block += line;
        }
        const std::string quoted = "\"" + kDown + "\"";
        block.replace(block.find(quoted), quoted.size(), "\"" + kHeavy + "\"");
        out += "\r\n" + block;
        ++added;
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

} // namespace rg::comboroutes
