#pragma once

#include <cctype>
#include <string>

// What System > Report a Problem puts in its file (problem_report.cpp), on plain text.
namespace rg::problemreport::logic
{

// A long log keeps its beginning (the PC, the settings) and its end (what went wrong).
inline std::string clipped(const std::string &text, size_t head, size_t tail)
{
    if (text.size() <= head + tail)
        return text;
    size_t first = text.rfind('\n', head);
    first = first == std::string::npos ? head : first + 1u;
    size_t last = text.find('\n', text.size() - tail);
    last = last == std::string::npos ? text.size() - tail : last + 1u;
    return text.substr(0u, first) + "[... " + std::to_string(last - first) + " bytes left out ...]\n" + text.substr(last);
}

// The player's own folder (C:\Users\Name) names them: written as "~", with either slash and
// in any case.
inline std::string withoutHome(const std::string &text, const std::string &home)
{
    if (home.size() < 4u)
        return text;
    const auto plain = [](char c) { return c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
    std::string out;
    out.reserve(text.size());
    for (size_t at = 0; at < text.size();)
    {
        size_t same = 0;
        while (same < home.size() && at + same < text.size() && plain(text[at + same]) == plain(home[same]))
            ++same;
        if (same == home.size())
        {
            out += '~';
            at += same;
        }
        else
            out += text[at++];
    }
    return out;
}

} // namespace rg::problemreport::logic
