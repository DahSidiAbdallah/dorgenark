#pragma once

// The maps' marks decided on the game's memory and on plain lists alone: which orbs a person
// can still give and in what colour, who is kept for the other maps, the "?" circles dropped
// when the live list has them, and map-marks.txt's lines. No game calls and no framework, so
// tests/ runs them on fake records and a fake save. square_minimap.cpp is the game's side.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <istream>
#include <ostream>
#include <string>
#include <vector>

namespace rg::squareminimap::logic
{

// The PS2's main memory, as the framework's PS2_RAM_SIZE (square_minimap.cpp checks).
constexpr uint32_t kRamSize = 32u * 1024u * 1024u;

// A person's record: its orb bits at +0x48 (0x2 the Factory's blueprints, 0x4 the Info
// Edge's memos, 0x8 and 0x10 the other two; bit 0x1 the map's own), and beside each orb the
// save flag set once that orb is given, +0x1C for 0x2 up to +0x22 for 0x10.
constexpr uint32_t kPersonFlags = 0x48u;
constexpr uint32_t kOrbGivenFlags = 0x1Cu;
constexpr int32_t kOrbBits = 0x1E;

// Whether one of the save's own flags is on: StateFlagTest (0x3CCD70), the bits from the
// save's +0x28, below 0x800. Off while there is no save.
inline bool saveFlag(const uint8_t *rdram, int32_t id)
{
    uint32_t save = 0u;
    std::memcpy(&save, rdram + 0x004B8B30u + 0x10u, sizeof(save));
    save &= 0x1FFFFFFFu;
    if (save == 0u || save + 0x128u > kRamSize || id <= 0 || id >= 0x800)
        return false;
    return (rdram[save + 0x28u + (static_cast<uint32_t>(id) >> 3)] >> (id & 7) & 1) != 0;
}

// A person's flags (+0x48) with only the orbs they can still give (Dah, 2026-12-12: hidden
// on every map until the orb is there to be had, and off every map once they are talked
// to; the orb over their head stays, as the game draws it). The record's own orb bits say
// the orb is there: NpcDataRefreshConds (0x3EB930) clears them and sets one only while it
// can be had. The flag in the record beside each orb is set in the save once that orb is
// given, so such an orb is taken off here, as commit fb3c9ec did (Dah: the people he had
// talked to left the maps with it).
inline int32_t orbsLeft(const uint8_t *rdram, const uint8_t *person)
{
    int32_t flags = 0;
    std::memcpy(&flags, person + kPersonFlags, sizeof(flags));
    for (int orb = 0; orb < 4; ++orb)
    {
        int16_t id = -1;
        std::memcpy(&id, person + kOrbGivenFlags + orb * 2, sizeof(id));
        if (saveFlag(rdram, id))
            flags &= ~(2 << orb);
    }
    return flags;
}

// What became of one of a person's four orbs (`orb` 0 for 0x2 up to 3 for 0x10), for the
// "[orbs]" log line (Dah, 2026-12-13: which orb people were done, can be done now, or wait):
// given (its save flag on), offered now (the record's orb bit, which the game sets only
// while the orb can be had), waiting (a given flag but neither: not yet, not any more, or an
// earlier step first), or none (no given flag: the person has no such orb).
enum class OrbState : uint8_t
{
    None,
    Given,
    Offered,
    Waiting,
};

inline int16_t orbGivenFlag(const uint8_t *person, int orb)
{
    int16_t id = -1;
    std::memcpy(&id, person + kOrbGivenFlags + static_cast<uint32_t>(orb) * 2u, sizeof(id));
    return id;
}

inline OrbState orbState(const uint8_t *rdram, const uint8_t *person, int orb)
{
    if (orb < 0 || orb > 3)
        return OrbState::None;
    const int16_t id = orbGivenFlag(person, orb);
    if (id <= 0 || id >= 0x800)
        return OrbState::None;
    if (saveFlag(rdram, id))
        return OrbState::Given;
    int32_t flags = 0;
    std::memcpy(&flags, person + kPersonFlags, sizeof(flags));
    return (flags & (2 << orb)) ? OrbState::Offered : OrbState::Waiting;
}

// A person's orbs in words, "blue, Info Edge memo (flag 71A): offered now; ...", or empty
// when they have none. Each orb's flag id is kept so a line can be checked later.
inline std::string orbReport(const uint8_t *rdram, const uint8_t *person)
{
    static const char *const kNames[] = {"orange, Factory blueprint", "blue, Info Edge memo", "green", "pink"};
    static const char *const kStates[] = {"", "given", "offered now", "not offered now"};
    constexpr char kDigits[] = "0123456789ABCDEF";
    std::string text;
    for (int orb = 0; orb < 4; ++orb)
    {
        const OrbState state = orbState(rdram, person, orb);
        if (state == OrbState::None)
            continue;
        std::string flag;
        for (unsigned id = static_cast<unsigned>(orbGivenFlag(person, orb)); id != 0u || flag.empty(); id >>= 4)
            flag.insert(flag.begin(), kDigits[id & 15u]);
        if (!text.empty())
            text += "; ";
        text += std::string(kNames[orb]) + " (flag " + flag + "): " + kStates[static_cast<int>(state)];
    }
    return text;
}

// The orb's colour, as NpcObjDrawIcons picks it (the last bit wins).
inline bool orbColour(int32_t flags, uint32_t (&rgb)[3])
{
    struct Orb
    {
        int32_t bit;
        uint32_t r, g, b;
    };
    // Orange (Factory blueprints) the field's orb orange: the colour multiplies the
    // icon's light texels at about twice its value, so 0x58 green came out a yellow
    // orange and 0x2C a red (Dah, 2026-12-11) on the white ball; on the shaded one, whose
    // texels are about 2/3, 0x60 is the field's orb, about (240, 150, 30). The blue keeps
    // clear of the map's lavender in every shade (gs_draw.frag, mapLavender).
    constexpr Orb kOrbs[] = {{0x2, 0xFF, 0x60, 0x10}, {0x4, 0x3C, 0x70, 0xFF}, {0x8, 0x60, 0xF0, 0x60},
                             {0x10, 0xF0, 0x50, 0xF0}};
    bool any = false;
    for (const Orb &orb : kOrbs)
    {
        if (flags & orb.bit)
        {
            rgb[0] = orb.r;
            rgb[1] = orb.g;
            rgb[2] = orb.b;
            any = true;
        }
    }
    return any;
}

// Whether a person of the party's district is kept for the other maps: an orb they can
// give now, whether or not they stand in the world, as the party's own map shows it (Dah,
// 2026-12-12, every icon on every map while it is there to be had); or someone the map
// shows (kind 2 or 4 with the map's bit) who is here or was drawn in the world.
// `flags` are orbsLeft's.
inline bool keptForOtherMaps(int32_t flags, int32_t kind, bool here, bool seen)
{
    return (flags & kOrbBits) || ((here || seen) && (kind & 6) && (flags & 1));
}

// A person, chest or quarry's circle of a district, kept for the maps it is drawn on.
constexpr uint32_t kMarkBytes = 0x58u;   // a person's record; a chest's is shorter
constexpr uint32_t kMapNameBytes = 0x22u; // of a minimap entry's name, at its +0x54
constexpr uint32_t kQuarryPlace = 0x38u;  // a quarry's place (3 floats) in its bytes
struct Mark
{
    bool chest = false;
    bool quarry = false;                  // a quarry's circle (nextBounty): its place at +0x38
    int32_t area = -1, blockId = -1;
    uint32_t source = 0u;                 // the live record, this session
    std::string map;
    uint8_t bytes[kMarkBytes] = {};
};

inline std::string hexOf(const uint8_t *bytes, size_t count)
{
    constexpr char kDigits[] = "0123456789abcdef";
    std::string text;
    for (size_t i = 0; i < count; ++i)
    {
        text += kDigits[bytes[i] >> 4];
        text += kDigits[bytes[i] & 15];
    }
    return text;
}

inline bool bytesOf(const std::string &text, uint8_t *bytes, size_t count)
{
    if (text.size() != count * 2u || text.find_first_not_of("0123456789abcdef") != std::string::npos)
        return false;
    for (size_t i = 0; i < count; ++i)
        bytes[i] = static_cast<uint8_t>(std::stoi(text.substr(i * 2u, 2u), nullptr, 16));
    return true;
}

// map-marks.txt: one mark a line, "<C|Q|P> <area> <block> <map name in hex> <bytes in hex>";
// a quarry's line keeps its place alone (12 bytes), which an older build skips. Lines that
// don't read are skipped. At most `most` marks in `marks` in all.
inline void readMarks(std::istream &in, std::vector<Mark> &marks, size_t most)
{
    char kind = 0;
    Mark mark;
    std::string map, bytes;
    while (marks.size() < most && in >> kind >> mark.area >> mark.blockId >> map >> bytes)
    {
        mark.chest = kind == 'C';
        mark.quarry = kind == 'Q';
        mark.map.assign(map.size() / 2u, '\0');
        std::memset(mark.bytes, 0, sizeof(mark.bytes));
        if (!map.empty() && map.size() / 2u < kMapNameBytes &&
            bytesOf(map, reinterpret_cast<uint8_t *>(mark.map.data()), mark.map.size()) &&
            (mark.quarry ? bytesOf(bytes, mark.bytes + kQuarryPlace, 12u)
                         : bytesOf(bytes, mark.bytes, sizeof(mark.bytes))))
            marks.push_back(mark);
    }
}

inline void writeMarks(std::ostream &out, const std::vector<Mark> &marks)
{
    for (const Mark &mark : marks)
        out << (mark.chest ? 'C' : mark.quarry ? 'Q' : 'P') << ' ' << mark.area << ' ' << mark.blockId << ' '
            << hexOf(reinterpret_cast<const uint8_t *>(mark.map.data()), mark.map.size()) << ' '
            << (mark.quarry ? hexOf(mark.bytes + kQuarryPlace, 12u) : hexOf(mark.bytes, sizeof(mark.bytes)))
            << '\n';
}

// The kept "?" circles of the maps loaded now are the live list's to tell (it adds back the
// ones still up): dropped, or a beaten quarry's "?" kept while the party stood in another
// part of the map stayed there for good (Dah, 2026-12-12: two stayed after their beasts were
// beaten, walked away from). `loaded(block)` says whether a block's map is loaded now. The
// number dropped.
template <typename Loaded>
size_t dropLoadedQuarries(std::vector<Mark> &marks, Loaded loaded)
{
    size_t dropped = 0u;
    for (auto it = marks.begin(); it != marks.end();)
    {
        if (it->quarry && loaded(it->blockId))
        {
            it = marks.erase(it);
            ++dropped;
        }
        else
            ++it;
    }
    return dropped;
}

// Who a person's record is: its id (+0) and its kind (+0x08) without bit 2, the bit
// iterNext lends to show an orb person (and the watchdog leaves out too). A person's place
// and orb bits change as they walk and give; these do not.
constexpr uint32_t kPersonIdAt = 0x00u, kPersonKindAt = 0x08u;
struct Who
{
    int16_t id = -1;
    int16_t kind = 0;
    bool operator==(const Who &other) const { return id == other.id && kind == other.kind; }
};
inline Who whoOf(const uint8_t *bytes)
{
    Who who;
    std::memcpy(&who.id, bytes + kPersonIdAt, sizeof(who.id));
    std::memcpy(&who.kind, bytes + kPersonKindAt, sizeof(who.kind));
    who.kind = static_cast<int16_t>(who.kind & ~2);
    return who;
}
inline bool samePerson(const uint8_t *a, const uint8_t *b)
{
    return whoOf(a) == whoOf(b);
}

// Whether a remembered copy is of someone the game's own lists drew (`live`: who they
// are): the same person with a real id. A person's id is their own (22196 in Dah's watchdog
// report, 2026-12-13), so the copy would be a second mark of them wherever it was kept and
// whichever record it came from. `live` holds this map's passes so far and the frame
// before's: the corner map draws a pass for each map entry, and the live person and their
// copy can fall in two of them, in either order. Id 0 and below are not a person's own
// (several records hold 0), so those are left to the record check.
inline bool copyOfLive(const uint8_t *copy, const std::vector<Who> &live)
{
    const Who who = whoOf(copy);
    return who.id > 0 && std::find(live.begin(), live.end(), who) != live.end();
}

// The people kept under another area whose block is loaded now and who are the same person
// as one just copied from the party's own district: dropped. The party's area can change
// before its district's people do (or after), so a district's people can be kept under the
// area next door too, and that copy, never taken afresh while the party is here, was drawn
// beside the live person at its old place (Dah, 2026-12-13: one walking shopkeeper drawn as
// two "$", the old one behind him). The loaded blocks' people are the live list's to show.
// `loaded(block)` says whether a block's map is loaded now. The number dropped.
template <typename Loaded>
size_t dropKeptTwice(std::vector<Mark> &marks, const std::vector<Mark> &taken, int32_t area, Loaded loaded)
{
    size_t dropped = 0u;
    for (auto it = marks.begin(); it != marks.end();)
    {
        const bool twice = !it->chest && !it->quarry && it->area != area &&
                           std::any_of(taken.begin(), taken.end(), [&](const Mark &now) {
                               return !now.chest && !now.quarry && samePerson(now.bytes, it->bytes);
                           }) &&
                           loaded(it->blockId);
        if (twice)
        {
            it = marks.erase(it);
            ++dropped;
        }
        else
            ++it;
    }
    return dropped;
}

// A district's marks, copied afresh, added to those kept (its old ones already taken out).
// At most `most` in all: the districts copied longest ago (the first) make room, so the
// district the party stands in never loses all it had for want of room.
inline void addMarks(std::vector<Mark> &marks, const std::vector<Mark> &taken, size_t most)
{
    const size_t adding = std::min(taken.size(), most);
    if (marks.size() + adding > most)
        marks.erase(marks.begin(), marks.begin() + static_cast<std::ptrdiff_t>(marks.size() + adding - most));
    marks.insert(marks.end(), taken.begin(), taken.begin() + static_cast<std::ptrdiff_t>(adding));
}

} // namespace rg::squareminimap::logic
