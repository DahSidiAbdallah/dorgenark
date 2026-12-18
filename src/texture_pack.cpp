#include "texture_pack.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "dds.h"
#include <array>
#include <optional>
#include "gfx/backends/sdlgpu/sdlgpu_backend.h"
#include "mini_json.h"
#include "zip_reader.h"

// raylib's stb_image and stb_image_write, which the runtime links in.
extern "C" int stbi_write_png(const char *filename, int w, int h, int comp, const void *data, int stride_in_bytes);
extern "C" unsigned char *stbi_load_from_memory(const unsigned char *buffer, int len, int *x, int *y,
                                                int *channels_in_file, int desired_channels);
extern "C" void stbi_image_free(void *retval_from_stbi_load);

namespace rg::texturePack
{
namespace
{

dq8::gfx::SdlGpuBackend *g_backend = nullptr;

// A region as the collected files name it.
uint64_t regionKey(uint64_t texels, uint64_t clut, uint32_t width, uint32_t height)
{
    uint64_t key = 1469598103934665603ull;
    for (const uint64_t value : {texels, clut, uint64_t(width) << 32u | height})
    {
        key ^= value;
        key *= 1099511628211ull;
    }
    return key;
}

std::string collectedName(const dq8::gfx::RegionRequest &request)
{
    char name[64];
    std::snprintf(name, sizeof name, "%016llX_%016llX_%ux%u.png", static_cast<unsigned long long>(request.texels),
                  static_cast<unsigned long long>(request.clut), request.width, request.height);
    return name;
}

std::string lowerCase(std::string text)
{
    for (char &c : text)
    {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

// The packs (docs/TEXTURE_PACKS.md): each region's larger version, by the
// collected file's name, TEXELS_CLUT_WxH.png (or .dds). CLUT may be "any",
// which answers for every palette the content shows with (a palette's own
// file wins). A pack is a folder or a zip. Read on a thread of its own, so a
// picture seen for the first time costs the GS thread nothing; it draws the
// region as it is until the picture is ready (the item menu reloads one icon
// slot icon after icon, and reading each from disk there held its frames up).
constexpr int kFormat = 1;
constexpr uint32_t kLargestPicture = 8192u;

struct Entry
{
    // A file's path, or the entry's name inside `zip`.
    std::string path;
    std::shared_ptr<zip::Archive> zip;
    // The file's alpha is the GS's already (0x80 opaque), not a PNG's 0 to 255.
    bool rawAlpha = false;
    // Drawn from its own texels, not filtered across them (pack.json's "filter").
    bool nearest = false;
};

struct Pack
{
    std::string id;   // the folder's or zip's name
    std::string key;  // id as a settings key: letters, digits, _ and -
    std::string name; // pack.json's, or the id
    bool enabled = true;
    std::unordered_map<uint64_t, Entry> exact;    // by regionKey
    std::unordered_map<uint64_t, Entry> wildcard; // by regionKey, clut 0
    std::unordered_set<uint64_t> ignore;          // regionKeys left as the game draws them
    std::unordered_set<uint64_t> ignoreWildcard;
    // PCSX2 pictures by palette and size (regionKey with texels 0): the ones a
    // texture whose own name is missing is compared with (lookByPalette).
    std::unordered_map<uint64_t, std::vector<Entry>> byPalette;
    // The same by format and size alone (shapeKey): a texture of the USA release
    // whose palette the PAL pack's pictures were not made with.
    std::unordered_map<uint64_t, std::vector<Entry>> byShape;
    size_t regions = 0u;
    size_t wholes = 0u; // of the regions, a PCSX2 pack's whole textures
};

// What the enabled packs make together: a later pack over an earlier one, its
// ignored regions taking the earlier ones' away.
struct Merged
{
    std::unordered_map<uint64_t, Entry> exact, wildcard;
    std::unordered_set<uint64_t> ignored;
    std::unordered_map<uint64_t, std::vector<Entry>> byPalette;
    std::unordered_map<uint64_t, std::vector<Entry>> byShape;
};

struct Image
{
    uint32_t width = 0u, height = 0u;
    // RGBA8, or a DDS's blocks as they are (`blocks` is their kRegionBc*).
    std::vector<uint8_t> rgba;
    int blocks = 0;
    bool nearest = false;
};
struct Pending
{
    uint64_t key;
    uint64_t generation;
    Entry entry;
    // The block formats the GPU samples itself, for a whole texture.
    int blockFormats = 0;
};

// RG_TEXTURE_PACK_DECODE=1: every picture goes to the GPU decoded, as RGBA8
// (to compare with its blocks).
bool g_decodeAll = false;

std::vector<Pack> g_packs; // after scan(), read-only except `enabled`, under g_mutex
bool g_scanned = false;
std::mutex g_mutex;
std::condition_variable g_wake;
std::shared_ptr<const Merged> g_merged = std::make_shared<Merged>();
std::atomic<bool> g_anyPicture{false}, g_anyWhole{false};
std::atomic<uint64_t> g_generation{0u}; // rebuild()'s count
std::deque<Pending> g_queue;
std::unordered_set<uint64_t> g_asked;
std::unordered_map<uint64_t, Image> g_ready;

// Sheets of the port's own art (textures/map-icons/sheets.json): a redrawn copy of a
// whole sheet of the game's 2D, `scale` times its size, standing in for the pieces of
// it that lie in `rects`. The sheet is known by its palette's hash and its size, a piece
// by its place on it, so every piece is covered, drawn yet or not (Rogue Galaxy: added;
// the map icons).
struct Sheet
{
    uint64_t clut = 0u;
    uint32_t width = 0u, height = 0u, scale = 1u;
    std::vector<std::array<uint32_t, 4>> rects; // x, y, width, height
    std::string path;
    Image image;
    bool tried = false;
};
std::vector<Sheet> g_sheets;
std::atomic<bool> g_sheetsShown{true};

// Finding a texture's picture by look (lookByPalette): the textures asked about,
// and what was found for each (no entry: none).
struct LookJob
{
    uint64_t key;
    uint64_t generation;
    std::vector<Entry> candidates;
    std::vector<Entry> shaped; // the same format and size, any palette: tried next
    std::vector<uint8_t> pixels; // the game's, RGBA, alpha as the GS's
    uint32_t width, height;
    uint32_t x0, y0, x1, y1; // the texels the asking draw showed
};
std::deque<LookJob> g_lookQueue;
std::condition_variable g_lookWake;
std::unordered_map<uint64_t, std::optional<Entry>> g_looked;
std::unordered_set<uint64_t> g_looking;
bool g_lookLog = false;

// "TEXELS_CLUT_WxH", CLUT being 16 hex digits or "any"; no extension.
bool parseRegionName(const std::string &name, uint64_t &key, bool &wildcard)
{
    unsigned long long texels = 0u, clut = 0u;
    unsigned width = 0u, height = 0u;
    char tail = 0;
    wildcard = name.size() > 20u && name.compare(17u, 3u, "any") == 0;
    if (wildcard)
    {
        if (std::sscanf(name.c_str(), "%16llx_any_%ux%u%c", &texels, &width, &height, &tail) != 3)
        {
            return false;
        }
    }
    else if (std::sscanf(name.c_str(), "%16llx_%16llx_%ux%u%c", &texels, &clut, &width, &height, &tail) != 4)
    {
        return false;
    }
    key = regionKey(texels, clut, width, height);
    return true;
}

// A whole texture as PCSX2 names it, "TEX0HASH-CLUTHASH-BITS" (BITS: the
// format in its low 6 bits, then log2 of the width and of the height in 4 bits
// each), no extension. The picture of the palette's own hash wins; else any one
// of the texels' (a wildcard).
uint64_t shapeKey(uint32_t psm, uint32_t width, uint32_t height)
{
    return regionKey(0x5348415045ull, psm & 0x3fu, width, height);
}

bool parseWholeName(const std::string &name, uint64_t &key, uint64_t &anyKey, uint64_t *paletteKey = nullptr,
                    uint64_t *shape = nullptr)
{
    unsigned long long texels = 0u, clut = 0u;
    unsigned bits = 0u;
    char tail = 0;
    // PCSX2 writes the hashes without leading zeros; a full-colour texture's name
    // has no palette part ("TEX0HASH-BITS").
    const auto dashes = std::count(name.begin(), name.end(), '-');
    if (name.find_first_not_of("0123456789abcdefABCDEF-") != std::string::npos ||
        !((dashes == 2 && std::sscanf(name.c_str(), "%16llx-%16llx-%8x%c", &texels, &clut, &bits, &tail) == 3) ||
          (dashes == 1 && std::sscanf(name.c_str(), "%16llx-%8x%c", &texels, &bits, &tail) == 2)))
    {
        return false;
    }
    const uint32_t width = 1u << ((bits >> 6u) & 15u), height = 1u << ((bits >> 10u) & 15u);
    key = regionKey(texels, clut, width, height);
    anyKey = regionKey(texels, 0u, width, height);
    if (paletteKey)
    {
        *paletteKey = clut ? regionKey(0u, clut, width, height) : 0u;
    }
    if (shape)
    {
        *shape = clut ? shapeKey(bits & 0x3fu, width, height) : 0u;
    }
    return true;
}

bool hasExtension(const std::string &name, const char *extension)
{
    const std::string lower = lowerCase(name);
    const size_t length = std::char_traits<char>::length(extension);
    return lower.size() > length && lower.compare(lower.size() - length, length, extension) == 0;
}

bool isPicture(const std::string &name)
{
    return hasExtension(name, ".png") || hasExtension(name, ".dds");
}

// Where a pack's files are read from: a folder, or a zip (its files at the
// root, or all under one folder, as a zipped folder is).
struct Source
{
    std::filesystem::path directory;
    std::shared_ptr<zip::Archive> archive;
    std::string prefix;

    bool read(const std::string &relative, std::vector<uint8_t> &bytes) const
    {
        if (archive)
        {
            return archive->read(prefix + relative, bytes);
        }
        std::ifstream file(directory / relative, std::ios::binary);
        if (!file)
        {
            return false;
        }
        bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        return true;
    }

    Entry entry(const std::string &relative, bool rawAlpha) const
    {
        Entry entry;
        entry.path = archive ? prefix + relative : (directory / relative).string();
        entry.zip = archive;
        entry.rawAlpha = rawAlpha;
        return entry;
    }

    bool has(const std::string &relative) const
    {
        return archive ? archive->has(prefix + relative) : std::filesystem::is_regular_file(directory / relative);
    }

    // The pack's own files, flat, by name.
    std::vector<std::string> pictures() const
    {
        std::vector<std::string> names;
        if (archive)
        {
            for (const auto &item : archive->entries())
            {
                if (item.first.size() > prefix.size() && item.first.compare(0, prefix.size(), prefix) == 0)
                {
                    const std::string rest = item.first.substr(prefix.size());
                    if (rest.find('/') == std::string::npos && isPicture(rest))
                    {
                        names.push_back(rest);
                    }
                }
            }
        }
        else
        {
            std::error_code error;
            for (const auto &file : std::filesystem::directory_iterator(directory, error))
            {
                if (file.is_regular_file() && isPicture(file.path().filename().string()))
                {
                    names.push_back(file.path().filename().string());
                }
            }
        }
        return names;
    }
};

std::string settingsKey(const std::string &id)
{
    std::string key;
    for (const char c : id)
    {
        key.push_back(std::isalnum(static_cast<unsigned char>(c)) || c == '-' ? c : '_');
    }
    return key;
}

// One pack: its files, then its aliases (a region's name for any file inside
// the pack), then what it ignores (a region left as the game draws it,
// whatever the packs before gave). Returns false for a pack left out.
bool loadPack(const Source &source, const std::string &id, Pack &pack)
{
    pack.id = id;
    pack.name = id;
    bool rawAlpha = false;
    bool nearest = false;
    rg::json::Value index;
    if (std::vector<uint8_t> text; source.read("pack.json", text))
    {
        const std::string json(text.begin(), text.end());
        if (!rg::json::Reader(json).parse(index) || index.type != rg::json::Value::Type::Object)
        {
            std::fprintf(stderr, "[rg] texture pack %s: pack.json is not valid, the pack is left out\n",
                         id.c_str());
            return false;
        }
        if (const auto *format = index.find("format"); format && format->number > kFormat)
        {
            std::fprintf(stderr, "[rg] texture pack %s: format %g is newer than this game's %d, left out\n",
                         id.c_str(), format->number, kFormat);
            return false;
        }
        if (const auto *enabled = index.find("enabled");
            enabled && enabled->type == rg::json::Value::Type::Bool && !enabled->boolean)
        {
            pack.enabled = false;
        }
        if (const auto *title = index.find("name");
            title && title->type == rg::json::Value::Type::String && !title->string.empty())
        {
            pack.name = title->string;
        }
        if (const auto *alpha = index.find("alpha"); alpha && alpha->string == "ps2")
        {
            rawAlpha = true;
        }
        if (const auto *filter = index.find("filter");
            filter && filter->type == rg::json::Value::Type::String)
        {
            if (filter->string == "nearest")
            {
                nearest = true;
            }
            else if (filter->string != "linear")
            {
                std::fprintf(stderr, "[rg] texture pack %s: filter \"%s\" is neither \"linear\" nor \"nearest\"\n",
                             id.c_str(), filter->string.c_str());
            }
        }
    }
    auto add = [&](const std::string &region, const std::string &relative) {
        uint64_t key = 0u;
        bool wildcard = false;
        if (!parseRegionName(region, key, wildcard))
        {
            std::fprintf(stderr, "[rg] texture pack %s: %s is no region's name\n", id.c_str(), region.c_str());
            return;
        }
        Entry made = source.entry(relative, rawAlpha);
        made.nearest = nearest;
        (wildcard ? pack.wildcard : pack.exact)[key] = std::move(made);
        ++pack.regions;
    };
    for (const std::string &file : source.pictures())
    {
        const std::string stem = file.substr(0, file.rfind('.'));
        uint64_t key = 0u;
        bool wildcard = false;
        if (parseRegionName(stem, key, wildcard))
        {
            add(stem, file);
        }
        else if (uint64_t anyKey = 0u, paletteKey = 0u, shape = 0u; parseWholeName(stem, key, anyKey, &paletteKey, &shape))
        {
            // A PCSX2 pack keeps the console's alpha (0x80 opaque).
            Entry made = source.entry(file, true);
            made.nearest = nearest;
            pack.wildcard[anyKey] = made;
            if (paletteKey)
            {
                pack.byPalette[paletteKey].push_back(made);
                pack.byShape[shape].push_back(made);
            }
            pack.exact[key] = std::move(made);
            ++pack.regions;
            ++pack.wholes;
        }
    }
    if (const auto *aliases = index.find("aliases"); aliases && aliases->type == rg::json::Value::Type::Object)
    {
        for (size_t i = 0; i < aliases->names.size(); ++i)
        {
            const std::string &aliasName = aliases->names[i];
            const rg::json::Value &aliasValue = aliases->values[i];
            // A file inside the pack only: no "..", no drive or root.
            const std::filesystem::path relative(aliasValue.string);
            if (aliasValue.type != rg::json::Value::Type::String || relative.is_absolute() ||
                relative.has_root_name() || aliasValue.string.find("..") != std::string::npos ||
                !isPicture(aliasValue.string) || !source.has(aliasValue.string))
            {
                std::fprintf(stderr, "[rg] texture pack %s: alias %s left out\n", id.c_str(), aliasName.c_str());
                continue;
            }
            add(aliasName, aliasValue.string);
        }
    }
    if (const auto *ignore = index.find("ignore"); ignore && ignore->type == rg::json::Value::Type::Array)
    {
        for (const auto &item : ignore->items)
        {
            uint64_t key = 0u;
            bool wildcard = false;
            if (item.type == rg::json::Value::Type::String && parseRegionName(item.string, key, wildcard))
            {
                (wildcard ? pack.ignoreWildcard : pack.ignore).insert(key);
            }
        }
    }
    return true;
}

void loadFolder(const std::filesystem::path &directory, const std::string &name = {})
{
    Pack pack;
    Source source;
    source.directory = directory;
    if (loadPack(source, name.empty() ? directory.filename().string() : name, pack))
    {
        g_packs.push_back(std::move(pack));
    }
}

void loadZip(const std::filesystem::path &file)
{
    auto archive = std::make_shared<zip::Archive>();
    if (const char *error = archive->open(file.string()))
    {
        std::fprintf(stderr, "[rg] texture pack %s: %s, left out\n", file.filename().string().c_str(), error);
        return;
    }
    Source source;
    source.archive = archive;
    // Every file under one folder (a zipped folder) is that folder's pack.
    std::string first;
    bool nested = !archive->entries().empty();
    for (const auto &item : archive->entries())
    {
        const size_t slash = item.first.find('/');
        const std::string top = slash == std::string::npos ? std::string() : item.first.substr(0, slash + 1u);
        if (top.empty() || (!first.empty() && top != first))
        {
            nested = false;
            break;
        }
        first = top;
    }
    if (nested)
    {
        source.prefix = first;
    }
    Pack pack;
    if (loadPack(source, file.stem().string(), pack))
    {
        g_packs.push_back(std::move(pack));
    }
}

// The packs, once: RG_TEXTURE_PACK=DIR (or a .zip) is that one pack; else
// textures/hd (what make-pack.bat writes) first, then the folders and zips of
// textures/packs by name, a later one over an earlier.
bool decodePicture(const Entry &entry, Image &image, int blockFormats);

void loadSheets(const std::filesystem::path &directory)
{
    std::ifstream file(directory / "sheets.json", std::ios::binary);
    if (!file)
    {
        return;
    }
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    rg::json::Value index;
    if (!rg::json::Reader(text).parse(index) || index.type != rg::json::Value::Type::Object)
    {
        std::fprintf(stderr, "[rg] %s: sheets.json is not valid\n", directory.string().c_str());
        return;
    }
    const auto *list = index.find("sheets");
    if (!list || list->type != rg::json::Value::Type::Array)
    {
        return;
    }
    for (const auto &item : list->items)
    {
        const auto *clut = item.find("clut");
        const auto *width = item.find("width");
        const auto *height = item.find("height");
        const auto *scale = item.find("scale");
        const auto *name = item.find("file");
        const auto *rects = item.find("rects");
        if (!clut || clut->type != rg::json::Value::Type::String || !width || !height || !scale || !name ||
            name->type != rg::json::Value::Type::String || !rects || rects->type != rg::json::Value::Type::Array)
        {
            continue;
        }
        Sheet sheet;
        sheet.clut = std::strtoull(clut->string.c_str(), nullptr, 16);
        sheet.width = static_cast<uint32_t>(width->number);
        sheet.height = static_cast<uint32_t>(height->number);
        sheet.scale = static_cast<uint32_t>(scale->number);
        sheet.path = (directory / name->string).string();
        for (const auto &rect : rects->items)
        {
            if (rect.type == rg::json::Value::Type::Array && rect.items.size() == 4u)
            {
                sheet.rects.push_back({static_cast<uint32_t>(rect.items[0].number),
                                       static_cast<uint32_t>(rect.items[1].number),
                                       static_cast<uint32_t>(rect.items[2].number),
                                       static_cast<uint32_t>(rect.items[3].number)});
            }
        }
        if (sheet.scale >= 2u && sheet.scale <= 8u)
        {
            g_sheets.push_back(std::move(sheet));
        }
    }
    std::printf("[rg] map icons: %zu sheets\n", g_sheets.size());
}

// A piece of one of the port's sheets, `scale` times its size, or false.
bool sheetPiece(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba)
{
    for (Sheet &sheet : g_sheets)
    {
        if (sheet.clut != request.clut || sheet.width != request.textureWidth ||
            sheet.height != request.textureHeight)
        {
            continue;
        }
        bool inside = false;
        for (const auto &r : sheet.rects)
        {
            inside = inside || (request.x >= r[0] && request.y >= r[1] && request.x + request.width <= r[0] + r[2] &&
                                request.y + request.height <= r[1] + r[3]);
        }
        if (!inside)
        {
            continue; // another sheet of the same palette and size may have it
        }
        if (!sheet.tried)
        {
            sheet.tried = true;
            Entry entry;
            entry.path = sheet.path;
            if (!decodePicture(entry, sheet.image, 0) || sheet.image.width != sheet.width * sheet.scale ||
                sheet.image.height != sheet.height * sheet.scale)
            {
                std::fprintf(stderr, "[rg] map icons: %s is not %ux%u\n", sheet.path.c_str(),
                             sheet.width * sheet.scale, sheet.height * sheet.scale);
                sheet.image = Image{};
            }
        }
        if (sheet.image.rgba.empty())
        {
            return false;
        }
        const uint32_t f = sheet.scale;
        width = request.width * f;
        height = request.height * f;
        rgba.resize(size_t(width) * height * 4u);
        for (uint32_t y = 0; y < height; ++y)
        {
            std::memcpy(rgba.data() + size_t(y) * width * 4u,
                        sheet.image.rgba.data() +
                            (size_t(request.y * f + y) * sheet.image.width + size_t(request.x) * f) * 4u,
                        size_t(width) * 4u);
        }
        return true;
    }
    return false;
}

void scan()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_scanned)
    {
        return;
    }
    g_scanned = true;
    std::error_code error;
    auto load = [](const std::filesystem::path &path) {
        if (std::filesystem::is_directory(path))
        {
            loadFolder(path);
        }
        else if (lowerCase(path.extension().string()) == ".zip")
        {
            loadZip(path);
        }
    };
    if (const char *one = std::getenv("RG_TEXTURE_PACK"); one && *one)
    {
        load(one);
    }
    else
    {
        // A PCSX2 pack where PCSX2 keeps it (Documents\PCSX2\textures\<serial>\
        // replacements), the European release's and this one's: read first, so a
        // copy in textures/packs is over it. Nothing to copy for a player who has one.
        if (const char *home = std::getenv("USERPROFILE"); home && *home)
        {
            for (const char *serial : {"SCES-54552", "SCUS-97490"})
            {
                const std::filesystem::path pcsx2 =
                    std::filesystem::path(home) / "Documents" / "PCSX2" / "textures" / serial / "replacements";
                if (std::filesystem::is_directory(pcsx2, error))
                {
                    // Its old name stays its id, the settings file's key; players see
                    // only "Texture pack".
                    const size_t before = g_packs.size();
                    loadFolder(pcsx2, std::string("PCSX2 pack (") + serial + ")");
                    if (g_packs.size() > before)
                    {
                        g_packs.back().name = std::string("Texture pack (") + serial + ")";
                    }
                }
            }
        }
        loadSheets("textures/map-icons");
        if (std::filesystem::is_directory("textures/hd", error))
        {
            loadFolder("textures/hd");
        }
        std::vector<std::filesystem::path> items;
        for (const auto &item : std::filesystem::directory_iterator("textures/packs", error))
        {
            items.push_back(item.path());
        }
        std::sort(items.begin(), items.end());
        for (const auto &item : items)
        {
            load(item);
        }
    }
    // A key of its own for each, for the settings file.
    std::unordered_set<std::string> used;
    for (Pack &pack : g_packs)
    {
        const std::string base = settingsKey(pack.id);
        pack.key = base;
        for (int n = 2; !used.insert(pack.key).second; ++n)
        {
            pack.key = base + "_" + std::to_string(n);
        }
    }
}

// With g_mutex held. Changes what the lookups answer, so what was read is
// let go (the backend's kept answers are, through refresh()).
void rebuild()
{
    auto merged = std::make_shared<Merged>();
    bool whole = false;
    for (const Pack &pack : g_packs)
    {
        if (!pack.enabled)
        {
            continue;
        }
        whole = whole || pack.wholes != 0u;
        for (const auto &item : pack.exact)
        {
            merged->exact[item.first] = item.second;
            merged->ignored.erase(item.first);
        }
        for (const auto &item : pack.wildcard)
        {
            merged->wildcard[item.first] = item.second;
        }
        for (const auto &item : pack.byPalette)
        {
            auto &list = merged->byPalette[item.first];
            list.insert(list.end(), item.second.begin(), item.second.end());
        }
        for (const auto &item : pack.byShape)
        {
            auto &list = merged->byShape[item.first];
            list.insert(list.end(), item.second.begin(), item.second.end());
        }
        for (const uint64_t key : pack.ignore)
        {
            merged->exact.erase(key);
            merged->ignored.insert(key);
        }
        for (const uint64_t key : pack.ignoreWildcard)
        {
            merged->wildcard.erase(key);
        }
    }
    g_anyPicture.store(!merged->exact.empty() || !merged->wildcard.empty(), std::memory_order_relaxed);
    g_anyWhole.store(whole, std::memory_order_relaxed);
    g_merged = std::move(merged);
    ++g_generation;
    g_queue.clear();
    g_asked.clear();
    g_ready.clear();
    g_lookQueue.clear();
    g_looked.clear();
    g_looking.clear();
}

const Entry *findEntry(const Merged &merged, const dq8::gfx::RegionRequest &request, uint64_t key)
{
    if (merged.ignored.count(key))
    {
        return nullptr;
    }
    if (const auto exact = merged.exact.find(key); exact != merged.exact.end())
    {
        return &exact->second;
    }
    if (request.exactPalette)
    {
        return nullptr;
    }
    const auto any = merged.wildcard.find(regionKey(request.texels, 0u, request.width, request.height));
    return any != merged.wildcard.end() ? &any->second : nullptr;
}

// A BC file's blocks as they are, when the GPU samples that format, the
// alpha is the GS's already and the size is whole blocks.
bool keepBlocks(const std::vector<uint8_t> &bytes, int blockFormats, Image &image)
{
    dds::Header header;
    if (dds::parse(bytes.data(), bytes.size(), header))
    {
        return false;
    }
    int flag = 0;
    switch (header.kind)
    {
    case dds::Kind::Bc1: flag = dq8::gfx::kRegionBc1; break;
    case dds::Kind::Bc2: flag = dq8::gfx::kRegionBc2; break;
    case dds::Kind::Bc3: flag = dq8::gfx::kRegionBc3; break;
    case dds::Kind::Bc7: flag = dq8::gfx::kRegionBc7; break;
    default: return false;
    }
    if (!(blockFormats & flag) || header.width % 4u || header.height % 4u || header.width > kLargestPicture ||
        header.height > kLargestPicture || dds::blocks(bytes.data(), bytes.size(), header, image.rgba))
    {
        return false;
    }
    image.width = header.width;
    image.height = header.height;
    image.blocks = flag;
    return true;
}

bool decodePicture(const Entry &entry, Image &image, int blockFormats)
{
    std::vector<uint8_t> bytes;
    if (entry.zip)
    {
        if (!entry.zip->read(entry.path, bytes))
        {
            return false;
        }
    }
    else
    {
        std::ifstream file(entry.path, std::ios::binary);
        if (!file)
        {
            return false;
        }
        bytes.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }
    if (hasExtension(entry.path, ".dds"))
    {
        if (entry.rawAlpha && blockFormats && !g_decodeAll && keepBlocks(bytes, blockFormats, image))
        {
            return true;
        }
        if (const char *error = dds::decode(bytes.data(), bytes.size(), image.width, image.height, image.rgba))
        {
            std::fprintf(stderr, "[rg] texture pack: %s: %s\n", entry.path.c_str(), error);
            return false;
        }
    }
    else
    {
        int w = 0, h = 0, channels = 0;
        unsigned char *pixels =
            stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &channels, 4);
        if (!pixels)
        {
            return false;
        }
        image.width = static_cast<uint32_t>(w);
        image.height = static_cast<uint32_t>(h);
        image.rgba.assign(pixels, pixels + size_t(w) * h * 4u);
        stbi_image_free(pixels);
    }
    if (image.width > kLargestPicture || image.height > kLargestPicture)
    {
        return false;
    }
    // A picture's alpha is 0 to 255, the GS's opaque is 0x80 (the collected
    // files were written doubled, so a pack made from them comes back right);
    // a pack that says "alpha": "ps2" has the GS's already.
    if (!entry.rawAlpha)
    {
        for (size_t index = 3u; index < image.rgba.size(); index += 4u)
        {
            image.rgba[index] = static_cast<uint8_t>((image.rgba[index] + 1u) / 2u);
        }
    }
    return true;
}

void reader()
{
    for (;;)
    {
        Pending job;
        {
            std::unique_lock<std::mutex> lock(g_mutex);
            g_wake.wait(lock, [] { return !g_queue.empty(); });
            job = std::move(g_queue.front());
            g_queue.pop_front();
        }
        Image image;
        if (!decodePicture(job.entry, image, job.blockFormats))
        {
            std::fprintf(stderr, "[rg] larger 2D art: cannot read %s\n", job.entry.path.c_str());
            image = Image{};
        }
        image.nearest = job.entry.nearest;
        std::lock_guard<std::mutex> lock(g_mutex);
        // Not for a pack that has been switched since.
        if (job.generation == g_generation)
        {
            g_ready[job.key] = std::move(image);
        }
    }
}

// A PCSX2 pack names a texture by the hash of all of its TW x TH texels: past
// the art, whatever else lay in that memory then. Rogue Galaxy's menu frames sit
// in such textures, so the pack has several pictures of one (the same art, other
// junk), and the junk here differs from all of them. Each picture of the same
// palette and size is shrunk to the texture's size and compared with the game's
// texels where the draw shows them; the closest, when near enough, is the one.
// The texture's own pictures shrunk back are cached: a shape's list is compared
// again for each texture of that shape.
std::unordered_map<std::string, std::vector<uint8_t>> g_shrunk;

const std::vector<uint8_t> *shrunk(const Entry &entry, uint32_t width, uint32_t height)
{
    const std::string id = entry.path + "@" + std::to_string(width) + "x" + std::to_string(height);
    if (const auto found = g_shrunk.find(id); found != g_shrunk.end())
    {
        return found->second.empty() ? nullptr : &found->second;
    }
    // At most 192 MB kept; past that each is made again when asked.
    static size_t kept = 0u;
    static std::vector<uint8_t> scratch;
    const size_t bytes = size_t(width) * height * 4u;
    std::vector<uint8_t> &out = kept + bytes <= (192u << 20u) ? g_shrunk[id] : scratch;
    if (&out != &scratch)
    {
        kept += bytes;
    }
    Image image;
    if (!decodePicture(entry, image, 0) || image.width % width || image.height % height ||
        image.width / width != image.height / height || image.width < width)
    {
        return nullptr;
    }
    const uint32_t f = image.width / width;
    out.resize(size_t(width) * height * 4u);
    for (uint32_t y = 0; y < height; ++y)
    {
        for (uint32_t x = 0; x < width; ++x)
        {
            uint32_t acc[4] = {0u, 0u, 0u, 0u};
            for (uint32_t dy = 0; dy < f; ++dy)
            {
                const uint8_t *row = image.rgba.data() + (size_t(y * f + dy) * image.width + size_t(x) * f) * 4u;
                for (uint32_t dx = 0; dx < f * 4u; ++dx)
                {
                    acc[dx & 3u] += row[dx];
                }
            }
            for (int k = 0; k < 4; ++k)
            {
                out[(size_t(y) * width + x) * 4u + k] = static_cast<uint8_t>((acc[k] + f * f / 2u) / (f * f));
            }
        }
    }
    return &out;
}

struct LookResult
{
    double best = 1e9, bestOff = 1.0, second = 1e9;
    size_t index = SIZE_MAX, compared = 0u;
};

LookResult compare(const LookJob &job, const std::vector<Entry> &list, size_t most)
{
    LookResult r;
    for (size_t c = 0; c < list.size() && c < most; ++c)
    {
        const std::vector<uint8_t> *theirs = shrunk(list[c], job.width, job.height);
        if (!theirs)
        {
            continue;
        }
        double sum = 0.0;
        size_t count = 0u, off = 0u;
        for (uint32_t y = job.y0; y < job.y1; ++y)
        {
            for (uint32_t x = job.x0; x < job.x1; ++x)
            {
                const size_t at = (size_t(y) * job.width + x) * 4u;
                const uint8_t *ours = job.pixels.data() + at;
                const uint8_t *their = theirs->data() + at;
                double d = std::fabs(double(their[3]) - ours[3]) * 2.0;
                if (std::max(their[3], ours[3]) > 8u)
                {
                    for (int k = 0; k < 3; ++k)
                    {
                        d += std::fabs(double(their[k]) - ours[k]);
                    }
                }
                sum += d;
                off += d > 96.0 ? 1u : 0u;
                ++count;
            }
        }
        if (count == 0u)
        {
            continue;
        }
        ++r.compared;
        const double score = sum / count;
        if (score < r.best)
        {
            r.second = r.best;
            r.best = score;
            r.bestOff = double(off) / count;
            r.index = c;
        }
        else
        {
            r.second = std::min(r.second, score);
        }
    }
    return r;
}

// A PCSX2 pack names a texture by the hash of all of its TW x TH texels: past
// the art, whatever else lay in that memory then. Rogue Galaxy's menu frames sit
// in such textures, so the pack has several pictures of one (the same art, other
// junk), and the junk here differs from all of them; and the pack was made from
// the PAL release, some of whose palettes differ from the USA one's. Each picture
// of the same palette and size, else of the same format and size, is shrunk to
// the texture's size and compared with the game's texels where the draw shows
// them; the closest, when near enough (and, among other palettes', clearly the
// closest), is the one.
void looker()
{
    for (;;)
    {
        LookJob job;
        {
            std::unique_lock<std::mutex> lock(g_mutex);
            g_lookWake.wait(lock, [] { return !g_lookQueue.empty(); });
            job = std::move(g_lookQueue.front());
            g_lookQueue.pop_front();
        }
        const Entry *found = nullptr;
        LookResult r = compare(job, job.candidates, 64u);
        // Few texels far off: a picture of other art has many.
        if (r.index != SIZE_MAX && r.best < 16.0 && r.bestOff < 0.02)
        {
            found = &job.candidates[r.index];
        }
        const char *stage = "palette";
        // Only a short list: most USA textures of other palettes have no PAL
        // counterpart, and a long list is a lot of reading for little.
        if (!found && job.candidates.empty() && !job.shaped.empty() && job.shaped.size() <= 32u)
        {
            stage = "shape";
            r = compare(job, job.shaped, 32u);
            if (r.index != SIZE_MAX && r.best < 12.0 && r.bestOff < 0.01 && r.best < r.second * 0.7)
            {
                found = &job.shaped[r.index];
            }
        }
        if (g_lookLog)
        {
            std::fprintf(stderr,
                         "[pack] by look (%s): %016llx %ux%u shown %u,%u-%u,%u: %zu compared, best %.1f (far off "
                         "%.3f, next %.1f)%s%s\n",
                         stage, static_cast<unsigned long long>(job.key), job.width, job.height, job.x0, job.y0,
                         job.x1, job.y1, r.compared, r.best, r.bestOff, r.second, found ? " -> " : " (none)",
                         found ? found->path.c_str() : "");
        }
        std::lock_guard<std::mutex> lock(g_mutex);
        if (job.generation == g_generation)
        {
            g_looked[job.key] = found ? std::optional<Entry>(*found) : std::nullopt;
            // Only this pack's: an older pack's job must not drop the new one's marker.
            g_looking.erase(job.key);
        }
    }
}

// Collecting: each new region is written once, on a thread of its own.
std::string g_dumpDirectory;
struct Dump
{
    std::string name;
    uint32_t width, height;
    std::vector<uint8_t> rgba;
};
std::mutex g_dumpMutex;
std::condition_variable g_dumpWake;
std::deque<Dump> g_dumpQueue;
std::unordered_set<std::string> g_dumped;

void writer()
{
    for (;;)
    {
        Dump dump;
        {
            std::unique_lock<std::mutex> lock(g_dumpMutex);
            g_dumpWake.wait(lock, [] { return !g_dumpQueue.empty(); });
            dump = std::move(g_dumpQueue.front());
            g_dumpQueue.pop_front();
        }
        // Alpha doubled, so the GS's 0x80 is opaque.
        for (size_t index = 3u; index < dump.rgba.size(); index += 4u)
        {
            dump.rgba[index] = static_cast<uint8_t>(std::min(255u, dump.rgba[index] * 2u));
        }
        const std::string path = g_dumpDirectory + "/" + dump.name;
        stbi_write_png(path.c_str(), static_cast<int>(dump.width), static_cast<int>(dump.height), 4,
                       dump.rgba.data(), static_cast<int>(dump.width * 4u));
    }
}

void collect(const dq8::gfx::RegionRequest &request)
{
    std::string name = collectedName(request);
    std::lock_guard<std::mutex> lock(g_dumpMutex);
    if (!g_dumped.insert(name).second)
    {
        return;
    }
    Dump dump{std::move(name), request.width, request.height, {}};
    // The whole region: another draw of it may show the texels this one does not.
    const uint8_t *whole = request.full ? request.full : request.rgba;
    dump.rgba.assign(whole, whole + size_t(request.width) * request.height * 4u);
    g_dumpQueue.push_back(std::move(dump));
    g_dumpWake.notify_one();
}

// The makers asked before the packs, in order (addFirstSource): added before
// the game runs, read on the renderer's thread.
struct FirstSource
{
    dq8::gfx::RegionLookup lookup;
    dq8::gfx::RegionPalettes palettes;
    // A pack's picture of the region goes before this maker's.
    bool yields = false;
};
std::vector<FirstSource> g_firstSources;
// The makers asked after the packs (install's `next`: the prompts, the map's
// icons, Sharp Letters). Set before the game runs.
dq8::gfx::RegionLookup g_next;
dq8::gfx::RegionPalettes g_nextPalettes;
std::atomic<uint64_t> g_refreshes{1u}; // refresh()'s count

// Whether the backend should hash the regions drawn with a palette at all.
bool wanted(uint64_t clut)
{
    if (!g_dumpDirectory.empty() || g_anyPicture.load(std::memory_order_relaxed))
    {
        return true;
    }
    for (const FirstSource &source : g_firstSources)
    {
        if (source.palettes && source.palettes(clut))
        {
            return true;
        }
    }
    return false;
}

int lookup(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba)
{
    if (request.whole)
    {
        // The texture's own palette first, else any one of its texels' pictures.
        const uint64_t key = regionKey(request.texels, request.clut, request.width, request.height);
        std::lock_guard<std::mutex> lock(g_mutex);
        const Entry *found = findEntry(*g_merged, request, key);
        if (!found && request.clut && request.pixels && !g_merged->ignored.count(key))
        {
            if (g_looking.count(key))
            {
                return dq8::gfx::kRegionPending;
            }
            if (const auto looked = g_looked.find(key); looked != g_looked.end())
            {
                found = looked->second ? &*looked->second : nullptr;
            }
            else if (const auto candidates = g_merged->byPalette.find(regionKey(0u, request.clut, request.width,
                                                                               request.height)),
                     shaped = g_merged->byShape.find(shapeKey(request.psm, request.width, request.height));
                     (candidates != g_merged->byPalette.end() || shaped != g_merged->byShape.end()) &&
                     request.shownX1 > request.shownX0 && request.shownY1 > request.shownY0 &&
                     (request.shownX1 - request.shownX0) * (request.shownY1 - request.shownY0) >= 64u)
            {
                LookJob job{key,
                            g_generation,
                            candidates != g_merged->byPalette.end() ? candidates->second : std::vector<Entry>{},
                            shaped != g_merged->byShape.end() ? shaped->second : std::vector<Entry>{},
                            {},
                            request.width,
                            request.height,
                            request.shownX0,
                            request.shownY0,
                            request.shownX1,
                            request.shownY1};
                request.pixels(job.pixels);
                g_looking.insert(key);
                g_lookQueue.push_back(std::move(job));
                g_lookWake.notify_one();
                return dq8::gfx::kRegionPending;
            }
        }
        if (!found)
        {
            return dq8::gfx::kRegionNone;
        }
        if (const auto ready = g_ready.find(key); ready != g_ready.end())
        {
            Image image = std::move(ready->second);
            g_ready.erase(ready);
            g_asked.erase(key);
            if (image.rgba.empty())
            {
                return dq8::gfx::kRegionNone;
            }
            width = image.width;
            height = image.height;
            rgba = std::move(image.rgba);
            return dq8::gfx::kRegionReady | (image.nearest ? dq8::gfx::kRegionNearest : 0) | image.blocks;
        }
        if (g_asked.insert(key).second)
        {
            g_queue.push_back(Pending{key, g_generation, *found, request.blockFormats});
            g_wake.notify_one();
        }
        return dq8::gfx::kRegionPending;
    }
    if (!g_dumpDirectory.empty())
    {
        collect(request);
    }
    for (const FirstSource &source : g_firstSources)
    {
        if (source.yields && !request.border && !request.shadow && source.palettes && source.palettes(request.clut))
        {
            const uint64_t key = regionKey(request.texels, request.clut, request.width, request.height);
            std::lock_guard<std::mutex> lock(g_mutex);
            if (findEntry(*g_merged, request, key))
            {
                continue;
            }
        }
        if (const int first = source.lookup(request, width, height, rgba); first != dq8::gfx::kRegionNone)
        {
            return first;
        }
    }
    if (request.border || request.shadow)
    {
        return dq8::gfx::kRegionNone;
    }
    if (g_sheetsShown.load(std::memory_order_relaxed) && !g_sheets.empty() && sheetPiece(request, width, height, rgba))
    {
        return dq8::gfx::kRegionReady;
    }
    const uint64_t key = regionKey(request.texels, request.clut, request.width, request.height);
    std::lock_guard<std::mutex> lock(g_mutex);
    const Entry *entry = findEntry(*g_merged, request, key);
    if (!entry)
    {
        return dq8::gfx::kRegionNone;
    }
    if (const auto ready = g_ready.find(key); ready != g_ready.end())
    {
        Image image = std::move(ready->second);
        g_ready.erase(ready);
        // Asked again if the GPU's copy is ever let go.
        g_asked.erase(key);
        if (image.rgba.empty())
        {
            return dq8::gfx::kRegionNone;
        }
        width = image.width;
        height = image.height;
        rgba = std::move(image.rgba);
        return image.nearest ? dq8::gfx::kRegionReady | dq8::gfx::kRegionNearest : dq8::gfx::kRegionReady;
    }
    if (g_asked.insert(key).second)
    {
        g_queue.push_back(Pending{key, g_generation, *entry});
        g_wake.notify_one();
    }
    return dq8::gfx::kRegionPending;
}

// Every maker in order: what either renderer asks.
int lookupAll(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height, std::vector<uint8_t> &rgba)
{
    const int reply = lookup(request, width, height, rgba);
    return reply != dq8::gfx::kRegionNone || request.whole || !g_next ? reply
                                                                      : g_next(request, width, height, rgba);
}

bool wantedByAny(uint64_t clut)
{
    return wanted(clut) || (g_nextPalettes && g_nextPalettes(clut));
}

} // namespace

bool installed()
{
    return g_backend != nullptr;
}

bool wantsPalette(uint64_t clut)
{
    return wantedByAny(clut);
}

bool anyWhole()
{
    return g_anyWhole.load(std::memory_order_relaxed);
}

uint64_t packsGeneration()
{
    return g_generation.load(std::memory_order_acquire);
}

int lookupRegion(const dq8::gfx::RegionRequest &request, uint32_t &width, uint32_t &height,
                 std::vector<uint8_t> &rgba)
{
    return lookupAll(request, width, height, rgba);
}

uint64_t generation()
{
    return g_refreshes.load(std::memory_order_relaxed);
}

void refresh()
{
    g_refreshes.fetch_add(1u, std::memory_order_relaxed);
    if (g_backend)
    {
        g_backend->invalidateRegionReplacements();
    }
}

std::vector<PackInfo> packs()
{
    scan();
    std::lock_guard<std::mutex> lock(g_mutex);
    std::vector<PackInfo> list;
    for (const Pack &pack : g_packs)
    {
        list.push_back({pack.key, pack.name, pack.regions, pack.enabled, pack.wholes});
    }
    return list;
}

void setMapIcons(bool on)
{
    if (g_sheetsShown.exchange(on, std::memory_order_relaxed) != on)
        refresh();
}

void setPackEnabled(const std::string &key, bool on)
{
    scan();
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        for (Pack &pack : g_packs)
        {
            if (pack.key == key && pack.enabled != on)
            {
                pack.enabled = on;
                rebuild();
                break;
            }
        }
    }
    refresh();
}

void install(dq8::gfx::SdlGpuBackend &backend, dq8::gfx::RegionLookup next, dq8::gfx::RegionPalettes nextPalettes)
{
    std::error_code error;
    if (const char *decode = std::getenv("RG_TEXTURE_PACK_DECODE"); decode && *decode == '1')
    {
        g_decodeAll = true;
    }
    if (const char *dump = std::getenv("RG_TEXTURE_DUMP"); dump && *dump)
    {
        g_dumpDirectory = dump;
        std::filesystem::create_directories(g_dumpDirectory, error);
        // Files already there count as written.
        for (const auto &file : std::filesystem::directory_iterator(g_dumpDirectory, error))
        {
            g_dumped.insert(file.path().filename().string());
        }
        std::thread(writer).detach();
        std::printf("[rg] texture regions collected into %s\n", dump);
    }

    scan();
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        rebuild();
        for (const Pack &pack : g_packs)
        {
            std::printf("[rg] texture pack %s (%zu regions)%s\n", pack.name.c_str(), pack.regions,
                        pack.enabled ? "" : ", off");
        }
    }
    std::thread(reader).detach();
    g_lookLog = std::getenv("RG_PACK_LOOK_LOG") != nullptr;
    std::thread(looker).detach();
    g_backend = &backend;
    g_next = std::move(next);
    g_nextPalettes = std::move(nextPalettes);
    backend.setRegionReplacements(&lookupAll, &wantedByAny);
    backend.setRegionReplacementsEnabled(true);
}

void addFirstSource(dq8::gfx::RegionLookup lookup, dq8::gfx::RegionPalettes palettes, bool ahead, bool yields)
{
    g_firstSources.insert(ahead ? g_firstSources.begin() : g_firstSources.end(),
                          FirstSource{std::move(lookup), std::move(palettes), yields});
    refresh();
}

} // namespace rg::texturePack
