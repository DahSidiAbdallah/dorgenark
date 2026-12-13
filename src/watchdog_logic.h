#pragma once

// The play-time watchdog's checks, on the game's memory and plain numbers alone: no game
// calls, no files, no clock. tests/ runs them on a fake memory; watchdog.cpp is the game's
// side (when to check, what is going on in the game, the report file).
//
// Every check here is meant to stay quiet in a healthy game: a thing reported is a rule of
// the game's own data that was broken for a while, not a guess. Things in the middle of
// changing are left alone by Confirm (a problem counts once it has been seen in several
// checks over some seconds) and by the stutter detector (only a stutter in calm play).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rg::watchdog::logic
{

// The PS2's main memory, as the framework's PS2_RAM_SIZE.
constexpr uint32_t kRamSize = 32u * 1024u * 1024u;

template <typename T>
inline bool read(const uint8_t *rdram, uint32_t address, T &out)
{
    address &= 0x1FFFFFFFu;
    if (address == 0u || address + sizeof(T) > kRamSize)
    {
        return false;
    }
    std::memcpy(&out, rdram + address, sizeof(T));
    return true;
}

// ---- The party's items -------------------------------------------------------------------
//
// As revelation_storage_logic.h and factory_autobuild.cpp read them: game data +0x18 the
// party, its +0x168 the item pool (elements, stride, size, in-use bits). A stack's place is
// its +6, its flags +0xA (bit 2: set aside, as the Factory's count skips them), its item
// +0x10, its count +0x14. An item's kind is its +2, its name text at +0xC. The bag's places
// run from the word at 0x465A08 to the word at 0x465A10, the storage's from 0x465A38 to
// 0x465A40 (the bigger bag option moves them: read each time). An item without a stack
// limit of its own is held to the word at 0x465B60 (99).
constexpr uint32_t kGameData = 0x004B8B30u;
constexpr uint32_t kGameDataParty = 0x18u;
constexpr uint32_t kPartyPlanet = 0x4u;
constexpr uint32_t kPartyLocation = 0x24u;
constexpr uint32_t kPartyMoney = 0x160u;
constexpr uint32_t kPartyPool = 0x168u;
constexpr uint32_t kPoolElements = 0x8u;
constexpr uint32_t kPoolStride = 0x10u;
constexpr uint32_t kPoolSize = 0x14u;
constexpr uint32_t kPoolUsed = 0x20u;
constexpr uint32_t kBagFirst = 0x00465A08u;
constexpr uint32_t kBagLast = 0x00465A10u;
constexpr uint32_t kStorageFirst = 0x00465A38u;
constexpr uint32_t kStorageLast = 0x00465A40u;
constexpr uint32_t kDefaultStackLimit = 0x00465B60u;
constexpr uint32_t kMoneyLimit = 0x004659E0u;
constexpr uint32_t kStackPlace = 0x6u;
constexpr uint32_t kStackFlags = 0xAu;
constexpr uint8_t kStackAside = 0x2u;
constexpr uint32_t kStackItem = 0x10u;
constexpr uint32_t kStackCount = 0x14u;
constexpr uint32_t kItemKind = 0x2u;
constexpr uint32_t kItemName = 0xCu;
// The pool has 726 stacks (766 with the bigger bag); more than this is not a pool.
constexpr uint32_t kMostStacks = 4096u;
constexpr int32_t kBagPageSquares = 40;

// The kinds whose stacks always hold a count of 1 or more in the bag: recovery items,
// battle items, materials, foods and bait (items_menu.cpp's kinds). Weapons and the other
// kinds that don't stack are left out: what their count holds is not known.
inline bool countedKind(int8_t kind)
{
    return kind == 4 || kind == 5 || kind == 11 || kind == 21;
}

struct Pool
{
    uint32_t elements = 0u, stride = 0u, size = 0u, used = 0u;
};

// The party's item pool, when a game is loaded and it looks like one.
inline bool pool(const uint8_t *rdram, Pool &out)
{
    uint32_t party = 0u, at = 0u;
    if (!read(rdram, kGameData + kGameDataParty, party) || !read(rdram, party + kPartyPool, at) ||
        !read(rdram, at + kPoolElements, out.elements) || !read(rdram, at + kPoolStride, out.stride) ||
        !read(rdram, at + kPoolSize, out.size) || !read(rdram, at + kPoolUsed, out.used))
    {
        return false;
    }
    return out.elements != 0u && out.used != 0u && out.size != 0u && out.size <= kMostStacks &&
           out.stride >= kStackCount + 2u && out.stride <= 0x100u;
}

struct Range
{
    int32_t first = 0, last = -1;
    bool has(int32_t place) const
    {
        return place >= first && place <= last;
    }
};

inline bool range(const uint8_t *rdram, uint32_t firstAt, uint32_t lastAt, Range &out)
{
    return read(rdram, firstAt, out.first) && read(rdram, lastAt, out.last) && out.first >= 0 &&
           out.last >= out.first && out.last - out.first < 2000;
}

struct ItemProblem
{
    enum class Kind
    {
        SharedPlace, // two stacks at one place
        BadCount,    // a counted kind's stack below 1 or over its limit
    };
    Kind kind = Kind::SharedPlace;
    bool inBag = true;   // the place is the bag's (else the storage's)
    int32_t place = 0;   // the place, counted from the range's first
    uint32_t item = 0u;  // the stack's item (SharedPlace: the first stack's)
    uint32_t other = 0u; // SharedPlace: the second stack's item
    int32_t count = 0;   // BadCount: the count held
    int32_t limit = 0;   // BadCount: the most it may hold

    // The same problem gets the same key from one check to the next (Confirm).
    std::string key() const
    {
        return std::string(kind == Kind::SharedPlace ? "shared" : "count") + (inBag ? ":bag:" : ":storage:") +
               std::to_string(place) + ":" + std::to_string(item) + ":" + std::to_string(other);
    }
};

// Every broken rule of the bag and the storage now. Empty when no game is loaded.
inline std::vector<ItemProblem> scanItems(const uint8_t *rdram)
{
    std::vector<ItemProblem> out;
    Pool p;
    Range bag, storage;
    if (!pool(rdram, p) || !range(rdram, kBagFirst, kBagLast, bag))
    {
        return out;
    }
    const bool hasStorage = range(rdram, kStorageFirst, kStorageLast, storage);
    int32_t limit = 99;
    int32_t defaultLimit = 0;
    if (read(rdram, kDefaultStackLimit, defaultLimit) && defaultLimit > limit && defaultLimit < 10000)
    {
        limit = defaultLimit;
    }

    // The first stack seen at each place.
    std::map<int32_t, uint32_t> seen;
    for (uint32_t index = 0u; index < p.size; ++index)
    {
        uint32_t bits = 0u;
        if (!read(rdram, p.used + (index >> 5u) * 4u, bits) || !(bits & (1u << (index & 31u))))
        {
            continue;
        }
        const uint32_t stack = p.elements + p.stride * index;
        int16_t place = 0, count = 0;
        uint8_t flags = 0u;
        uint32_t item = 0u;
        if (!read(rdram, stack + kStackPlace, place) || !read(rdram, stack + kStackFlags, flags) ||
            !read(rdram, stack + kStackItem, item) || !read(rdram, stack + kStackCount, count) ||
            (flags & kStackAside) != 0u)
        {
            continue;
        }
        const bool inBag = bag.has(place);
        if (!inBag && !(hasStorage && storage.has(place)))
        {
            continue;
        }
        const int32_t first = inBag ? bag.first : storage.first;
        if (auto [at, added] = seen.emplace(place, item); !added)
        {
            ItemProblem problem;
            problem.kind = ItemProblem::Kind::SharedPlace;
            problem.inBag = inBag;
            problem.place = place - first;
            problem.item = at->second;
            problem.other = item;
            out.push_back(problem);
        }
        int8_t kind = -1;
        if (inBag && item != 0u && read(rdram, item + kItemKind, kind) && countedKind(kind) &&
            (count < 1 || count > limit))
        {
            ItemProblem problem;
            problem.kind = ItemProblem::Kind::BadCount;
            problem.inBag = true;
            problem.place = place - first;
            problem.item = item;
            problem.count = count;
            problem.limit = limit;
            out.push_back(problem);
        }
    }
    return out;
}

// An item's name, printable letters only, or "an item" when it has none.
inline std::string itemName(const uint8_t *rdram, uint32_t item)
{
    uint32_t text = 0u;
    std::string name;
    if (item != 0u && read(rdram, item + kItemName, text))
    {
        text &= 0x1FFFFFFFu;
        for (uint32_t at = text; text != 0u && at < kRamSize && at < text + 40u; ++at)
        {
            const char letter = static_cast<char>(rdram[at]);
            if (letter == '\0')
            {
                break;
            }
            name += (letter >= ' ' && letter <= '~') ? letter : '?';
        }
    }
    return name.empty() ? std::string("an item") : "\"" + name + "\"";
}

// "bag page 2, square 5" for a bag place, "storage square 17" for a storage one.
inline std::string placeText(bool inBag, int32_t place)
{
    if (inBag)
    {
        return "bag page " + std::to_string(place / kBagPageSquares + 1) + ", square " +
               std::to_string(place % kBagPageSquares + 1);
    }
    return "storage square " + std::to_string(place + 1);
}

// ---- Money --------------------------------------------------------------------------------
//
// The party's Zehn (party +0x160, 64 bits) between 0 and the game's limit (0x4659E0), as
// transporter_reward_logic.h reads them. Returns false when no game is loaded.
inline bool moneyOutOfRange(const uint8_t *rdram, int64_t &money, int64_t &limit)
{
    uint32_t party = 0u;
    money = 0;
    limit = 0;
    if (!read(rdram, kGameData + kGameDataParty, party) || !read(rdram, party + kPartyMoney, money) ||
        !read(rdram, kMoneyLimit, limit))
    {
        return false;
    }
    return money < 0 || (limit > 0 && money > limit);
}

// ---- Where the party is ---------------------------------------------------------------------

// The game's mode (0x4B51A0) in words: battle_hints.cpp and menu_equip.cpp name 6, 7 and 17.
constexpr uint32_t kGameMode = 0x004B51A0u;
constexpr int32_t kModeField = 6;
constexpr int32_t kModeBattle = 7;
constexpr int32_t kModeMainMenu = 17;
constexpr int32_t kModeFactory = 16;
// A transporter's warp (quick_scenes.cpp): it loads the place it goes to, so its long frames
// are a load, not a stutter.
constexpr int32_t kModeWarp = 11;

// The screens where frames should stay even: the field, a battle, the main menu, the
// Factory. On the others (a warp, a chest opening, the transporter's menu, a story scene)
// the game loads or changes what it shows, and a long frame there is no stutter (Dah's
// second report: 417 and 684 ms frames on a warp, screen 11, after screen 19).
inline bool steadyMode(int32_t mode)
{
    return mode == kModeField || mode == kModeBattle || mode == kModeMainMenu || mode == kModeFactory;
}

inline std::string modeText(int32_t mode)
{
    switch (mode)
    {
    case kModeField:
        return "in the field";
    case kModeBattle:
        return "in a battle";
    case kModeMainMenu:
        return "in the main menu";
    case kModeFactory:
        return "in the Factory";
    case kModeWarp:
        return "on a transporter's warp";
    default:
        return "on game screen " + std::to_string(mode);
    }
}

struct Place
{
    int32_t mode = -1;
    int32_t planet = -1;
    int32_t area = -1;
    bool operator==(const Place &other) const
    {
        return mode == other.mode && planet == other.planet && area == other.area;
    }
    bool operator!=(const Place &other) const
    {
        return !(*this == other);
    }
};

inline Place place(const uint8_t *rdram)
{
    Place out;
    uint32_t party = 0u, location = 0u;
    int16_t planet = -1, area = -1;
    read(rdram, kGameMode, out.mode);
    if (read(rdram, kGameData + kGameDataParty, party) && party != 0u)
    {
        if (read(rdram, party + kPartyPlanet, planet))
        {
            out.planet = planet;
        }
        if (read(rdram, party + kPartyLocation, location) && read(rdram, location, area))
        {
            out.area = area;
        }
    }
    return out;
}

inline std::string placeText(const Place &at)
{
    std::string text = modeText(at.mode);
    if (at.planet >= 0)
    {
        text += ", planet " + std::to_string(at.planet);
    }
    if (at.area >= 0)
    {
        text += ", area " + std::to_string(at.area);
    }
    return text;
}

// ---- The corner map's people ---------------------------------------------------------------
//
// The corner map's people pass (square_minimap.cpp) draws one mark for each person record it
// is handed: the game's own list, then the people with an orb, then the remembered copies of
// other visits (map-marks.txt). A record is a person's 0x58 bytes: +0 who it is (an id),
// +8 its kind (2 or 4 the pointer above the head: a shop's letter; bit 2 can be lent while
// the pass draws an orb), +0x38 its place (x, y, z). One person drawn from two records shows
// as two marks: the doubled shop letter, or a mark left behind while the person walks.
constexpr uint32_t kPersonId = 0x0u;
constexpr uint32_t kPersonKind = 0x8u;
constexpr uint32_t kPersonPlace = 0x38u;
constexpr uint32_t kPersonBytes = 0x58u;

struct MapPerson
{
    uint32_t record = 0u;
    bool copy = false;   // a remembered copy (map-marks.txt), not the game's own record
    int16_t id = -1;
    int16_t kind = 0;
    float x = 0.0f, z = 0.0f;
};

inline bool mapPerson(const uint8_t *rdram, uint32_t record, bool copy, MapPerson &out)
{
    record &= 0x1FFFFFFFu;
    if (record == 0u || record + kPersonBytes > kRamSize)
    {
        return false;
    }
    out = MapPerson{};
    out.record = record;
    out.copy = copy;
    read(rdram, record + kPersonId, out.id);
    read(rdram, record + kPersonKind, out.kind);
    read(rdram, record + kPersonPlace, out.x);
    read(rdram, record + kPersonPlace + 8u, out.z);
    return std::isfinite(out.x) && std::isfinite(out.z);
}

struct DoubleMark
{
    int16_t id = -1;
    int32_t kind = 0;      // without the lent bit
    int count = 0;         // marks drawn for this person
    bool copy = false;     // one of them is a remembered copy
    float apart = 0.0f;    // the farthest two, in the game's units
    std::string key() const
    {
        return "map:" + std::to_string(id) + ":" + std::to_string(kind);
    }
};

// The people one pass drew more than once: two records or more of the same person (id and
// kind). A record drawn twice in one pass counts once (one person, one record). Id 0 is left
// out: records with it are not one person (Dah's second report: "person 0" with 3 marks, all
// the game's own, at one place).
inline std::vector<DoubleMark> doubleMarks(const std::vector<MapPerson> &pass)
{
    std::vector<uint32_t> records;
    std::map<std::pair<int32_t, int32_t>, std::vector<const MapPerson *>> byWho;
    for (const MapPerson &person : pass)
    {
        if (person.id <= 0 || std::find(records.begin(), records.end(), person.record) != records.end())
        {
            continue;
        }
        records.push_back(person.record);
        byWho[{person.id, person.kind & ~2}].push_back(&person);
    }
    std::vector<DoubleMark> out;
    for (const auto &[who, marks] : byWho)
    {
        if (marks.size() < 2u)
        {
            continue;
        }
        DoubleMark found;
        found.id = static_cast<int16_t>(who.first);
        found.kind = who.second;
        found.count = static_cast<int>(marks.size());
        for (size_t i = 0; i < marks.size(); ++i)
        {
            found.copy = found.copy || marks[i]->copy;
            for (size_t j = i + 1u; j < marks.size(); ++j)
            {
                found.apart = std::max(found.apart, std::hypot(marks[i]->x - marks[j]->x, marks[i]->z - marks[j]->z));
            }
        }
        out.push_back(found);
    }
    return out;
}

// "person 12 (a shop or a pointer above the head) has 2 marks, 35 apart".
inline std::string doubleMarkText(const DoubleMark &mark)
{
    std::string text = "person " + std::to_string(mark.id);
    if ((mark.kind & 6) != 0)
    {
        text += " (a shop or a pointer above the head)";
    }
    text += " has " + std::to_string(mark.count) + " marks on the corner map, " +
            std::to_string(static_cast<long>(mark.apart + 0.5f)) + " apart";
    if (mark.copy)
    {
        text += "; one is the copy remembered from an earlier visit";
    }
    return text;
}

// ---- Confirm: a problem counts once it has lasted --------------------------------------------
//
// Each check hands over the keys of what it found. A key is confirmed once it has been in
// `checks` checks in a row and `seconds` have gone by since it was first seen; it is told
// once a session (a problem that comes and goes would otherwise fill the report).
class Confirm
{
public:
    Confirm(int checks, double seconds) : m_checks(checks), m_seconds(seconds)
    {
    }

    std::vector<std::string> update(double now, const std::vector<std::string> &found)
    {
        std::vector<std::string> confirmed;
        std::map<std::string, Entry> kept;
        for (const std::string &key : found)
        {
            if (kept.count(key) != 0u)
            {
                continue;
            }
            Entry entry{now, 0};
            if (auto at = m_open.find(key); at != m_open.end())
            {
                entry = at->second;
            }
            ++entry.checks;
            if (entry.checks >= m_checks && now - entry.since >= m_seconds && m_told.count(key) == 0u)
            {
                m_told.insert({key, true});
                confirmed.push_back(key);
            }
            kept.emplace(key, entry);
        }
        m_open = std::move(kept);
        return confirmed;
    }

private:
    struct Entry
    {
        double since;
        int checks;
    };
    int m_checks;
    double m_seconds;
    std::map<std::string, Entry> m_open;
    std::map<std::string, bool> m_told;
};

// ---- Stutters --------------------------------------------------------------------------------
//
// The time between two of the game's frames, each with whether the game was calm then (the
// same screen, planet and area as the frame before, no loading screen, no code overlay
// loaded, the window not paused). A stutter is one long frame in calm play: at least
// kStutterMs and kTimes the usual frame (the median of the calm frames before it), with
// kBefore calm frames before it and kAfter after it. A long frame next to a change of scene
// is the game loading, and not told.
struct Stutter
{
    double ms = 0.0;     // the long frame
    double usual = 0.0;  // the frames around it
    uint64_t frame = 0u; // the long frame's number, as given to push
};

class StutterDetector
{
public:
    static constexpr double kStutterMs = 100.0;
    static constexpr double kTimes = 4.0;
    static constexpr double kCalmMs = 40.0; // calm play runs at 30 or 60 frames a second
    static constexpr size_t kBefore = 60u;
    static constexpr size_t kAfter = 30u;

    // One frame; a stutter once its kAfter calm frames are seen. `frame` numbers the frames.
    std::optional<Stutter> push(uint64_t frame, double ms, bool calm)
    {
        if (!calm)
        {
            m_recent.clear();
            m_pending.reset();
            return std::nullopt;
        }
        if (m_pending)
        {
            m_after.push_back(ms);
            if (ms >= kStutterMs)
            {
                // A second long frame soon after: the first is not alone. Keep the first
                // and give this one its own chance once these are told.
                m_pending->ms = std::max(m_pending->ms, ms);
            }
            if (m_after.size() >= kAfter)
            {
                std::optional<Stutter> told;
                if (median(m_after) <= kCalmMs)
                {
                    told = m_pending;
                }
                m_pending.reset();
                m_after.clear();
                m_recent.clear();
                return told;
            }
            return std::nullopt;
        }
        if (m_recent.size() >= kBefore && ms >= kStutterMs)
        {
            const double usual = median(m_recent);
            if (usual <= kCalmMs && ms >= usual * kTimes)
            {
                m_pending = Stutter{ms, usual, frame};
                m_after.clear();
                return std::nullopt;
            }
        }
        m_recent.push_back(ms);
        if (m_recent.size() > kBefore)
        {
            m_recent.erase(m_recent.begin());
        }
        return std::nullopt;
    }

private:
    static double median(std::vector<double> values)
    {
        if (values.empty())
        {
            return 0.0;
        }
        const size_t middle = values.size() / 2u;
        std::nth_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(middle), values.end());
        return values[middle];
    }

    std::vector<double> m_recent;
    std::vector<double> m_after;
    std::optional<Stutter> m_pending;
};

// ---- Frame-rate dips ------------------------------------------------------------------------
//
// What was on screen, for the performance entries: one of the scenes below, or the game's
// mode (kModeField and the others above) when none of them is on.
constexpr int kSceneMovie = 1001;   // a movie (scene_timing.cpp: between MovieStart and its end)
constexpr int kSceneAbility = 1002; // an ability or a special attack in battle (AbilityModeRun ran)
constexpr int kSceneStory = 1003;   // a story scene: a voice line of the event player was playing

// The scene of a frame: a movie first, then an ability, then a voice line, then the mode.
inline int sceneOf(int32_t mode, bool movie, bool ability, bool voice)
{
    if (movie)
    {
        return kSceneMovie;
    }
    if (ability)
    {
        return kSceneAbility;
    }
    if (voice)
    {
        return kSceneStory;
    }
    return mode;
}

inline std::string sceneText(int scene)
{
    switch (scene)
    {
    case kSceneMovie:
        return "a movie";
    case kSceneAbility:
        return "an ability or special attack in battle";
    case kSceneStory:
        return "a story scene (a voice line was playing)";
    case kModeField:
        return "the field";
    case kModeBattle:
        return "a battle";
    case kModeMainMenu:
        return "the main menu";
    case kModeFactory:
        return "the Factory";
    case kModeWarp:
        return "a transporter's warp";
    default:
        return "game screen " + std::to_string(scene);
    }
}

// One vblank of the console (NTSC), the unit the game's frames are paced in.
constexpr double kVblankMs = 1000.0 / 59.94;

// "41 fps" for 24.4 ms.
inline std::string fpsText(double ms)
{
    return std::to_string(ms > 0.0 ? static_cast<long>(1000.0 / ms + 0.5) : 0L) + " fps";
}

struct Dip
{
    uint64_t firstFrame = 0u; // as given to push
    size_t frames = 0u;
    double seconds = 0.0;   // the frames' time added up
    double averageMs = 0.0; // a frame's time on average
    double worstMs = 0.0;   // the longest frame
    double aimMs = 0.0;     // what the game aims at (one or two vblanks), on average
    int scene = -1;         // the scene most of its frames were in
    std::vector<int> others; // other scenes it took in, in the order seen
};

// A frame rate that stays low for a while, not one long frame: the frames of the last
// kWindow, their longest kTrim left out, take on average kStart times what the game aims at
// (one vblank a frame in the 60 fps mode, two in a movie, the Factory or the 30 fps mode),
// that is below 80% of the frame rate it aims at; it ends once they are back under kEnd
// times (above about 90%). Told when it lasted kLeast seconds. Frames the caller cannot
// measure (paused, loading) are left out and change nothing.
class DipDetector
{
public:
    static constexpr size_t kWindow = 30u;
    static constexpr size_t kTrim = 3u;
    static constexpr double kStart = 1.25;
    static constexpr double kEnd = 1.10;
    static constexpr double kLeast = 2.0;

    std::optional<Dip> push(uint64_t frame, double ms, double aimMs, int scene)
    {
        if (!(ms > 0.0) || !(aimMs > 0.0) || !std::isfinite(ms))
        {
            return std::nullopt;
        }
        m_window.push_back({frame, ms, aimMs, scene});
        if (m_window.size() > kWindow)
        {
            m_window.erase(m_window.begin());
        }
        if (m_open)
        {
            take(m_window.back());
            if (trimmedRatio() < kEnd)
            {
                return close();
            }
            return std::nullopt;
        }
        if (m_window.size() >= kWindow && trimmedRatio() >= kStart)
        {
            m_open = true;
            m_dip = Dip{};
            m_scenes.clear();
            m_tail.clear();
            m_aimSum = 0.0;
            // From the first slow frame of the window on.
            bool slow = false;
            for (const Frame &each : m_window)
            {
                slow = slow || each.ms >= each.aimMs * kEnd;
                if (slow)
                {
                    if (m_dip.frames == 0u)
                    {
                        m_dip.firstFrame = each.frame;
                    }
                    take(each);
                }
            }
        }
        return std::nullopt;
    }

    // At the end of the play: the dip still going on, when it is long enough.
    std::optional<Dip> finish()
    {
        return m_open ? close() : std::nullopt;
    }

    bool open() const
    {
        return m_open;
    }

    // The last frames' time on average (0 before any).
    double recentMs() const
    {
        if (m_window.empty())
        {
            return 0.0;
        }
        double sum = 0.0;
        for (const Frame &each : m_window)
        {
            sum += each.ms;
        }
        return sum / static_cast<double>(m_window.size());
    }

    double recentAimMs() const
    {
        return m_window.empty() ? 0.0 : m_window.back().aimMs;
    }

private:
    struct Frame
    {
        uint64_t frame;
        double ms;
        double aimMs;
        int scene;
    };

    double trimmedRatio() const
    {
        std::vector<double> ratios;
        ratios.reserve(m_window.size());
        for (const Frame &each : m_window)
        {
            ratios.push_back(each.ms / each.aimMs);
        }
        std::sort(ratios.begin(), ratios.end());
        const size_t kept = ratios.size() > kTrim ? ratios.size() - kTrim : ratios.size();
        double sum = 0.0;
        for (size_t i = 0u; i < kept; ++i)
        {
            sum += ratios[i];
        }
        return kept == 0u ? 0.0 : sum / static_cast<double>(kept);
    }

    // A slow frame goes into the dip with the frames since the last one; a frame back at the
    // game's pace waits, and is left out if the dip ends before the next slow frame.
    void take(const Frame &each)
    {
        m_tail.push_back(each);
        if (each.ms < each.aimMs * kEnd)
        {
            return;
        }
        for (const Frame &held : m_tail)
        {
            add(held);
        }
        m_tail.clear();
    }

    void add(const Frame &each)
    {
        ++m_dip.frames;
        m_dip.seconds += each.ms / 1000.0;
        m_dip.worstMs = std::max(m_dip.worstMs, each.ms);
        m_aimSum += each.aimMs;
        auto found = std::find_if(m_scenes.begin(), m_scenes.end(),
                                  [&](const std::pair<int, size_t> &seen) { return seen.first == each.scene; });
        if (found == m_scenes.end())
        {
            m_scenes.emplace_back(each.scene, 1u);
        }
        else
        {
            ++found->second;
        }
    }

    std::optional<Dip> close()
    {
        m_open = false;
        m_window.clear();
        m_tail.clear();
        if (m_dip.frames == 0u || m_dip.seconds < kLeast)
        {
            return std::nullopt;
        }
        m_dip.averageMs = m_dip.seconds * 1000.0 / static_cast<double>(m_dip.frames);
        m_dip.aimMs = m_aimSum / static_cast<double>(m_dip.frames);
        size_t most = 0u;
        for (const auto &[scene, count] : m_scenes)
        {
            if (count > most)
            {
                most = count;
                m_dip.scene = scene;
            }
        }
        for (const auto &[scene, count] : m_scenes)
        {
            if (scene != m_dip.scene)
            {
                m_dip.others.push_back(scene);
            }
        }
        return m_dip;
    }

    std::vector<Frame> m_window;
    std::vector<Frame> m_tail;
    bool m_open = false;
    Dip m_dip;
    double m_aimSum = 0.0;
    std::vector<std::pair<int, size_t>> m_scenes;
};

// "the frames took 24 ms on average (about 41 fps) for 6.2 s, the slowest 58 ms; the game
// aims at 17 ms (60 fps)".
inline std::string dipText(const Dip &dip)
{
    char seconds[16];
    std::snprintf(seconds, sizeof(seconds), "%.1f", dip.seconds);
    const long average = static_cast<long>(dip.averageMs + 0.5), worst = static_cast<long>(dip.worstMs + 0.5),
               aim = static_cast<long>(dip.aimMs + 0.5);
    return "for " + std::string(seconds) + " s the frames took " + std::to_string(average) +
           " ms on average (about " + fpsText(dip.averageMs) + "), the slowest " + std::to_string(worst) +
           " ms; the game aims at " + std::to_string(aim) + " ms a frame (" + fpsText(dip.aimMs) + ")";
}

// The scene and the others it took in: "a story scene (...), then also a battle".
inline std::string dipScenes(const Dip &dip)
{
    std::string text = sceneText(dip.scene);
    for (size_t i = 0u; i < dip.others.size() && i < 3u; ++i)
    {
        text += i == 0u ? "; it also took in " : ", ";
        text += sceneText(dip.others[i]);
    }
    return text;
}

// ---- The game's log ------------------------------------------------------------------------
//
// Lines of build\last-run.log that say something failed: a hook or function missing, a file
// that could not be read, a freeze (the stall watch's [stall] lines), a crash ([crash]), a
// guest thread that ended ([ee]). The renderer's statistics and the watchdog's own lines are
// left out.
inline bool problemLine(std::string_view line)
{
    if (line.size() < 3u || line.front() != '[')
    {
        return false;
    }
    const size_t close = line.find(']');
    if (close == std::string_view::npos)
    {
        return false;
    }
    const std::string_view tag = line.substr(0u, close + 1u);
    if (tag == "[watch]" || tag == "[gfx]" || tag == "[mark]" || tag == "[profile]")
    {
        return false;
    }
    if (tag == "[stall]" || tag == "[crash]" || tag == "[ee]")
    {
        return true;
    }
    std::string lower(line.substr(close + 1u));
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c); });
    static constexpr const char *kWords[] = {
        "failed",      "missing",         "not in the function table", "not in overlay", "could not",
        "cannot",      "can't",           "not installed",             "no room",        "error",
        "not found",   "is not in the",
    };
    for (const char *word : kWords)
    {
        if (lower.find(word) != std::string::npos)
        {
            return true;
        }
    }
    return false;
}

// The line with its numbers taken out, so the same message with other numbers counts as one.
inline std::string lineShape(std::string_view line)
{
    std::string out;
    bool inNumber = false;
    for (size_t at = 0u; at < line.size(); ++at)
    {
        const char c = line[at];
        const bool digit = c >= '0' && c <= '9';
        const bool hex = inNumber && ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == 'x');
        if (digit || hex)
        {
            if (!inNumber)
            {
                out += '#';
            }
            inNumber = true;
            continue;
        }
        inNumber = false;
        out += c;
    }
    return out;
}

// Whole lines from a piece of the log: those ended by a newline are taken out of `pending`,
// the rest stays for the next piece. "\r\n" lines lose their "\r".
inline std::vector<std::string> takeLines(std::string &pending)
{
    std::vector<std::string> lines;
    size_t start = 0u;
    for (size_t end = pending.find('\n'); end != std::string::npos; end = pending.find('\n', start))
    {
        std::string line = pending.substr(start, end - start);
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        lines.push_back(std::move(line));
        start = end + 1u;
    }
    pending.erase(0u, start);
    return lines;
}

// ---- The report --------------------------------------------------------------------------

// "12:05" for 725 seconds of play.
inline std::string playTime(double seconds)
{
    const long total = seconds < 0.0 ? 0L : static_cast<long>(seconds);
    const long minutes = total / 60L, rest = total % 60L;
    std::string out = std::to_string(minutes) + ":";
    if (rest < 10L)
    {
        out += '0';
    }
    return out + std::to_string(rest);
}

// One entry of the report: a title line, then what was checked, what was wrong and where.
inline std::string entry(double seconds, const std::string &title, const std::string &checked,
                         const std::string &wrong, const std::string &where)
{
    std::string out = "[" + playTime(seconds) + "] " + title + "\n";
    out += "  Checked: " + checked + "\n";
    out += "  Wrong:   " + wrong + "\n";
    if (!where.empty())
    {
        out += "  Where:   " + where + "\n";
    }
    return out + "\n";
}

} // namespace rg::watchdog::logic
