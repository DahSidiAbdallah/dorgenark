#pragma once
// What the setup window (setup.cpp) decides, apart from Windows: which version is newer, what
// GitHub's answer holds, and how far along the scripts' output says the work is.

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace rg::setup
{

// "v0.8.2", "0.8.2" and "v0.8.2-g1a2b3c4" alike: the numbers in front. A commit's name alone
// ("91b2fe1") is no version.
inline std::vector<int> versionNumbers(const std::string &text)
{
    std::vector<int> parts;
    size_t i = !text.empty() && (text[0] == 'v' || text[0] == 'V') ? 1u : 0u;
    while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])))
    {
        int value = 0;
        while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])))
            value = std::min(value, 99999) * 10 + (text[i++] - '0');
        parts.push_back(value);
        if (i >= text.size() || text[i] != '.')
            break;
        ++i;
    }
    if (parts.size() < 2u)
        parts.clear();
    return parts;
}

inline std::string versionName(const std::string &text)
{
    std::string name;
    for (const int part : versionNumbers(text))
        name += (name.empty() ? "" : ".") + std::to_string(part);
    return name;
}

inline bool isNewer(const std::string &tag, const std::string &current)
{
    std::vector<int> a = versionNumbers(tag), b = versionNumbers(current);
    if (a.empty() || b.empty())
        return false;
    const size_t n = std::max(a.size(), b.size());
    a.resize(n);
    b.resize(n);
    return a > b;
}

struct Release
{
    std::string tag, notes;
    uint64_t size = 0u; // of its Dorgenark-<version>.zip
};

// A reader for GitHub's list of releases: objects, lists, strings and the rest, no more.
class Json
{
public:
    explicit Json(const std::string &text) : m(text) {}

    // The first release that is no draft and has the zip the updater takes.
    bool newest(Release &out)
    {
        if (!take('['))
            return false;
        while (!peek(']'))
        {
            Release release;
            bool draft = false, zip = false;
            if (!object([&](const std::string &key) {
                    if (key == "tag_name")
                        return string(release.tag);
                    if (key == "body")
                        return peek('"') ? string(release.notes) : skip();
                    if (key == "draft")
                    {
                        draft = peek('t');
                        return skip();
                    }
                    if (key == "assets")
                        return assets(zip, release.size);
                    return skip();
                }))
                return false;
            if (!draft && zip && !release.tag.empty())
            {
                out = release;
                return true;
            }
            if (!take(','))
                break;
        }
        return false;
    }

private:
    const std::string &m;
    size_t at = 0u;
    int depth = 0;

    void space()
    {
        while (at < m.size() && std::isspace(static_cast<unsigned char>(m[at])))
            ++at;
    }
    bool peek(char c)
    {
        space();
        return at < m.size() && m[at] == c;
    }
    bool take(char c) { return peek(c) ? (++at, true) : false; }

    bool string(std::string &out)
    {
        out.clear();
        if (!take('"'))
            return false;
        while (at < m.size() && m[at] != '"')
        {
            char c = m[at++];
            if (c != '\\')
            {
                out += c;
                continue;
            }
            if (at >= m.size())
                return false;
            c = m[at++];
            if (c == 'u')
            {
                if (at + 4u > m.size())
                    return false;
                const auto code = static_cast<uint32_t>(std::strtoul(m.substr(at, 4u).c_str(), nullptr, 16));
                at += 4u;
                if (code < 0x80u)
                    out += static_cast<char>(code);
                else if (code < 0x800u)
                    (out += static_cast<char>(0xC0u | code >> 6)) += static_cast<char>(0x80u | (code & 0x3Fu));
                else if (code < 0xD800u || code > 0xDFFFu) // an emoji's halves are left out
                    ((out += static_cast<char>(0xE0u | code >> 12)) += static_cast<char>(0x80u | (code >> 6 & 0x3Fu))) +=
                        static_cast<char>(0x80u | (code & 0x3Fu));
                continue;
            }
            out += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' || c == 'f' ? ' ' : c;
        }
        return take('"');
    }

    template <class Each> bool object(const Each &each)
    {
        if (!take('{'))
            return false;
        if (take('}'))
            return true;
        std::string key;
        do
        {
            if (!string(key) || !take(':') || !each(key))
                return false;
        } while (take(','));
        return take('}');
    }

    bool skip()
    {
        if (++depth > 64)
            return false;
        bool good = true;
        std::string text;
        if (peek('"'))
            good = string(text);
        else if (peek('{'))
            good = object([&](const std::string &) { return skip(); });
        else if (take('['))
        {
            if (!take(']'))
            {
                do
                    good = skip();
                while (good && take(','));
                good = good && take(']');
            }
        }
        else
        {
            const size_t from = at;
            while (at < m.size() && (std::isalnum(static_cast<unsigned char>(m[at])) || m[at] == '-' || m[at] == '+' || m[at] == '.'))
                ++at;
            good = at > from;
        }
        --depth;
        return good;
    }

    bool assets(bool &zip, uint64_t &size)
    {
        if (!take('['))
            return false;
        while (!peek(']'))
        {
            std::string name;
            uint64_t bytes = 0u;
            if (!object([&](const std::string &key) {
                    if (key == "name" && peek('"'))
                        return string(name);
                    if (key == "size")
                        bytes = (space(), std::strtoull(m.c_str() + at, nullptr, 10));
                    return skip();
                }))
                return false;
            if (!zip && name.rfind("Dorgenark-", 0) == 0 && name.size() > 14u && name.substr(name.size() - 4u) == ".zip")
            {
                zip = true;
                size = bytes;
            }
            if (!take(','))
                break;
        }
        return take(']');
    }
};

// A release's text for a plain window: no markup, no link addresses, and only the part before
// the install steps.
inline std::vector<std::string> plainNotes(const std::string &notes)
{
    std::vector<std::string> lines;
    std::string line;
    const auto end = [&] {
        while (!line.empty() && std::isspace(static_cast<unsigned char>(line.back())))
            line.pop_back();
        size_t from = 0u;
        while (from < line.size() && std::isspace(static_cast<unsigned char>(line[from])))
            ++from;
        line.erase(0, from);
        const bool heading = !line.empty() && line[0] == '#';
        while (!line.empty() && (line[0] == '#' || (heading && line[0] == ' ')))
            line.erase(0, 1);
        if (line.rfind("- ", 0) == 0 || line.rfind("* ", 0) == 0)
            line = "\xE2\x80\xA2 " + line.substr(2);
        std::string plain;
        for (size_t i = 0; i < line.size(); ++i)
        {
            if (line[i] == '<' && i + 1 < line.size() && (std::isalpha(static_cast<unsigned char>(line[i + 1])) || line[i + 1] == '/'))
            {
                const size_t close = line.find('>', i);
                if (close != std::string::npos)
                {
                    i = close;
                    continue;
                }
            }
            if (line[i] == '`' || (line[i] == '*' && i + 1 < line.size() && line[i + 1] == '*'))
            {
                i += line[i] == '*' ? 1 : 0;
                continue;
            }
            if (line[i] == ']' && i + 1 < line.size() && line[i + 1] == '(')
            {
                const size_t close = line.find(')', i);
                if (close != std::string::npos)
                    i = close;
                continue;
            }
            if (line[i] == '[' && line.find("](", i) != std::string::npos)
                continue;
            plain += line[i];
        }
        lines.push_back(heading ? "\x01" + plain : plain);
        line.clear();
    };
    for (const char c : notes)
    {
        if (c == '\n')
            end();
        else if (c != '\r')
            line += c;
    }
    end();
    std::vector<std::string> out;
    for (const std::string &l : lines)
    {
        if (l == "\x01Install" || l == "\x01Update")
            break;
        if (l.empty() && (out.empty() || out.back().empty()))
            continue;
        // A line broken in the middle of a sentence goes on.
        if (!out.empty() && !l.empty() && !out.back().empty() && l[0] != '\x01' && out.back()[0] != '\x01' && l.rfind("\xE2\x80\xA2", 0) != 0)
            out.back() += " " + l;
        else
            out.push_back(l);
    }
    while (!out.empty() && out.back().empty())
        out.pop_back();
    return out;
}

// Where the work is, read from what the scripts print.
class Progress
{
public:
    // One line of output; true when what is shown changes.
    bool line(const std::string &text)
    {
        if (text.rfind("!! ", 0) == 0)
        {
            // The first is the reason; a script that ran the one that stopped says only so.
            if (m_problem.empty())
                m_problem = text.substr(3);
            return true;
        }
        if (m_detail.empty() && (text.rfind("PROBLEM: ", 0) == 0 || text.rfind("error: ", 0) == 0 || text.find(": error: ") != std::string::npos))
            m_detail = text.substr(text.rfind("PROBLEM: ", 0) == 0 ? 9u : 0u).substr(0, 240u);
        if (text.rfind("== ", 0) == 0)
        {
            struct Stage
            {
                const char *match;
                float from, to;
                const char *label;
            };
            static constexpr Stage kStages[] = {
                {"The newest release", 0.0f, 0.04f, "Downloading the new version"},
                {"Replacing what changed", 0.04f, 0.06f, "Putting the new files in place"},
                {"Build tools", 0.06f, 0.14f, "Getting the build tools"},
                {"verify", 0.14f, 0.16f, "Checking your disc image"},
                {"extract", 0.16f, 0.28f, "Unpacking your disc image"},
                {"patches/ps2recomp", 0.28f, 0.29f, "Building the translator"},
                {"configure build/tools", 0.29f, 0.30f, "Building the translator"},
                {"build ps2_recomp", 0.30f, 0.35f, "Building the translator"},
                {"recompile", 0.35f, 0.42f, "Translating the game"},
                {"configure build/game", 0.42f, 0.45f, "Preparing the build"},
                {"build the game", 0.45f, 0.97f, "Building the game"},
                {"the port's map icons", 0.97f, 0.98f, "Drawing the map icons"},
                {"the port's Help sheets", 0.98f, 0.99f, "Making the Help pages"},
                {"copying disc/", 0.0f, 0.95f, "Copying the game"},
                {"Done", 1.0f, 1.0f, "Done"},
            };
            const std::string what = text.substr(3);
            for (const Stage &stage : kStages)
                if (what.rfind(stage.match, 0) == 0 && stage.to >= m_done)
                {
                    m_from = stage.from;
                    m_to = stage.to;
                    m_label = stage.label;
                    m_done = std::max(m_done, stage.from);
                    return true;
                }
            return false;
        }
        float part = -1.0f;
        if (!text.empty() && text[0] == '[') // ninja: "[12/345] Building ..."
        {
            char *end = nullptr;
            const long at = std::strtol(text.c_str() + 1, &end, 10);
            if (end && *end == '/')
            {
                char *close = nullptr;
                const long all = std::strtol(end + 1, &close, 10);
                if (close && *close == ']' && all > 0 && at >= 0 && at <= all)
                    part = static_cast<float>(at) / static_cast<float>(all);
            }
        }
        else if (const size_t percent = text.find('%'); percent != std::string::npos)
        {
            size_t from = percent;
            while (from > 0u && (std::isdigit(static_cast<unsigned char>(text[from - 1u])) || text[from - 1u] == '.'))
                --from;
            if (from < percent)
                part = std::strtof(text.c_str() + from, nullptr) / 100.0f;
        }
        else if (text.find(": downloading") != std::string::npos || text.find(": ready") != std::string::npos ||
                 text.find(": unpacking") != std::string::npos)
        {
            // One of the build tools, five in all: the next fifth of this stage.
            if (m_label == "Getting the build tools" && text.find(": unpacking") == std::string::npos)
                m_tool = std::min(m_tool + 1, 5);
            return true;
        }
        if (part < 0.0f || part > 1.0f || m_to <= m_from)
            return false;
        if (m_label == "Getting the build tools")
            part = (static_cast<float>(std::max(m_tool, 1) - 1) + part) / 5.0f;
        const float done = m_from + (m_to - m_from) * part;
        if (done <= m_done)
            return false;
        m_done = done;
        return true;
    }

    float done() const { return m_done; }
    const std::string &label() const { return m_label; }
    std::string problem() const { return m_detail.empty() ? m_problem : m_problem + "\n\n" + m_detail; }
    void name(const std::string &label) { m_label = label; }

private:
    float m_from = 0.0f, m_to = 1.0f, m_done = 0.0f;
    int m_tool = 0;
    std::string m_label = "Starting", m_problem, m_detail;
};

// The scripts speak of the batch files, for who runs those; here there are buttons.
inline std::string forTheWindow(std::string text)
{
    static constexpr const char *kChanges[][2] = {
        {"run Install.bat again", "press Try Again"},   {"Run Install.bat again", "Press Try Again"},
        {"run Update.bat again", "press Try Again"},    {"Run Update.bat again", "Press Try Again"},
        {"run Install.bat there", "start Install or Update there"}, {"run Update.bat there", "start Install or Update there"},
        {"Run Install.bat first, then this.", "Install it first."},
        {"then run Install.bat from the extracted folder", "then start Install or Update from the extracted folder"},
        {"beside Install.bat", "beside Install or Update"},
    };
    for (const auto &change : kChanges)
        for (size_t at = text.find(change[0]); at != std::string::npos; at = text.find(change[0], at))
        {
            const std::string to = change[1];
            text.replace(at, std::string(change[0]).size(), to);
            at += to.size();
        }
    return text;
}

} // namespace rg::setup
