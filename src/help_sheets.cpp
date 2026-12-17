#include "help_sheets.h"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "ps2_runtime.h"
#include "scene_timing.h"

// The port's own Help sheets (the game's Help menu), explaining its new features in the
// game's own pages instead of lines on the screen.
//
// The menu's list is helpsheet_data_EN.txt, read by HelpSheetDataLoad (0x350450: a0 the
// text, a1 its size): HELPSHEET_DATA_NUM, then a line a sheet (id, sort order, pages,
// the flag that makes it shown, the flag of its being read, title, picture file, its
// texture). Ours are added to it, its comment lines dropped, and the game reads the
// result from a buffer of ours. They use the flags of "Basic Battle Controls" (350 shown, 400 read), which every
// player has from the first battle, so no flag of the game's is newly used.
//
// Their pictures are made from the player's disc by tools/help_sheets/make_sheets.py
// into disc/HELP/hb90<sheet><page>_en.img. The menu loads a page with LoaderRequestFile (from
// HelpBoardLoadSelected, returning to 0x34DBE4: a1 its path) and takes its data with
// LoaderGetData (from HelpBoardLoadWait, returning to 0x34E5D8). One of ours is asked
// for as hb0080 (the Lock-On sheet's first page, the same size, the one ours are made
// from), and its data, once loaded, is replaced by ours.
namespace rg::helpsheets
{
namespace
{

constexpr uint32_t kHelpSheetDataLoad = 0x00350450u;
constexpr uint32_t kLoaderRequestFile = 0x001CD870u;
constexpr uint32_t kLoaderGetData = 0x001CD490u;
constexpr uint32_t kRequestReturn = 0x0034DBE4u;
constexpr uint32_t kGetDataReturn = 0x0034E5D8u;
constexpr char kStandIn[] = "hb0080";

// A sheet's pages are the pictures hb90<sheet><page>.
struct Sheet
{
    int pages;
    const char *line;
};
// Keep in step with tools/help_sheets/make_sheets.py.
constexpr Sheet kSheets[] = {
    {5, "HELPSHEET_DATA\t61, 205, 5, 350, 400, \"More Combos\", \"?/hb900%d_?.img\", \"hb900%d\";\r\n"},
    {2, "HELPSHEET_DATA\t62, 206, 2, 350, 400, \"Hit Impact\", \"?/hb901%d_?.img\", \"hb901%d\";\r\n"},
    {2, "HELPSHEET_DATA\t63, 207, 2, 350, 400, \"Lock-On Upgrades\", \"?/hb902%d_?.img\", \"hb902%d\";\r\n"},
    {3, "HELPSHEET_DATA\t64, 501, 3, 350, 400, \"Saving and Fast Travel\", \"?/hb903%d_?.img\", \"hb903%d\";\r\n"},
    {2, "HELPSHEET_DATA\t65, 208, 2, 350, 400, \"Sprinting and Walking\", \"?/hb904%d_?.img\", \"hb904%d\";\r\n"},
    {6, "HELPSHEET_DATA\t66, 506, 6, 350, 400, \"Map Upgrades\", \"?/hb905%d_?.img\", \"hb905%d\";\r\n"},
    {3, "HELPSHEET_DATA\t67, 507, 3, 350, 400, \"Factory Autobuild\", \"?/hb906%d_?.img\", \"hb906%d\";\r\n"},
    {3, "HELPSHEET_DATA\t68, 209, 3, 350, 400, \"Battle Helpers\", \"?/hb907%d_?.img\", \"hb907%d\";\r\n"},
    {3, "HELPSHEET_DATA\t69, 508, 3, 350, 400, \"Finding Your Way\", \"?/hb908%d_?.img\", \"hb908%d\";\r\n"},
    {5, "HELPSHEET_DATA\t70, 509, 5, 350, 400, \"Items and Equipment\", \"?/hb909%d_?.img\", \"hb909%d\";\r\n"},
    {6, "HELPSHEET_DATA\t71, 510, 6, 350, 400, \"Insectron\", \"?/hb90a%d_?.img\", \"hb90a%d\";\r\n"},
    {2, "HELPSHEET_DATA\t72, 210, 2, 350, 400, \"Ally Orders\", \"?/hb90b%d_?.img\", \"hb90b%d\";\r\n"},
    {4, "HELPSHEET_DATA\t73, 511, 4, 350, 400, \"Fusing with Toady\", \"?/hb90c%d_?.img\", \"hb90c%d\";\r\n"},
};
constexpr int kMaxPages = 10;

PS2Runtime::RecompiledFunction g_dataLoad = nullptr;
PS2Runtime::RecompiledFunction g_request = nullptr;
PS2Runtime::RecompiledFunction g_getData = nullptr;
constexpr uint32_t kListBytes = 16u * 1024u;
uint32_t g_list = 0u;
// [sheet * kMaxPages + page], empty when missing.
std::vector<std::vector<uint8_t>> g_pictures;
int g_pending = -1;

bool sheetReady(size_t sheet)
{
    for (int page = 0; page < kSheets[sheet].pages; ++page)
        if (g_pictures[sheet * kMaxPages + static_cast<size_t>(page)].empty())
            return false;
    return true;
}

std::filesystem::path picturePath(size_t sheet, size_t page)
{
    char name[32];
    std::snprintf(name, sizeof(name), "hb90%zx%zu_en.img", sheet, page);
    return PS2Runtime::getIoPaths().cdRoot / "HELP" / name;
}

void loadPictures()
{
    g_pictures.assign(std::size(kSheets) * kMaxPages, {});
    for (size_t sheet = 0; sheet < std::size(kSheets); ++sheet)
        for (int page = 0; page < kSheets[sheet].pages; ++page)
        {
            std::ifstream in(picturePath(sheet, static_cast<size_t>(page)), std::ios::binary);
            if (in)
                g_pictures[sheet * kMaxPages + static_cast<size_t>(page)].assign(
                    (std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        }
}

void dataLoad(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t text = getRegU32(ctx, 4) & 0x1FFFFFFFu;
    const uint32_t size = getRegU32(ctx, 5);
    if (text != 0u && size > 0u && text + size <= PS2_RAM_SIZE)
    {
        loadPictures();
        const std::string original(reinterpret_cast<const char *>(rdram + text), size);
        std::string out;
        int count = 0, added = 0;
        size_t start = 0;
        while (start < original.size())
        {
            size_t end = original.find('\n', start);
            end = end == std::string::npos ? original.size() : end + 1;
            std::string line = original.substr(start, end - start);
            start = end;
            const size_t first = line.find_first_not_of(" \t\r\n");
            if (first == std::string::npos || line.compare(first, 2, "//") == 0)
                continue;
            if (line.compare(first, 18, "HELPSHEET_DATA_NUM") == 0)
            {
                std::sscanf(line.c_str() + first + 18, "%d", &count);
                for (size_t i = 0; i < std::size(kSheets); ++i)
                    added += sheetReady(i) ? 1 : 0;
                line = "HELPSHEET_DATA_NUM\t" + std::to_string(count + added) + ";\r\n";
            }
            out += line;
        }
        for (size_t i = 0; i < std::size(kSheets); ++i)
            if (sheetReady(i))
                out += kSheets[i].line;
        // The list handed over from a buffer of ours, kept for good (the parsed table
        // may point into its text): longer than the game's file once ours are added.
        if (added > 0 && g_list != 0u && out.size() < kListBytes)
        {
            std::memcpy(rdram + (g_list & 0x1FFFFFFFu), out.data(), out.size());
            rdram[(g_list & 0x1FFFFFFFu) + out.size()] = 0u;
            ctx->r[4] = _mm_set_epi64x(0, static_cast<int64_t>(g_list));
            ctx->r[5] = _mm_set_epi64x(0, static_cast<int64_t>(out.size()));
            std::fprintf(stderr, "[help] %d sheets added to the Help menu\n", added);
        }
        else if (added == 0)
        {
            std::fprintf(stderr, "[help] no sheets in disc/HELP (tools/help_sheets/make_sheets.py makes them)\n");
        }
    }
    g_dataLoad(rdram, ctx, runtime);
}

void request(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t path = getRegU32(ctx, 5) & 0x1FFFFFFFu;
    if (getRegU32(ctx, 31) == kRequestReturn && path != 0u && path + 64u < PS2_RAM_SIZE)
    {
        char *name = reinterpret_cast<char *>(rdram + path);
        g_pending = -1;
        // "hb90" and two digits: the sheet and the page.
        if (char *at = std::strstr(name, "hb90"); at && std::isxdigit(static_cast<unsigned char>(at[4])) && at[5] >= '0' && at[5] <= '9')
        {
            const size_t index = static_cast<size_t>(at[4] <= '9' ? at[4] - '0' : (at[4] | 0x20) - 'a' + 10) * kMaxPages + static_cast<size_t>(at[5] - '0');
            if (index < g_pictures.size() && !g_pictures[index].empty())
            {
                std::memcpy(at, kStandIn, 6);
                g_pending = static_cast<int>(index);
            }
        }
    }
    g_request(rdram, ctx, runtime);
}

void getData(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t ra = getRegU32(ctx, 31);
    const uint32_t sizeAt = getRegU32(ctx, 6) & 0x1FFFFFFFu;
    g_getData(rdram, ctx, runtime);
    if (ra != kGetDataReturn || g_pending < 0)
        return;
    const std::vector<uint8_t> &picture = g_pictures[static_cast<size_t>(g_pending)];
    g_pending = -1;
    const uint32_t data = getRegU32(ctx, 2) & 0x1FFFFFFFu;
    uint32_t size = 0u;
    if (sizeAt != 0u)
        std::memcpy(&size, rdram + sizeAt, sizeof(size));
    if (data != 0u && size >= picture.size() && data + picture.size() <= PS2_RAM_SIZE)
        std::memcpy(rdram + data, picture.data(), picture.size());
    else
        std::fprintf(stderr, "[help] page not replaced: loaded %u bytes, ours %zu\n", size, picture.size());
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_list = runtime.guestMalloc(kListBytes);
    if (!rg::timing::hookFunction(runtime, kHelpSheetDataLoad, &dataLoad, g_dataLoad) ||
        !rg::timing::hookFunction(runtime, kLoaderRequestFile, &request, g_request) ||
        !rg::timing::hookFunction(runtime, kLoaderGetData, &getData, g_getData))
    {
        std::fprintf(stderr, "[rg] help sheets: hooks missing\n");
    }
}

} // namespace rg::helpsheets
