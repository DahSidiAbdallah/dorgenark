// The game's menu pictures from the player's own disc image or its unpacked files: the disc's
// index and archives as tools/disc reads them, the pictures as the game does (src/menu_art.cpp,
// which asks for its files through rg::bestiary::readDiscFile, answered here).
#include "look.h"

#include "../bestiary.h"
#include "../menu_art.h"

#include <cstring>
#include <fstream>

namespace
{

struct File
{
    std::wstring path;
    uint64_t at = 0u, size = 0u;
};
std::map<std::string, File> g_files;

std::vector<uint8_t> readAt(const std::wstring &path, uint64_t at, uint64_t size)
{
    std::vector<uint8_t> bytes;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return bytes;
    LARGE_INTEGER to{};
    to.QuadPart = static_cast<LONGLONG>(at);
    DWORD got = 0;
    if (size > 0u && size <= (16u << 20) && SetFilePointerEx(file, to, nullptr, FILE_BEGIN))
    {
        bytes.resize(static_cast<size_t>(size));
        if (!ReadFile(file, bytes.data(), static_cast<DWORD>(size), &got, nullptr) || got != size)
            bytes.clear();
    }
    CloseHandle(file);
    return bytes;
}

template <class T> T number(const std::vector<uint8_t> &data, size_t at)
{
    T value{};
    if (at <= data.size() && sizeof value <= data.size() - at)
        std::memcpy(&value, data.data() + at, sizeof value);
    return value;
}

// tools/disc/archive.py's hd6_index.
void index(const std::vector<uint8_t> &data, const std::wstring &dat, uint64_t base)
{
    if (data.size() < 0x2Cu || std::memcmp(data.data(), "HD6\0", 4u) != 0)
        return;
    const uint32_t tokenAt = number<uint32_t>(data, 4u), tokenSize = number<uint32_t>(data, 8u), names = number<uint32_t>(data, 0x14u),
                   unit = number<uint32_t>(data, 0x20u), count = number<uint32_t>(data, 0x24u), table = number<uint32_t>(data, 0x28u);
    std::vector<std::string> tokens(1u);
    for (size_t i = tokenAt; i < std::min<size_t>(size_t(tokenAt) + tokenSize, data.size()); ++i)
        if (data[i] != 0u)
            tokens.back() += static_cast<char>(data[i]);
        else
            tokens.emplace_back();
    for (uint32_t i = 0; i < std::min(count, 200000u); ++i)
    {
        const uint64_t entry = number<uint64_t>(data, size_t(table) + size_t(i) * 8u);
        size_t at = size_t(names) + static_cast<size_t>(entry & 0x3FFFFu);
        std::string name;
        while (at < data.size() && data[at] != 0u && name.size() < 260u)
        {
            uint32_t token = 0u;
            for (int shift = 0; at < data.size() && shift < 28; shift += 7)
            {
                const uint8_t b = data[at++];
                token |= static_cast<uint32_t>(b & 0x7Fu) << shift;
                if (!(b & 0x80u))
                    break;
            }
            if (token < tokens.size())
                name += tokens[token];
        }
        for (char &c : name)
            c = c == '/' ? '\\' : c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
        g_files.try_emplace(name, File{dat, base + ((entry >> 18) & 0x3FFFFFu) * 2048u, (entry >> 40) * unit});
    }
}

// A volume's root folder: the archives lie there (tools/disc/iso9660.py).
void volume(const std::wstring &iso, uint64_t first)
{
    const std::vector<uint8_t> head = readAt(iso, (first + 16u) * 2048u, 2048u);
    if (head.empty() || std::memcmp(head.data(), "\x01" "CD001\x01", 7u) != 0)
        return;
    const std::vector<uint8_t> folder = readAt(iso, (first + number<uint32_t>(head, 158u)) * 2048u, (number<uint32_t>(head, 166u) + 2047u) & ~2047u);
    std::map<std::string, std::pair<uint64_t, uint64_t>> files;
    for (size_t at = 0; at + 34u <= folder.size();)
    {
        const size_t length = folder[at];
        if (length < 34u)
        {
            at = (at / 2048u + 1u) * 2048u;
            continue;
        }
        const size_t letters = std::min<size_t>(folder[at + 32u], folder.size() - at - 33u);
        std::string name(reinterpret_cast<const char *>(folder.data() + at + 33u), letters);
        name = name.substr(0, name.find(';'));
        files[name] = {(first + number<uint32_t>(folder, at + 2u)) * 2048u, number<uint32_t>(folder, at + 10u)};
        at += length;
    }
    for (const auto &[name, where] : files)
        if (name.size() > 4u && name.substr(name.size() - 4u) == ".HD6")
            if (const auto dat = files.find(name.substr(0, name.size() - 4u) + ".DAT"); dat != files.end())
                index(readAt(iso, where.first, where.second), iso, dat->second.first);
}

// The outlines of the font menu_art.cpp makes of the game's letters: its own few tables,
// every point on the curve.
void readLetters(const std::vector<uint8_t> &font, std::map<wchar_t, rg::setup::Letter> &letters)
{
    const auto word = [&](size_t at) { return at + 2u <= font.size() ? static_cast<int16_t>(font[at] << 8 | font[at + 1u]) : int16_t(0); };
    const auto large = [&](size_t at) { return static_cast<size_t>(static_cast<uint16_t>(word(at))) << 16 | static_cast<uint16_t>(word(at + 2u)); };
    std::map<std::string, size_t> tables;
    for (int i = 0; i < word(4u); ++i)
        if (const size_t at = 12u + static_cast<size_t>(i) * 16u; at + 16u <= font.size())
            tables[std::string(reinterpret_cast<const char *>(font.data() + at), 4u)] = large(at + 8u);
    const size_t glyf = tables["glyf"], loca = tables["loca"], hmtx = tables["hmtx"], codes = tables["cmap"] + 12u + 14u;
    const float line = word(tables["head"] + 18u), up = word(tables["hhea"] + 4u);
    if (line <= 0.0f)
        return;
    for (int glyph = 1; glyph < word(tables["maxp"] + 4u); ++glyph)
    {
        const size_t g = static_cast<size_t>(glyph);
        rg::setup::Letter letter;
        letter.advance = static_cast<float>(word(hmtx + g * 4u)) / line;
        letter.path = std::make_unique<Gdiplus::GraphicsPath>(Gdiplus::FillModeWinding);
        const size_t at = glyf + large(loca + g * 4u);
        if (large(loca + g * 4u + 4u) > large(loca + g * 4u))
        {
            const int contours = word(at);
            const size_t ends = at + 10u;
            const int points = word(ends + static_cast<size_t>(contours - 1) * 2u) + 1;
            const size_t xs = ends + static_cast<size_t>(contours) * 2u + 2u + static_cast<size_t>(points), ys = xs + static_cast<size_t>(points) * 2u;
            float x = 0.0f, y = 0.0f;
            for (int contour = 0, point = 0; contour < contours; ++contour)
            {
                std::vector<Gdiplus::PointF> outline;
                for (; point <= word(ends + static_cast<size_t>(contour) * 2u); ++point)
                {
                    x += word(xs + static_cast<size_t>(point) * 2u);
                    y += word(ys + static_cast<size_t>(point) * 2u);
                    outline.emplace_back(x / line, (up - y) / line);
                }
                if (outline.size() > 2u)
                    letter.path->AddPolygon(outline.data(), static_cast<INT>(outline.size()));
            }
        }
        letters[static_cast<wchar_t>(word(codes + (g - 1u) * 2u))] = std::move(letter);
    }
}

} // namespace

namespace rg::bestiary
{

std::vector<uint8_t> readDiscFile(const std::string &name)
{
    const auto found = g_files.find(name);
    return found == g_files.end() ? std::vector<uint8_t>() : readAt(found->second.path, found->second.at, found->second.size);
}

IconAtlas loadIconAtlas()
{
    return {};
}

} // namespace rg::bestiary

namespace rg::setup
{

Sheets discSheets(const std::wstring &from)
{
    g_files.clear();
    const DWORD kind = GetFileAttributesW(from.c_str());
    if (kind == INVALID_FILE_ATTRIBUTES)
        return {};
    if (kind & FILE_ATTRIBUTE_DIRECTORY)
        for (const wchar_t *name : {L"\\DATA0_0", L"\\DATA0_1", L"\\DATA1_0", L"\\DATA1_1"})
            index(readAt(from + name + L".HD6", 0u, [&] {
                      WIN32_FILE_ATTRIBUTE_DATA data{};
                      return GetFileAttributesExW((from + name + L".HD6").c_str(), GetFileExInfoStandard, &data) ? data.nFileSizeLow : 0u;
                  }()),
                  from + name + L".DAT", 0u);
    else
    {
        volume(from, 0u);
        // The second layer's own volume starts near where the first ends.
        const uint64_t blocks = number<uint32_t>(readAt(from, 16u * 2048u, 2048u), 80u);
        for (uint64_t at = blocks > 32u ? blocks - 32u : 0u; blocks != 0u && at < blocks + 64u; ++at)
            if (const std::vector<uint8_t> head = readAt(from, at * 2048u, 2048u); !head.empty() && std::memcmp(head.data(), "\x01" "CD001\x01", 7u) == 0)
            {
                volume(from, at - 16u);
                break;
            }
    }
    // It is read once in a run, so only when it is there.
    if (!g_files.count("menu\\rc\\menu_static_img2_en.pac") || !g_files.count("menu\\rc\\main_menu_img2_en.pac"))
        return {};
    std::vector<rg::menuart::Picture> pictures;
    for (int i = 0; i < 1000 && !rg::menuart::pictures(pictures); ++i)
        Sleep(10);
    Sheets sheets;
    for (const rg::menuart::Picture &picture : pictures)
    {
        const int w = picture.width * picture.scale, h = picture.height * picture.scale;
        auto bitmap = std::make_unique<Gdiplus::Bitmap>(w, h, PixelFormat32bppPARGB);
        Gdiplus::BitmapData data{};
        const Gdiplus::Rect all(0, 0, w, h);
        if (bitmap->LockBits(&all, Gdiplus::ImageLockModeWrite, PixelFormat32bppPARGB, &data) != Gdiplus::Ok)
            continue;
        for (int y = 0; y < h; ++y)
        {
            const uint8_t *source = picture.rgba.data() + size_t(y) * size_t(w) * 4u;
            uint8_t *to = static_cast<uint8_t *>(data.Scan0) + y * data.Stride;
            for (int x = 0; x < w; ++x, source += 4, to += 4)
            {
                const int a = source[3];
                to[0] = static_cast<uint8_t>(source[2] * a / 255);
                to[1] = static_cast<uint8_t>(source[1] * a / 255);
                to[2] = static_cast<uint8_t>(source[0] * a / 255);
                to[3] = static_cast<uint8_t>(a);
            }
        }
        bitmap->UnlockBits(&data);
        sheets[picture.name] = {std::move(bitmap), static_cast<float>(picture.scale)};
    }
    for (const char *name : {"back_01", "back_02", "topmenu_01", "topmenu_05a", "topmenu_07a", "Itm_01", "Itm_04a", "Sys_01a"})
        if (!sheets.count(name))
            return {};
    readLetters(rg::menuart::font(), sheets.letters);
    return sheets;
}

} // namespace rg::setup
