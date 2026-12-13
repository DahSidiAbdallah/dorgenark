#include "bounty_hints.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "bestiary.h"
#include "game_call.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "scene_timing.h"

namespace rg::bountyhints
{
namespace
{

// The Hunting Record's rows: MenuCatalogBountyRowsFill(page) writes six, each label by
// HunterBountyFormatLabel(bounty, text) into a text of its own, 40 bytes a row. A bounty:
// its monster at +8, its bits at +0x1C (8: done). MenuCatalogCursorUpdate(page) runs each
// frame the Battle Recorder is up.
constexpr uint32_t kRowsFill = 0x0035CFE0u, kFormatLabel = 0x003FDAF0u, kCursorUpdate = 0x0035EB10u;
constexpr uint32_t kRowTexts = 0x004E8E50u, kRowTextBytes = 40u, kRows = 6u;
constexpr uint32_t kBountyMonster = 8u, kBountyBits = 0x1Cu, kBountyDone = 8u;

// The page: its widgets, its cursor grids and the tab it shows (1: the Hunting Record).
constexpr uint32_t kPageList = 0x274u, kPageGrids = 0x278u, kPageTab = 0x284u;
constexpr uint32_t kFindGrid = 0x0028EA40u, kRowGrid = 0x24u, kGridRow = 0x16u;
// A list is nodes of {widget, previous, next}, drawn in order. A widget: its id and its
// parent's, position, flags (bit 0 hidden), sprites of 0x20 bytes and texts of 0x10, both
// ended by an x of -1, then the links to its relatives.
constexpr uint32_t kNodeBack = 4u, kNodeNext = 8u, kNodeBytes = 0xCu, kWidgetBytes = 0x94u;
[[maybe_unused]] constexpr uint32_t kWidgetPos = 0x14u;
constexpr uint32_t kWidgetParentId = 2u, kWidgetFlags = 0x1Cu, kWidgetSprites = 0x20u,
                   kWidgetTexts = 0x28u, kWidgetParent = 0x84u, kWidgetLinks = 0x88u;
constexpr uint32_t kAppendChild = 0x00290100u;
// The Quarries tab's bar at the bottom of the page, whose frame the box is a copy of; the
// Hunting Record's group, which the box joins; and the last widget drawn before the hand.
constexpr uint16_t kBarWidget = 0x1FCu, kRecordGroup = 0x1ECu, kBeforeHand = 0x20Du, kBoxWidget = 0x7E1u;
constexpr int kBarX = 16, kBarY = 324, kBarWidth = 373, kBarHeight = 37;
constexpr int kRowX = 31, kRowY = 34, kRowWidth = 337, kRowHeight = 45, kListBottom = 312;
// A line of text, its letters, and the box: as tall as the one or two rows it covers.
constexpr int kLineHeight = 22, kLetterHeight = 16, kBoxOver = 5;
// The rows' numbers are drawn over everything: those under the box step aside. Their
// widget and their texts, 4 bytes a row.
constexpr uint16_t kNumberWidget = 0x20Bu;
constexpr uint32_t kSetTextString = 0x0028F510u, kRowNumbers = 0x004E8F40u;
constexpr int kLineWidth = kRowWidth - 2 * 14;
// A text's size as UiGetWidgetTextSize takes it: TextStyleInitWithFontType(style, font),
// then FontMeasureString(style, text, &width, &height).
constexpr uint32_t kStyleInit = 0x002931C0u, kMeasure = 0x0026DAF0u, kStyle = 0x004DB150u, kFont = 2u;
constexpr uint32_t kMaxSprites = 24u, kSpriteBytes = 0x20u, kTextEntryBytes = 0x10u;
constexpr uint32_t kBoxBytes = kNodeBytes + 4u + kWidgetBytes + 0xCu + (kMaxSprites + 1u) * kSpriteBytes + 2u * kTextEntryBytes + 4u;

constexpr uint32_t kGameData = 0x004B8B30u;
// The transporters found, of every planet: a set of 256 flags, as SavePointIsActivated asks.
constexpr uint32_t kFoundFlags = 0x10u, kFlagTest = 0x003CC650u;

// A condition is run as PartyFindEncounterForKeyMaybe does: 64 values of 0x38 bytes after
// the pool's head, reset, then ScriptExecOpStream(pool, bytes, code, 0) gives the result.
constexpr uint32_t kVariantInit = 0x0036FF00u, kPoolReset = 0x003E01F0u, kExec = 0x003DFFA0u, kIsZero = 0x0036ED10u;
constexpr uint32_t kPoolBytes = 0xE10u, kPoolFirst = 8u, kVariantBytes = 0x38u, kCodeBytes = 0x100u;

// The areas as the game's transporters and map titles call them: the encounter records
// have working names ("Logan Tower: 3F"), and one area's records can be numbered as
// another's. `planet` is the file's and the game's number; `records` the start of the
// records' name, `transporters` that of the area's transporters (empty: the story's
// beginning, always known).
struct Area
{
    const char *file;
    int planet;
    const char *records, *name, *transporters;
};
constexpr Area kAreas[] = {
    {"rz", 2, "Salgin Residential Area", "Salgin Residential Area", ""},
    {"rz", 2, "Salgin", "Salgin", ""},
    {"rz", 2, "Sylvazard Desert", "Sylvazard Desert", ""},
    {"rz", 2, "Rizahna Ruins", "Ancient Ruins", "Rosa: Ancient Ruins"},
    {"rz", 2, "Labyrinth", "Labyrinth", "Rosa: Labyrinth"},
    {"rz", 2, "Kuje Desert", "Kuje Desert", "Rosa: Kuje Desert"},
    {"rz", 2, "Johannasburg", "Johannasburg", "Rosa: Johannasburg"},
    {"jr", 3, "The Dorgenark Crash", "Rhyzas Swamp", "Juraika: Rhyzas Swamp"},
    {"jr", 3, "Jungle A", "Path to Burkaqua", "Juraika: Path to Burkaqua"},
    {"jr", 3, "Jungle B", "Path to the Altar", "Juraika: Path to the Altar"},
    {"jr", 3, "Jungle C", "Path to the Ruins", "Juraika: Path to the Ruins"},
    {"jr", 3, "Leo King's Castle", "Leo King's Castle", "Juraika: Leo King's Castle"},
    {"zl", 4, "Prison", "Rosencaster Prison", "Zerard: Prison"},
    {"zl", 4, "Factory", "Starship Factory", "Zerard: Starship Factory"},
    {"zl", 4, "Logan Tower", "Gladius 1st Tower", "Zerard: Gladius Towers: 1st Tower"},
    {"zl", 4, "Gazel Tower", "Gladius 2nd Tower", "Zerard: Gladius Towers: 2nd Tower"},
    {"bd", 5, "Myna", "Myna", "Vedan: Myna"},
    {"bd", 5, "Mine", "Rockbelter Mine", "Vedan: Rockbelter Mine"},
    {"bd", 5, "Cancer King's Ruins", "Cancer King's Ruins", "Vedan: Cancer King's Ruins"},
    {"mg", 6, "Ti'atha Forest", "Ti'atha Forest", "Mariglenn: Ti'atha Forest"},
    {"mg", 6, "Gulza Sanctuary", "Gulza Sanctuary", "Mariglenn: Gulza Sanctuary"},
    {"mg", 6, "Mother's Lair", "Mother's Lair", "Mariglenn: Mother's Lair"},
    {"gs", 7, "Ghost Ship", "Ghost Ship", "Ghost Ship: "},
    {"ex", 10, "Ghost Ship EX", "Ghost Ship EX", "Ghost Ship"},
    {"ar", 21, "Nalvasa Seaway", "Nalvasa Seaway", "Alistia: Nalvasa Seaway"},
    {"ar", 21, "Alistia Ocean Laboratory", "Ocean Laboratory", "Alistia: Nalvasa Seaway"},
};
constexpr size_t kAreaCount = std::size(kAreas);

struct Encounter
{
    int area = -1; // of kAreas
    int32_t room = 0;
    std::vector<uint8_t> conditions[2];
    std::vector<int32_t> monsters;
};

struct World
{
    std::vector<Encounter> encounters;        // in the files' order
    std::vector<int32_t> transporters[kAreaCount]; // their flags
};

PS2Runtime::RecompiledFunction g_rowsFill = nullptr, g_formatLabel = nullptr, g_cursorUpdate = nullptr;
uint32_t g_memory = 0u; // a condition's pool, then its code
bool g_filling = false;
uint32_t g_rowBounty[kRows] = {};
std::string g_rowHint[kRows];
int g_coveredFrom = 0, g_coveredTo = 0; // the rows whose numbers are away
uint32_t g_box = 0u; // the box: its node, widget, sprites and text
std::map<std::string, uint32_t> g_strings;

template <typename T> T get(const uint8_t *rdram, uint32_t address)
{
    T value{};
    address &= 0x1FFFFFFFu;
    if (address >= 0x00080000u && address + sizeof(T) <= PS2_RAM_SIZE)
        std::memcpy(&value, rdram + address, sizeof(T));
    return value;
}

// A parameter file's rows, each a kind and its values (bounty_places.cpp tells the form);
// a text's value is its offset, -1 for none.
struct Row
{
    int kind = 0;
    std::vector<int32_t> values;
};
struct Table
{
    const std::vector<uint8_t> *pack = nullptr;
    size_t texts = 0u, end = 0u;
    std::vector<Row> rows;

    std::string text(int32_t offset) const
    {
        std::string out;
        for (size_t at = texts + static_cast<size_t>(std::max(offset, 0)); offset >= 0 && at < end && (*pack)[at] != 0u; ++at)
            out.push_back(static_cast<char>((*pack)[at]));
        return out;
    }
};

// The file of a pack whose name starts with `name` (a pack: 0x50-byte headers, the name,
// then at +0x40 the header's size, the file's and the way to the next).
Table tableOf(const std::vector<uint8_t> &pack, const std::string &name)
{
    Table table;
    table.pack = &pack;
    const auto word = [&](size_t at) {
        uint32_t value = 0u;
        if (at + 4u <= pack.size())
            std::memcpy(&value, pack.data() + at, 4u);
        return value;
    };
    for (size_t at = 0u; at + 0x50u <= pack.size();)
    {
        const uint32_t head = word(at + 0x40u), size = word(at + 0x44u), next = word(at + 0x48u);
        if (head == 0xFFFFFFFFu || size == 0xFFFFFFFFu)
            break;
        if (std::strncmp(reinterpret_cast<const char *>(pack.data() + at), name.c_str(), name.size()) == 0)
        {
            const size_t first = at + head;
            const uint32_t count = word(first);
            table.texts = first + word(first + 4u);
            table.end = std::min(pack.size(), table.texts + word(first + 8u));
            size_t row = first + 16u;
            for (uint32_t i = 0u; i < count && row + 4u <= table.texts && table.texts <= pack.size(); ++i)
            {
                Row out;
                out.kind = pack[row] | pack[row + 1u] << 8;
                const size_t values = pack[row + 2u];
                const size_t data = (row + 3u + (values + 3u) / 4u + 3u) & ~size_t{3};
                for (size_t v = 0u; v < values; ++v)
                    out.values.push_back(static_cast<int32_t>(word(data + v * 4u)));
                table.rows.push_back(std::move(out));
                row = data + values * 4u;
            }
            return table;
        }
        if (next == 0u)
            break;
        at += next;
    }
    return table;
}

std::vector<uint8_t> fromBase64(const std::string &text)
{
    std::vector<uint8_t> out;
    uint32_t bits = 0u;
    int have = 0;
    for (const char c : text)
    {
        static const std::string kLetters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        const size_t value = kLetters.find(c);
        if (value == std::string::npos)
            break;
        bits = bits << 6 | static_cast<uint32_t>(value);
        have += 6;
        if (have >= 8)
        {
            have -= 8;
            out.push_back(static_cast<uint8_t>(bits >> have));
        }
    }
    return out;
}

const World &world()
{
    static const World built = [] {
        World out;
        const std::vector<uint8_t> shared = rg::bestiary::readDiscFile("rc\\param\\param_2_en.pac");
        // The groups' monsters: a group's row (kind 4, its id) then one a monster (102).
        std::map<int32_t, std::vector<int32_t>> groups;
        int32_t group = -1;
        for (const Row &row : tableOf(shared, "encount_group_param").rows)
        {
            if (row.kind == 4 && !row.values.empty())
                group = row.values[0];
            else if (row.kind == 102 && !row.values.empty())
                groups[group].push_back(row.values[0]);
        }
        std::vector<std::string> done;
        for (const Area &planet : kAreas)
        {
            if (std::find(done.begin(), done.end(), planet.file) != done.end())
                continue;
            done.push_back(planet.file);
            const std::vector<uint8_t> pack =
                rg::bestiary::readDiscFile("rc\\param\\planet\\" + std::string(planet.file) + "_2_en.pac");
            std::string prefix = planet.file;
            for (char &c : prefix)
                c = static_cast<char>(c - 'a' + 'A');
            // A record: its row (kind 4: id, name), its room (200), conditions (201, 202)
            // and groups (204).
            const Table encounters = tableOf(pack, prefix + "_encount_param");
            Encounter one;
            const auto keep = [&] {
                if (one.area >= 0 && !one.monsters.empty())
                    out.encounters.push_back(one);
                one = Encounter{};
            };
            for (const Row &row : encounters.rows)
            {
                if (row.values.empty())
                    continue;
                if (row.kind == 4 && row.values.size() >= 2u)
                {
                    keep();
                    const std::string name = encounters.text(row.values[1]);
                    for (size_t i = 0u; i < kAreaCount && one.area < 0; ++i)
                        if (std::strcmp(kAreas[i].file, planet.file) == 0 && name.rfind(kAreas[i].records, 0) == 0)
                            one.area = static_cast<int>(i);
                }
                else if (row.kind == 200)
                    one.room = row.values[0];
                else if (row.kind == 201 || row.kind == 202)
                    one.conditions[row.kind - 201] = fromBase64(encounters.text(row.values[0]));
                else if (row.kind == 204)
                    for (const int32_t monster : groups[row.values[0]])
                        if (std::find(one.monsters.begin(), one.monsters.end(), monster) == one.monsters.end())
                            one.monsters.push_back(monster);
            }
            keep();
            const Table transporters = tableOf(pack, prefix + "_transp_param");
            for (const Row &row : transporters.rows)
                if (row.kind == 4 && row.values.size() >= 5u)
                    for (size_t i = 0u; i < kAreaCount; ++i)
                        if (kAreas[i].transporters[0] != '\0' && std::strcmp(kAreas[i].file, planet.file) == 0 &&
                            transporters.text(row.values[2]).rfind(kAreas[i].transporters, 0) == 0 &&
                            transporters.text(row.values[2]).find("The Dorgenark") == std::string::npos)
                            out.transporters[i].push_back(row.values[4]);
        }
        return out;
    }();
    return built;
}

bool holds(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, const std::vector<uint8_t> &code)
{
    if (code.empty() || code.size() > kCodeBytes)
        return true;
    const uint32_t pool = g_memory, at = pool + kPoolBytes;
    std::memset(rdram + (at & 0x1FFFFFFFu), 0, kCodeBytes);
    std::memcpy(rdram + (at & 0x1FFFFFFFu), code.data(), code.size());
    const uint32_t result = callGame(rdram, ctx, runtime, kExec, {pool, static_cast<uint32_t>(code.size()), at, 0u});
    return result != 0u && callGame(rdram, ctx, runtime, kIsZero, {result}) == 0u;
}

// The encounter records in force: of each room, the first whose conditions hold.
std::vector<const Encounter *> inForce(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    std::vector<const Encounter *> out;
    const uint32_t pool = g_memory;
    for (uint32_t value = pool + kPoolFirst; value + kVariantBytes <= pool + kPoolBytes; value += kVariantBytes)
        callGame(rdram, ctx, runtime, kVariantInit, {value});
    callGame(rdram, ctx, runtime, kPoolReset, {pool});
    std::map<std::vector<uint8_t>, bool> asked; // a few conditions, of many records
    const auto ask = [&](const std::vector<uint8_t> &code) {
        const auto known = asked.find(code);
        return known != asked.end() ? known->second : asked.emplace(code, holds(rdram, ctx, runtime, code)).first->second;
    };
    for (const Encounter &one : world().encounters)
        if (std::none_of(out.begin(), out.end(), [&](const Encounter *other) {
                return other->room == one.room && std::strcmp(kAreas[other->area].file, kAreas[one.area].file) == 0;
            }) &&
            ask(one.conditions[0]) && ask(one.conditions[1]))
            out.push_back(&one);
    return out;
}

bool found(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, size_t area)
{
    if (kAreas[area].transporters[0] == '\0')
        return true;
    const uint32_t flags = get<uint32_t>(rdram, kGameData + kFoundFlags);
    for (const int32_t flag : world().transporters[area])
        if ((callGame(rdram, ctx, runtime, kFlagTest, {flags, static_cast<uint32_t>(flag)}) & 0xFFu) != 0u)
            return true;
    return false;
}

int widthOf(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, const std::string &text)
{
    // The code's memory, free between conditions: the two sizes, then the text.
    const uint32_t sizes = g_memory + kPoolBytes, at = sizes + 16u;
    std::memset(rdram + (sizes & 0x1FFFFFFFu), 0, kCodeBytes);
    std::memcpy(rdram + (at & 0x1FFFFFFFu), text.c_str(), std::min<size_t>(text.size(), kCodeBytes - 17u));
    callGame(rdram, ctx, runtime, kStyleInit, {kStyle, kFont});
    callGame(rdram, ctx, runtime, kMeasure, {kStyle, at, sizes, sizes + 4u});
    return get<int32_t>(rdram, sizes);
}

// Where a monster is to be met, the areas with the most rooms of it first, in lines of the box.
std::string hint(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, int32_t monster,
                 const std::vector<const Encounter *> &encounters,
                 const std::vector<bool> &known, const char *lead = "Locations:")
{
    int rooms[kAreaCount] = {};
    for (const Encounter *one : encounters)
        if (std::find(one->monsters.begin(), one->monsters.end(), monster) != one->monsters.end())
            ++rooms[one->area];
    struct Place
    {
        std::string name;
        int rooms;
    };
    std::vector<Place> places;
    int hidden = 0;
    for (size_t i = 0u; i < kAreaCount; ++i)
    {
        if (rooms[i] != 0 && known[i])
            places.push_back({kAreas[i].name, rooms[i]});
        else if (rooms[i] != 0)
            ++hidden;
    }
    if (places.empty() && hidden == 0)
        return "";
    std::stable_sort(places.begin(), places.end(), [](const Place &a, const Place &b) {
        return a.rooms > b.rooms;
    });
    std::vector<std::string> words;
    for (const Place &one : places)
        words.push_back(one.name);
    if (hidden != 0)
        words.push_back(hidden == 1 ? "undiscovered place" : std::to_string(hidden) + " undiscovered places");
    std::string text, line = lead;
    for (size_t i = 0u; i < words.size(); ++i)
    {
        const std::string word = words[i] + (i + 1u < words.size() ? "," : "");
        if (i != 0u && widthOf(rdram, ctx, runtime, line + " " + word) > kLineWidth)
        {
            text += line + "\n";
            line = word;
        }
        else
        {
            line += " " + word;
        }
    }
    text += line;
    return text;
}

void formatLabel(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t row = (getRegU32(ctx, 5) - kRowTexts) / kRowTextBytes;
    if (g_filling && getRegU32(ctx, 5) >= kRowTexts && row < kRows)
        g_rowBounty[row] = getRegU32(ctx, 4);
    g_formatLabel(rdram, ctx, runtime);
}

void afterFill(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t)
{
    g_filling = false;
    g_coveredFrom = g_coveredTo = 0; // the game has just set the numbers
    if (g_memory == 0u)
        return;
    // Asked once for the rows filled soon after: each step of a scroll fills them again,
    // and nothing of it changes in the menu.
    static std::vector<const Encounter *> encounters;
    static std::vector<bool> known;
    static std::chrono::steady_clock::time_point askedAt;
    const auto started = std::chrono::steady_clock::now();
    if (known.empty() || started - askedAt > std::chrono::seconds(10))
    {
        askedAt = started;
        encounters = inForce(rdram, ctx, runtime);
        known.assign(kAreaCount, false);
        for (size_t i = 0u; i < kAreaCount; ++i)
            known[i] = found(rdram, ctx, runtime, i);
    }
    static const std::vector<const Encounter *> whole = [] {
        std::vector<const Encounter *> out;
        for (const Encounter &one : world().encounters)
            out.push_back(&one);
        return out;
    }();
    for (uint32_t row = 0u; row < kRows; ++row)
    {
        const uint32_t bounty = g_rowBounty[row];
        g_rowHint[row] = bounty == 0u || (get<uint8_t>(rdram, bounty + kBountyBits) & kBountyDone) != 0u
                             ? ""
                             : hint(rdram, ctx, runtime, get<int16_t>(rdram, bounty + kBountyMonster), encounters, known);
        // Met nowhere as the story stands: where its records are at other times.
        if (g_rowHint[row].empty() && bounty != 0u && (get<uint8_t>(rdram, bounty + kBountyBits) & kBountyDone) == 0u)
            g_rowHint[row] = hint(rdram, ctx, runtime, get<int16_t>(rdram, bounty + kBountyMonster), whole, known,
                                  "Not around now. Lives in:");
        if (std::getenv("RG_BOUNTY_LOG") && !g_rowHint[row].empty())
            std::fprintf(stderr, "[bounty-hints] %.40s | %d | %s\n",
                         reinterpret_cast<const char *>(rdram + kRowTexts + row * kRowTextBytes),
                         widthOf(rdram, ctx, runtime, g_rowHint[row]), g_rowHint[row].c_str());
    }
}

void rowsFill(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_memory == 0u && runtime != nullptr)
        g_memory = runtime->guestMalloc(kPoolBytes + kCodeBytes, 16u);
    std::fill(std::begin(g_rowBounty), std::end(g_rowBounty), 0u);
    g_filling = true;
    rg::hooks::callThen(g_rowsFill, rdram, ctx, runtime, &afterFill, getRegU32(ctx, 4));
}

template <typename T> void put(uint8_t *rdram, uint32_t at, T value)
{
    std::memcpy(rdram + (at & 0x1FFFFFFFu), &value, sizeof(value));
}

uint32_t nodeOf(const uint8_t *rdram, uint32_t list, uint16_t id)
{
    uint32_t node = get<uint32_t>(rdram, list);
    for (int i = 0; node != 0u && i < 4096; ++i, node = get<uint32_t>(rdram, node + kNodeNext))
    {
        const uint32_t widget = get<uint32_t>(rdram, node);
        if (widget != 0u && get<uint16_t>(rdram, widget) == id)
            return node;
    }
    return 0u;
}

// The box's widget, put in the page's list when the menu has made a new one.
uint32_t boxIn(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t list)
{
    const uint32_t before = nodeOf(rdram, list, kBeforeHand);
    if (before == 0u)
        return 0u;
    if (g_box == 0u && runtime != nullptr)
        g_box = runtime->guestCalloc(1u, kBoxBytes);
    if (g_box == 0u)
        return 0u;
    const uint32_t widget = g_box + kNodeBytes + 4u;
    if (get<uint32_t>(rdram, before + kNodeNext) == g_box)
        return widget;
    const uint32_t bar = nodeOf(rdram, list, kBarWidget), group = nodeOf(rdram, list, kRecordGroup);
    if (bar == 0u || group == 0u)
        return 0u;
    const uint32_t barWidget = get<uint32_t>(rdram, bar), groupWidget = get<uint32_t>(rdram, group);
    std::memcpy(rdram + (widget & 0x1FFFFFFFu), rdram + (barWidget & 0x1FFFFFFFu), kWidgetBytes);
    put<uint16_t>(rdram, widget, kBoxWidget);
    put<uint16_t>(rdram, widget + kWidgetParentId, kRecordGroup);
    put<uint16_t>(rdram, widget + kWidgetFlags, uint16_t(get<uint16_t>(rdram, widget + kWidgetFlags) | 1u));
    for (uint32_t link = kWidgetLinks; link < kWidgetBytes; link += 4u)
        put<uint32_t>(rdram, widget + link, 0u);
    put(rdram, widget + kWidgetParent, groupWidget);
    const uint32_t next = get<uint32_t>(rdram, before + kNodeNext);
    put(rdram, g_box, widget);
    put(rdram, g_box + kNodeBack, get<uint32_t>(rdram, next + kNodeBack) == before ? before : 0u);
    put(rdram, g_box + kNodeNext, next);
    if (next != 0u && get<uint32_t>(rdram, next + kNodeBack) == before)
        put(rdram, next + kNodeBack, g_box);
    put(rdram, before + kNodeNext, g_box);
    callGame(rdram, ctx, runtime, kAppendChild, {list, groupWidget, widget});
    return widget;
}

// The numbers of the rows first to last - 1 away, the others back.
void coverNumbers(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t list, int first, int last)
{
    if (first == g_coveredFrom && last == g_coveredTo)
        return;
    g_coveredFrom = first;
    g_coveredTo = last;
    for (int row = 0; row < int(kRows); ++row)
    {
        // The box's memory ends in zeros: an empty text.
        const uint32_t text = row >= first && row < last ? g_box + kBoxBytes - 4u : kRowNumbers + uint32_t(row) * 4u;
        callGame(rdram, ctx, runtime, kSetTextString, {list, kNumberWidget, text, uint32_t(row)});
    }
}

// Under the selected row, or over it near the list's end, like the Settings pages' box.
void placeBox(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, uint32_t page)
{
    if (get<int32_t>(rdram, page + kPageTab) != 1)
        return;
    const uint32_t list = get<uint32_t>(rdram, page + kPageList);
    const uint32_t widget = boxIn(rdram, ctx, runtime, list);
    if (widget == 0u)
        return;
    const uint32_t grid = callGame(rdram, ctx, runtime, kFindGrid, {get<uint32_t>(rdram, page + kPageGrids), kRowGrid});
    const int row = grid != 0u ? get<int16_t>(rdram, grid + kGridRow) : -1;
    const std::string text = row >= 0 && row < int(kRows) ? g_rowHint[row] : std::string();
    const uint16_t flags = uint16_t(get<uint16_t>(rdram, widget + kWidgetFlags) & ~1u);
    // A string of its own for each hint: the game keeps a string's laid-out letters by its
    // address (settings_pages.cpp).
    uint32_t string = 0u;
    if (!text.empty())
    {
        uint32_t &kept = g_strings[text];
        if (kept == 0u && runtime != nullptr && (kept = runtime->guestCalloc(1u, uint32_t(text.size() + 1u))) != 0u)
            std::memcpy(rdram + (kept & 0x1FFFFFFFu), text.c_str(), text.size() + 1u);
        string = kept;
    }
    put<uint16_t>(rdram, widget + kWidgetFlags, uint16_t(flags | (string == 0u ? 1u : 0u)));
    if (string == 0u)
    {
        coverNumbers(rdram, ctx, runtime, list, 0, 0);
        return;
    }
    const int lines = 1 + int(std::count(text.begin(), text.end(), '\n')), rows = (lines + 1) / 2;
    const int height = rows * kRowHeight + kBoxOver;
    const int under = kRowY + (row + 1) * kRowHeight - 4;
    const bool below = under + height <= kListBottom;
    const int top = below ? under : kRowY + row * kRowHeight - height;
    coverNumbers(rdram, ctx, runtime, list, below ? row + 1 : row - rows, below ? row + 1 + rows : row);
    // The bar's pieces, the right ones moved and the middle ones stretched to the box's size.
    const uint32_t bar = nodeOf(rdram, list, kBarWidget);
    const uint32_t from = bar != 0u ? get<uint32_t>(rdram, get<uint32_t>(rdram, bar) + kWidgetSprites) : 0u;
    const uint32_t sprites = widget + kWidgetBytes + 0xCu, texts = sprites + (kMaxSprites + 1u) * kSpriteBytes;
    uint32_t count = 0u;
    for (; from != 0u && count < kMaxSprites && get<int16_t>(rdram, from + count * kSpriteBytes) != -1; ++count)
    {
        const uint32_t to = sprites + count * kSpriteBytes;
        std::memcpy(rdram + (to & 0x1FFFFFFFu), rdram + ((from + count * kSpriteBytes) & 0x1FFFFFFFu), kSpriteBytes);
        int16_t at[4];
        std::memcpy(at, rdram + (to & 0x1FFFFFFFu), sizeof(at));
        const int wider = kRowWidth - kBarWidth, taller = height - kBarHeight;
        at[2] = int16_t(at[2] + (at[2] > kBarWidth / 2 ? wider : 0));
        at[3] = int16_t(at[3] + (at[3] == 16 ? 0 : taller));
        at[0] = int16_t(at[0] - kBarX + kRowX + (at[0] > kBarX + kBarWidth / 2 ? wider : 0));
        at[1] = int16_t(at[1] - kBarY + top + (at[1] >= kBarY + kBarHeight - 16 ? taller : 0));
        std::memcpy(rdram + (to & 0x1FFFFFFFu), at, sizeof(at));
    }
    put<int16_t>(rdram, sprites + count * kSpriteBytes, -1);
    put<int16_t>(rdram, texts, int16_t(kRowX + 15));
    put<int16_t>(rdram, texts + 2u, int16_t(top + (height - (lines - 1) * kLineHeight - kLetterHeight) / 2));
    put(rdram, texts + 4u, string);
    put<uint32_t>(rdram, texts + 8u, 0x00020000u);
    put<uint32_t>(rdram, texts + 0xCu, 0xFF303030u);
    put<int16_t>(rdram, texts + kTextEntryBytes, -1);
    put(rdram, widget + kWidgetSprites, sprites);
    put(rdram, widget + kWidgetTexts, texts);
}

void cursorUpdate(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    placeBox(rdram, ctx, runtime, getRegU32(ctx, 4));
    g_cursorUpdate(rdram, ctx, runtime);
}

} // namespace

void install(PS2Runtime &runtime)
{
    if (!rg::timing::hookFunction(runtime, kFormatLabel, &formatLabel, g_formatLabel) ||
        !rg::timing::hookFunction(runtime, kRowsFill, &rowsFill, g_rowsFill) ||
        !rg::timing::hookFunction(runtime, kCursorUpdate, &cursorUpdate, g_cursorUpdate))
        std::fprintf(stderr, "[bounty-hints] the Hunting Record was not found: no places on it\n");
}

} // namespace rg::bountyhints
