#pragma once

// The maps' marks decided on the game's memory and on plain lists alone: which orbs a person
// can still give and in what colour, who is kept for the other maps, the "?" circles dropped
// when the live list has them, and map-marks.txt's lines. No game calls and no framework, so
// tests/ runs them on fake records and a fake save. square_minimap.cpp is the game's side.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <istream>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace rg::squareminimap::logic
{

// Whether what stands on the map `kept` is drawn on the map called `drawn`. The Starship
// Factory's halls have maps of their own (its name, then "hall" and a number), but the
// Teleport page (`otherPlaces`) shows them as plain blocks of the factory's: the people in
// them go on those, or they were on no page at all.
inline bool onDrawnMap(std::string_view kept, std::string_view drawn, bool otherPlaces)
{
    if (kept == drawn)
        return true;
    constexpr std::string_view kFactory = "\x83\x74\x83\x40\x83\x4E\x83\x67\x83\x8A\x81\x5B", kHall = "\x8D\x48\x8F\xEA";
    return otherPlaces && drawn == kFactory && kept.substr(0, kFactory.size()) == kFactory &&
           kept.substr(kFactory.size(), kHall.size()) == kHall;
}

// The PS2's main memory, as the framework's PS2_RAM_SIZE (square_minimap.cpp checks).
constexpr uint32_t kRamSize = 32u * 1024u * 1024u;

// The corner map held still (Dah, 2026-12-16): the place's map sits in the middle of the
// square and the leader's arrow walks over it. A map a little larger than the square is
// shown smaller, whole. Of one larger still the square shows the part with the most of it
// in view, stands there, and moves on only once the leader comes near its edge. All in the
// map picture's pixels, the map turned as the game turns it.
constexpr float kWindowLeast = 230.0f, kWindowMost = 288.0f;
// A map this much over the square still counts as whole in it: its outer cells are part blank.
constexpr float kSpare = 16.0f;
// The arrow's own room at the square's edge; nearer than kMoveOn, the square moves on, to
// where the leader is at least kRoom inside.
constexpr float kArrow = 14.0f, kMoveOn = 34.0f, kRoom = 72.0f;

// The art of the place the leader is in: the filled cells that hang together with the one
// nearest them, since an entry can hold several places apart (Juraika's forest and its tall
// shaft). An empty cell's first byte is below zero.
struct Place
{
    int wide = 0, high = 0, tile = 0;
    std::vector<uint8_t> art; // wide by high, 1 this place's
    float low[2] = {0.0f, 0.0f}, top[2] = {0.0f, 0.0f};
    bool filled = false;
};

inline Place mapPlace(const uint8_t *cells, int gridWide, int gridHigh, int tile, int quarterTurns, float leaderX,
                      float leaderY)
{
    const int turns = quarterTurns & 3;
    Place p;
    p.wide = (turns & 1) != 0 ? gridHigh : gridWide;
    p.high = (turns & 1) != 0 ? gridWide : gridHigh;
    p.tile = tile;
    p.art.assign(static_cast<size_t>(p.wide) * static_cast<size_t>(p.high), 0u);
    // Turned as MinimapDrawTiles (0x328C50) reads the grid; 2 for now, art not yet reached.
    int nearest = -1;
    float nearestFar = 0.0f;
    for (int y = 0; y < p.high; ++y)
        for (int x = 0; x < p.wide; ++x)
        {
            const int column = turns == 0 ? x : turns == 1 ? gridWide - 1 - y : turns == 2 ? gridWide - 1 - x : y;
            const int row = turns == 0 ? y : turns == 1 ? x : turns == 2 ? gridHigh - 1 - y : gridHigh - 1 - x;
            if (static_cast<int8_t>(cells[(row * gridWide + column) * 3]) < 0)
                continue;
            p.art[static_cast<size_t>(y * p.wide + x)] = 2u;
            const float dx = (static_cast<float>(x) + 0.5f) * static_cast<float>(tile) - leaderX;
            const float dy = (static_cast<float>(y) + 0.5f) * static_cast<float>(tile) - leaderY;
            if (nearest < 0 || dx * dx + dy * dy < nearestFar)
            {
                nearest = y * p.wide + x;
                nearestFar = dx * dx + dy * dy;
            }
        }
    if (nearest < 0)
        return p;
    int low[2] = {p.wide, p.high}, last[2] = {-1, -1};
    std::vector<int> open{nearest};
    p.art[static_cast<size_t>(nearest)] = 1u;
    while (!open.empty())
    {
        const int x = open.back() % p.wide, y = open.back() / p.wide;
        open.pop_back();
        low[0] = std::min(low[0], x);
        low[1] = std::min(low[1], y);
        last[0] = std::max(last[0], x);
        last[1] = std::max(last[1], y);
        for (int ny = std::max(y - 1, 0); ny <= std::min(y + 1, p.high - 1); ++ny)
            for (int nx = std::max(x - 1, 0); nx <= std::min(x + 1, p.wide - 1); ++nx)
                if (uint8_t &cell = p.art[static_cast<size_t>(ny * p.wide + nx)]; cell == 2u)
                {
                    cell = 1u;
                    open.push_back(ny * p.wide + nx);
                }
    }
    for (uint8_t &cell : p.art)
        cell = cell == 1u ? 1u : 0u;
    for (int i = 0; i < 2; ++i)
    {
        p.low[i] = static_cast<float>(low[i] * tile);
        p.top[i] = static_cast<float>((last[i] + 1) * tile);
    }
    p.filled = true;
    return p;
}

// How much of the picture the square shows, across and down alike.
inline float mapWindow(const Place &p)
{
    return std::clamp(std::max(p.top[0] - p.low[0], p.top[1] - p.low[1]), kWindowLeast, kWindowMost);
}

// The middle of the square: `middle` comes in as it was (`stands` false: none yet).
inline void mapMiddle(const Place &p, const float (&leader)[2], float window, bool stands, float (&middle)[2])
{
    const float half = 0.5f * window;
    bool whole[2], holds = stands;
    for (int i = 0; i < 2; ++i)
    {
        whole[i] = p.top[i] - p.low[i] <= window + kSpare;
        holds = holds && (whole[i] || std::fabs(leader[i] - middle[i]) <= half - kMoveOn);
    }
    if (!holds)
    {
        // The most of the place in view, then the leader nearest the middle.
        const float step = static_cast<float>(p.tile), reach = half - kRoom;
        const int steps = static_cast<int>(reach / step);
        float best = -1.0e9f, found[2] = {leader[0], leader[1]};
        for (int sy = whole[1] ? 0 : -steps; sy <= (whole[1] ? 0 : steps); ++sy)
            for (int sx = whole[0] ? 0 : -steps; sx <= (whole[0] ? 0 : steps); ++sx)
            {
                const float at[2] = {whole[0] ? 0.5f * (p.low[0] + p.top[0]) : leader[0] + static_cast<float>(sx) * step,
                                     whole[1] ? 0.5f * (p.low[1] + p.top[1]) : leader[1] + static_cast<float>(sy) * step};
                const int x0 = std::max(static_cast<int>(std::ceil((at[0] - half) / step)), 0);
                const int x1 = std::min(static_cast<int>(std::floor((at[0] + half) / step)), p.wide);
                const int y0 = std::max(static_cast<int>(std::ceil((at[1] - half) / step)), 0);
                const int y1 = std::min(static_cast<int>(std::floor((at[1] + half) / step)), p.high);
                int seen = 0;
                for (int y = y0; y < y1; ++y)
                    for (int x = x0; x < x1; ++x)
                        seen += p.art[static_cast<size_t>(y * p.wide + x)];
                const float score = static_cast<float>(seen) - 0.2f * static_cast<float>(std::abs(sx) + std::abs(sy));
                if (score > best)
                {
                    best = score;
                    found[0] = at[0];
                    found[1] = at[1];
                }
            }
        // What of it shows, brought to the middle: no blank half.
        float from[2] = {1.0e9f, 1.0e9f}, to[2] = {-1.0e9f, -1.0e9f};
        for (int y = 0; y < p.high; ++y)
            for (int x = 0; x < p.wide; ++x)
            {
                const float cell[2] = {static_cast<float>(x) * step, static_cast<float>(y) * step};
                if (p.art[static_cast<size_t>(y * p.wide + x)] == 0u || cell[0] + step <= found[0] - half ||
                    cell[0] >= found[0] + half || cell[1] + step <= found[1] - half || cell[1] >= found[1] + half)
                    continue;
                for (int i = 0; i < 2; ++i)
                {
                    from[i] = std::min(from[i], std::max(cell[i], found[i] - half));
                    to[i] = std::max(to[i], std::min(cell[i] + step, found[i] + half));
                }
            }
        for (int i = 0; i < 2; ++i)
            middle[i] = to[i] > from[i] ? std::clamp(0.5f * (from[i] + to[i]), leader[i] - reach, leader[i] + reach) : found[i];
    }
    for (int i = 0; i < 2; ++i)
    {
        if (whole[i])
            middle[i] = 0.5f * (p.low[i] + p.top[i]);
        // Off the art too, the arrow is never lost.
        middle[i] = std::clamp(middle[i], leader[i] - half + kArrow, leader[i] + half - kArrow);
    }
}

// Whether sloped ground is a built stair: a full rectangle (its area on the map against
// its sides), square to the walls, 2.5 m or more each way. Hills are triangles at any angle.
inline bool builtStair(float area, float wide, float deep, float alignment)
{
    return wide >= 48.0f && deep >= 48.0f && area >= 0.9f * wide * deep && alignment >= 0.99f;
}

// A person's record: its orb bits at +0x48 (0x2 the Factory's blueprints, 0x4 the Info
// Edge's memos, 0x8 and 0x10 the other two; bit 0x1 the map's own), and beside each orb a
// save flag id, +0x1C for 0x2 up to +0x22 for 0x10. That flag is the orb's own flag, on
// while the person can offer it, not a flag set once it is given: Ulbor (Salgin) and Nommid
// (Rockbelter Mine) both had it on with their orbs drawn and not yet had (Dah, 2026-12-13),
// as Nico had in PR #1. Which flag a person's script sets once the orb is given is not known.
constexpr uint32_t kPersonFlags = 0x48u;
constexpr uint32_t kOrbFlags = 0x1Cu;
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

// A person's flags (+0x48): the orbs they can give now, as the game decides it. The record's
// own orb bits are the game's answer (NpcDataRefreshConds, 0x3EB930, sets one only while its
// orb can be had) and the bits the world draws the orb over their head from, so a person is
// on the maps exactly while the game shows their orb (Dah, 2026-12-13: Ulbor and Nommid had
// their orbs in the world and were on no map, because the orb's own flag, beside each orb,
// was taken for a "given" flag and hid them).
inline int32_t orbsLeft(const uint8_t *person)
{
    int32_t flags = 0;
    std::memcpy(&flags, person + kPersonFlags, sizeof(flags));
    return flags;
}

// One of a person's four orbs (`orb` 0 for 0x2 up to 3 for 0x10), for the "[orbs]" log line
// (Dah, 2026-12-13: which orb people can be done now): offered now (the record's orb bit),
// not offered now (an orb flag but no bit: not yet, already had, or an earlier step first),
// or none (no orb flag: the person has no such orb).
enum class OrbState : uint8_t
{
    None,
    Offered,
    NotOffered,
};

inline int16_t orbFlag(const uint8_t *person, int orb)
{
    int16_t id = -1;
    std::memcpy(&id, person + kOrbFlags + static_cast<uint32_t>(orb) * 2u, sizeof(id));
    return id;
}

inline OrbState orbState(const uint8_t *person, int orb)
{
    if (orb < 0 || orb > 3)
        return OrbState::None;
    const int16_t id = orbFlag(person, orb);
    if (id <= 0 || id >= 0x800)
        return OrbState::None;
    return (orbsLeft(person) & (2 << orb)) ? OrbState::Offered : OrbState::NotOffered;
}

// A person's orbs in words, "blue, Info Edge memo (flag 71A on): offered now; ...", or empty
// when they have none. Each orb's flag id and whether the save has it on are kept, so a line
// can be checked later.
inline std::string orbReport(const uint8_t *rdram, const uint8_t *person)
{
    static const char *const kNames[] = {"orange, Factory blueprint", "blue, Info Edge memo", "green", "pink"};
    static const char *const kStates[] = {"", "offered now", "not offered now"};
    constexpr char kDigits[] = "0123456789ABCDEF";
    std::string text;
    for (int orb = 0; orb < 4; ++orb)
    {
        const OrbState state = orbState(person, orb);
        if (state == OrbState::None)
            continue;
        const int16_t id = orbFlag(person, orb);
        std::string flag;
        for (unsigned left = static_cast<unsigned>(id); left != 0u || flag.empty(); left >>= 4)
            flag.insert(flag.begin(), kDigits[left & 15u]);
        if (!text.empty())
            text += "; ";
        text += std::string(kNames[orb]) + " (flag " + flag + (saveFlag(rdram, id) ? " on" : " off") +
                "): " + kStates[static_cast<int>(state)];
    }
    return text;
}

// Orbs Dah has taken (Dah, 2026-12-13: a person leaves our maps once talked to and the
// Info Edge memo or blueprint received, or once the game no longer offers the orb; the orb
// over their head is left to the game). Which save flag a person's script turns on when it
// gives the orb is not in their record, so it is learned: a save flag the game turns on
// while the party leader stands within kTalkReach of an orb person (the nearest one), by a
// script's "set a flag" or across a pause in the field (a talk), by any means, is that
// person's, kept in orbs-taken.txt with the orbs they offered then. Those orbs are off our
// maps while that flag is on in the save being played, so loading an earlier save brings
// them back. The person's own orb flags (on while they can offer it) are never learned.
struct TakenOrb
{
    int16_t person;
    int16_t flag;
    int32_t orbs; // the orb bits (0x2..0x10) they offered when the flag was turned on
};
constexpr float kTalkReach = 600.0f; // about 3 m across (the bounty sheets: 3000 is 15 m)
constexpr float kTalkRise = 300.0f;  // and 1.5 m up or down
constexpr size_t kTakenMost = 1024u, kTakenPerPerson = 4u;

inline int16_t personIdOf(const uint8_t *person)
{
    int16_t id = 0;
    std::memcpy(&id, person, sizeof(id));
    return id;
}

// The orbs of this person Dah has taken, in the save being played.
inline int32_t takenOrbs(const uint8_t *rdram, int16_t person, const std::vector<TakenOrb> &taken)
{
    int32_t bits = 0;
    for (const TakenOrb &orb : taken)
        if (orb.person == person && saveFlag(rdram, orb.flag))
            bits |= orb.orbs & kOrbBits;
    return bits;
}

// The reward an orb gives, by the orb's own flag (the person's "NPC Essential Info" flag,
// beside the orb in their record), and the save flag the game keeps that reward as owned by.
// For a blue orb that is the Info Edge memo's "got" flag (infoedge_data_EN.txt's
// got_flag_no; InfoEdgeFillList lists a memo only while it is on), and each memo here is
// the one whose own text names the person (cmd_infoedge_en.txt, read from Dah's disc on
// 2026-12-14). Talking to them again does not turn the flag off, and loading an earlier save
// brings the orb back, so this covers a reward had before as well as one had now. For an
// orange orb it is the factory hint's "Obtained Factory Hint" flag (1100-1171, in
// factory_hint_param_EN.cfg.bin: hint PPHH, its product and its flag, 1100 + 2 * (PP - 1) +
// (HH - 1)), and each hint here is the one whose parts, named and vague, are the very ones
// the person's own talk speaks of (their npctt line, read from Dah's disc on 2026-12-14). A
// hint's flag on means the blueprint is had, whoever gave it: talking to them would give
// nothing new. An orb whose reward is not here stays on our maps while the game offers it,
// as before.
struct OrbReward
{
    int16_t orbFlag;
    int16_t ownedFlag;
    const char *name;
};
constexpr OrbReward kOrbRewards[] = {
    // "NPC Essential Info: Seven-Star Sword 01" (Ulbor, outside the church in Salgin).
    // Memo 161: "According to Ulbor outside the church in Salgin, a treasure chest has
    // suddenly turned up in a corner inside the church."
    {0x712, 1441, "Info Edge memo \"Raul's Treasure Chest 1\""},
    // "NPC Essential Info: Seven-Star Sword 07" (Misanna, in the church in Salgin).
    // Memo 173: "At the church in Salgin, Misanna outlined some factory blueprints for
    // making a sword."
    {0x71A, 1453, "Info Edge memo \"The Sword Whisperer 2\""},
    // "NPC Essential Info: Rare 01" (Muskul, Sylvazard Desert). Memo 130: "In the
    // Sylvazard Desert on planet Rosa, Muskul told you a rumor about a beautiful sword..."
    {0x71C, 1410, "Info Edge memo \"The Ancient Sword in the Labyrinth 1\""},
    // "NPC Essential Info: Factory 34" (Nommid, Rockbelter Mine on Vedan, BD03). His talk:
    // "Super CPUs, Plasma Burst Circuits, fire-infused stones and metals with a hard name...
    // blast this entire mine to bits." Hint 701, for "Dreadnought Cannons" (16247): Super
    // CPU and Plasma Burst Circuit named, "A fire-infused stone" (Firestone) and "A metal
    // with a hard name" (Conductive Liqui-Metal) vague. Its flag: 1112.
    {0x701, 1112, "factory hint for \"Dreadnought Cannons\""},
    // "NPC Essential Info: Factory 02" (Dorban, Salgin on Rosa, RZ01). His talk: "To make a
    // demonic claw, you'll need some Iron Cubes, Izerium...and what else? If I recall,
    // something that has a creature's name, and something sharp are also required..." Hint
    // 501, for "Devil Forks" (16163, "Claw glowing with evil"): Iron Cube and Izerium named,
    // "Has a creature's name" (Chameleon Particulate) and "Something sharp" (Queen Bee
    // Stinger) vague. Its flag: 1108.
    {0x6E1, 1108, "factory hint for \"Devil Forks\""},
    // The others, read from the people's own talk scripts (ZONE_STEPnpct.cfg.bin, the last
    // value of a person's row), which name the flag they turn on; the five above read the
    // same way give the flags already here. Someone with two rewards has the last one's, so
    // they stay until nothing is left. Elderly Man (548h) and Tiko (720h) have no such script.
    {0x547, 1411, "Info Edge memo \"The Ancient Sword in the Labyrinth 2\""}, // Strange Animal
    {0x54A, 1456, "Info Edge memo \"The Hunter Lost in the Labyrinth 2\""}, // Blaster J
    {0x557, 1421, "Info Edge memo \"The Smile of a Stolen Doll 2\""}, // Louick
    {0x55A, 1415, "Info Edge memo \"The Lepognon Mammoth's Scattered Bones 2\""}, // Linda
    {0x69D, 1423, "Info Edge memo \"The Smile of a Stolen Doll 4\""}, // Ikarot
    {0x6E2, 1117, "factory hint 1117"}, // Alban
    {0x6E3, 1102, "factory hint 1102"}, // Yorkman
    {0x6E4, 1116, "factory hint 1116"}, // Mukajiri
    {0x6E5, 1122, "factory hint 1122"}, // Pedock
    {0x6E6, 1118, "factory hint 1118"}, // Anideba
    {0x6E7, 1106, "factory hint 1106"}, // Lark
    {0x6E8, 1123, "factory hint 1123"}, // Chad
    {0x6E9, 1109, "factory hint 1109"}, // Duella
    {0x6EA, 1120, "factory hint 1120"}, // Ricarn
    {0x6EB, 1152, "factory hint 1152"}, // Maddox
    {0x6EC, 1135, "factory hint 1135"}, // Elbim
    {0x6ED, 1164, "factory hint 1164"}, // Kabter
    {0x6EE, 1162, "factory hint 1162"}, // Osmond
    {0x6EF, 1100, "factory hint 1100"}, // Sando
    {0x6F0, 1124, "factory hint 1124"}, // Sulman
    {0x6F1, 1148, "factory hint 1148"}, // Museen
    {0x6F2, 1119, "factory hint 1119"}, // Masculine
    {0x6F3, 1150, "factory hint 1150"}, // Eman
    {0x6F4, 1114, "factory hint 1114"}, // Kobitt
    {0x6F5, 1110, "factory hint 1110"}, // Rumar
    {0x6F7, 1126, "factory hint 1126"}, // Korbo
    {0x6F8, 1125, "factory hint 1125"}, // Slumba
    {0x6F9, 1103, "factory hint 1103"}, // Lugei
    {0x6FA, 1160, "factory hint 1160"}, // Minth
    {0x6FB, 1130, "factory hint 1130"}, // Likiuli
    {0x6FC, 1158, "factory hint 1158"}, // Trimble
    {0x6FD, 1128, "factory hint 1128"}, // Suraia
    {0x6FE, 1156, "factory hint 1156"}, // Drapp
    {0x6FF, 1111, "factory hint 1111"}, // Jobman
    {0x700, 1154, "factory hint 1154"}, // Shukowa
    {0x713, 1443, "Info Edge memo \"The Sword of Nightmares 1\""}, // Palao
    {0x714, 1445, "Info Edge memo \"Shisa and Caesar 1\""}, // Rodullier
    {0x715, 1447, "Info Edge memo \"Where's That Seven-Star Sword Now? 1-A\""}, // Nico
    {0x716, 1448, "Info Edge memo \"Where's That Seven-Star Sword Now? 1-B\""}, // Mesod
    {0x717, 1449, "Info Edge memo \"Where's That Seven-Star Sword Now? 1-C\""}, // Silma
    {0x718, 1452, "Info Edge memo \"The Sword Whisperer 1\""}, // Agassimo
    {0x719, 1455, "Info Edge memo \"The Hunter Lost in the Labyrinth 1\""}, // Kyralil Bell
    {0x71D, 1412, "Info Edge memo \"The Beautiful Hidden Necklace 1\""}, // Rydel
    {0x71E, 1414, "Info Edge memo \"The Lepognon Mammoth's Scattered Bones 1\""}, // Watclos
    {0x71F, 1418, "Info Edge memo \"The Mirror of Truth 2\""}, // Gyzer
    {0x721, 1420, "Info Edge memo \"The Smile of a Stolen Doll 1\""}, // Oakton
    {0x722, 1424, "Info Edge memo \"The Hand-Me-Down Chalice 1\""}, // Souie
    {0x723, 1427, "Info Edge memo \"The Demon Heart 1\""}, // Minty
    {0x724, 1429, "Info Edge memo \"Leave It To the Maid Robot! 1\""}, // Louin
    {0x725, 1426, "Info Edge memo \"The Hand-Me-Down Chalice 3\""}, // Balmon
};

inline const OrbReward *rewardOf(int16_t orbFlag)
{
    for (const OrbReward &reward : kOrbRewards)
        if (reward.orbFlag == orbFlag)
            return &reward;
    return nullptr;
}

// Whether every orb the game offers this person now has its reward in the table above, so
// the save alone tells whether it is had: their talks need no watching or learning (the old
// guessing, logic::learnTaken and logic::rewardCheckFromTalk, is left to the others).
inline bool rewardsKnown(const uint8_t *person)
{
    const int32_t orbs = orbsLeft(person) & kOrbBits;
    if (orbs == 0)
        return false;
    for (int orb = 0; orb < 4; ++orb)
        if ((orbs & (2 << orb)) != 0 && rewardOf(orbFlag(person, orb)) == nullptr)
            return false;
    return true;
}

// The orbs of this person whose reward Dah owns in the save being played (OrbReward).
inline int32_t ownedOrbs(const uint8_t *rdram, const uint8_t *person)
{
    int32_t bits = 0;
    for (int orb = 0; orb < 4; ++orb)
    {
        const OrbReward *reward = rewardOf(orbFlag(person, orb));
        if (reward != nullptr && saveFlag(rdram, reward->ownedFlag))
            bits |= 2 << orb;
    }
    return bits;
}

// The orbs of this person that are done: the reward owned, or learned as taken.
inline int32_t doneOrbs(const uint8_t *rdram, const uint8_t *person, const std::vector<TakenOrb> &taken)
{
    return ownedOrbs(rdram, person) | takenOrbs(rdram, personIdOf(person), taken);
}

// A person's flags for our maps: the orbs the game offers now, less those done.
inline int32_t orbsOnMaps(const uint8_t *rdram, const uint8_t *person, const std::vector<TakenOrb> &taken)
{
    const int32_t flags = orbsLeft(person);
    if ((flags & kOrbBits) == 0)
        return flags;
    return flags & ~doneOrbs(rdram, person, taken);
}

// For the person's "[orbs]" line: each orb's reward and whether the save has it owned,
// "reward Info Edge memo "Raul's Treasure Chest 1" (flag 5A1 on): owned, off our maps", or
// that its reward is not known.
inline std::string rewardReport(const uint8_t *rdram, const uint8_t *person)
{
    std::string text;
    for (int orb = 0; orb < 4; ++orb)
    {
        const int16_t id = orbFlag(person, orb);
        if (id <= 0 || id >= 0x800)
            continue;
        const OrbReward *reward = rewardOf(id);
        char flag[8];
        std::snprintf(flag, sizeof(flag), "%X", static_cast<unsigned>(reward != nullptr ? reward->ownedFlag : id));
        if (!text.empty())
            text += "; ";
        if (reward == nullptr)
            text += std::string("orb flag ") + flag + ": reward not known yet";
        else
            text += std::string("reward ") + reward->name + " (flag " + flag +
                    (saveFlag(rdram, reward->ownedFlag) ? " on): owned, off our maps" : " off): not owned yet");
    }
    return text;
}

// Someone the leader may be talking to: an orb person and where their record puts them.
struct Nearby
{
    int16_t person;
    int32_t orbs;
    float place[3];
};

// The nearest orb person to the leader (`at`) on the leader's floor (kTalkRise), at any
// distance, or -1; `apart` is how far, across. Logged when no one is in reach.
inline int nearestOrb(const std::vector<Nearby> &people, const float (&at)[3], float &apart)
{
    int best = -1;
    float bestApart = 0.0f;
    for (size_t i = 0; i < people.size(); ++i)
    {
        const Nearby &one = people[i];
        if (one.person <= 0 || (one.orbs & kOrbBits) == 0)
            continue;
        const float dx = one.place[0] - at[0], dy = one.place[1] - at[1], dz = one.place[2] - at[2];
        const float across = dx * dx + dz * dz;
        if (dy > kTalkRise || dy < -kTalkRise || !(across >= 0.0f) || (best >= 0 && !(across < bestApart)))
            continue;
        bestApart = across;
        best = static_cast<int>(i);
    }
    apart = best >= 0 ? std::sqrt(bestApart) : 0.0f;
    return best;
}

// The nearest one within reach of the leader (`at`), or -1.
inline int nearestTalk(const std::vector<Nearby> &people, const float (&at)[3])
{
    float apart = 0.0f;
    const int best = nearestOrb(people, at, apart);
    return best >= 0 && apart <= kTalkReach ? best : -1;
}

// The save flags turned on between two copies of the flag bits (`before`, `after`, the same
// length): their ids, or none when more than kTurnedOnMost turned on at once (a save loaded,
// not a talk).
constexpr size_t kTurnedOnMost = 16u;
inline std::vector<int16_t> flagsTurnedOn(const uint8_t *before, const uint8_t *after, size_t bytes)
{
    std::vector<int16_t> on;
    for (size_t i = 0; i < bytes && i < 0x100u; ++i)
    {
        const unsigned now = static_cast<unsigned>(after[i] & ~before[i]) & 0xFFu;
        for (unsigned bit = 0; bit < 8u; ++bit)
            if ((now >> bit) & 1u)
            {
                if (on.size() >= kTurnedOnMost)
                    return {};
                on.push_back(static_cast<int16_t>(i * 8u + bit));
            }
    }
    return on;
}

// A save flag the game checked (StateFlagTest) while the party talked to someone, and
// whether it was on.
struct FlagRead
{
    int16_t flag;
    bool on;
};

// The flag that tells an orb person's talk their reward was had already (Dah, 2026-12-13:
// Ulbor and Nommid, talked to again after their memo and blueprint, gave nothing more, and
// stayed on our maps, as they had given before the learning came in). Read from a talk that
// turned no flag on (`turnedOn` empty: nothing given, so the game took its "already had"
// way): of the flags the game checked during that talk and found on, those that are not the
// person's own orb flags nor in `notIt` (any other person's orb flags, and the flags the
// field checks all the time anyway). Exactly one is it; none, or more than one (a story
// step checked beside it), and 0: nothing is guessed, the talk's line says which
// (rewardCheckCandidates, the flags that could be it).
inline std::vector<int16_t> rewardCheckCandidates(const uint8_t *person, const std::vector<FlagRead> &reads,
                                                  const std::vector<int16_t> &turnedOn, const std::vector<int16_t> &notIt)
{
    std::vector<int16_t> found;
    if (!turnedOn.empty() || personIdOf(person) <= 0 || (orbsLeft(person) & kOrbBits) == 0)
        return found;
    for (const FlagRead &read : reads)
    {
        if (!read.on || read.flag <= 0 || read.flag >= 0x800 ||
            std::find(found.begin(), found.end(), read.flag) != found.end())
            continue;
        bool skip = std::find(notIt.begin(), notIt.end(), read.flag) != notIt.end();
        for (int orb = 0; orb < 4; ++orb)
            skip = skip || orbFlag(person, orb) == read.flag;
        if (!skip)
            found.push_back(read.flag);
    }
    return found;
}
inline int16_t rewardCheckFromTalk(const uint8_t *person, const std::vector<FlagRead> &reads,
                                   const std::vector<int16_t> &turnedOn, const std::vector<int16_t> &notIt)
{
    const std::vector<int16_t> found = rewardCheckCandidates(person, reads, turnedOn, notIt);
    return found.size() == 1u ? found[0] : static_cast<int16_t>(0);
}

// For the person's "[orbs]" line: the reward checks known for them and what the save says,
// "reward check flag 7A3 on: had, off our maps"; nothing when none is learned (the reward
// table above decides, so the line no longer asks for another talk).
inline std::string rewardCheckReport(const uint8_t *rdram, int16_t person, const std::vector<TakenOrb> &taken)
{
    std::string text;
    for (const TakenOrb &orb : taken)
    {
        if (orb.person != person)
            continue;
        char flag[8];
        std::snprintf(flag, sizeof(flag), "%X", static_cast<unsigned>(orb.flag));
        text += std::string(text.empty() ? "" : "; ") + "reward check flag " + flag +
                (saveFlag(rdram, orb.flag) ? " on: had, off our maps" : " off: not had yet");
    }
    return text;
}

// Learns that `flag`, just turned on, is `person`'s orb taken (the person's record beside it,
// for its own orb flags). False when it is not learned: an odd id, one of the person's own
// orb flags, already known, or no room.
inline bool learnTaken(std::vector<TakenOrb> &taken, const uint8_t *person, int16_t flag)
{
    const int16_t id = personIdOf(person);
    const int32_t orbs = orbsLeft(person) & kOrbBits;
    if (id <= 0 || flag <= 0 || flag >= 0x800 || orbs == 0 || taken.size() >= kTakenMost)
        return false;
    for (int orb = 0; orb < 4; ++orb)
        if (orbFlag(person, orb) == flag)
            return false;
    size_t mine = 0u;
    for (TakenOrb &known : taken)
    {
        if (known.person != id)
            continue;
        if (known.flag == flag)
        {
            known.orbs |= orbs;
            return false;
        }
        ++mine;
    }
    if (mine >= kTakenPerPerson)
        return false;
    taken.push_back({id, flag, orbs});
    return true;
}

// orbs-taken.txt: one "person flag orbs" line each, the flag and orbs in hex ("22234 1A3 4").
inline void readTaken(std::istream &in, std::vector<TakenOrb> &taken)
{
    std::string line;
    while (taken.size() < kTakenMost && std::getline(in, line))
    {
        long person = 0;
        unsigned long flag = 0, orbs = 0;
        char rest = 0;
        if (std::sscanf(line.c_str(), "%ld %lx %lx %c", &person, &flag, &orbs, &rest) != 3 || person <= 0 ||
            person > 0x7FFF || flag == 0 || flag >= 0x800 || (orbs & static_cast<unsigned long>(kOrbBits)) == 0 ||
            (orbs & ~static_cast<unsigned long>(kOrbBits)) != 0)
            continue;
        const TakenOrb orb{static_cast<int16_t>(person), static_cast<int16_t>(flag), static_cast<int32_t>(orbs)};
        if (std::none_of(taken.begin(), taken.end(),
                         [&](const TakenOrb &known) { return known.person == orb.person && known.flag == orb.flag; }))
            taken.push_back(orb);
    }
}

inline void writeTaken(std::ostream &out, const std::vector<TakenOrb> &taken)
{
    char line[32];
    for (const TakenOrb &orb : taken)
    {
        std::snprintf(line, sizeof(line), "%d %X %X\n", orb.person, static_cast<unsigned>(orb.flag),
                      static_cast<unsigned>(orb.orbs));
        out << line;
    }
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

// Whether an orb person the world drew is still on the party's map: seen a moment ago, `since`
// seconds before now in the field or before the field was left for a menu, and in the area the
// party is in.
inline bool orbStillHere(double since, int32_t area, int32_t partyArea)
{
    return since <= 3.0 && area == partyArea;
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

// orb-status.txt (Dah, 2026-12-14: one plain report of which orbs are still to be had,
// instead of the log): a line for each orb person of the districts visited, from what the
// game holds while the party is there. Each orb says whether the game offers it now, its
// reward and whether the save has it (or "reward unknown" where kOrbRewards has none: never
// a guess), and whether our maps show it; the person, where their record puts them, whether
// the game's own map marks them and whether the world drew them near the party lately, and
// where on our maps their mark goes (or that no map was found for the place they stand). Lines of districts not visited this session are kept from the file as
// they were.
struct OrbPersonName
{
    int16_t person;
    const char *name;
};
constexpr OrbPersonName kOrbPersonNames[] = {
    {22234, "Ulbor"}, {22210, "Misanna"}, {22236, "Muskul"}, {25233, "Nommid"}, {22212, "Dorban"},
    {22213, "Alban"},
    {22215, "Yorkman"},
    {22216, "Mukajiri"},
    {22217, "Pedock"},
    {22235, "Agassimo"},
    {22237, "Elderly Man"},
    {22238, "Kyralil Bell"},
    {22239, "Blaster J"},
    {22240, "Blaster J"},
    {22241, "Blaster J"},
    {22242, "Strange Animal"},
    {22243, "Rydel"},
    {23144, "Osmond"},
    {23145, "Anideba"},
    {23157, "Souie"},
    {23158, "Balmon"},
    {23160, "Mesod"},
    {24223, "Linda"},
    {24258, "Lark"},
    {24259, "Chad"},
    {24260, "Duella"},
    {24262, "Ricarn"},
    {24263, "Maddox"},
    {24264, "Elbim"},
    {24265, "Kabter"},
    {24266, "Sando"},
    {24267, "Sulman"},
    {24268, "Museen"},
    {24269, "Masculine"},
    {24270, "Eman"},
    {24271, "Kobitt"},
    {24272, "Rumar"},
    {24273, "Louin"},
    {24274, "Korbo"},
    {24287, "Oakton"},
    {24288, "Louick"},
    {24289, "Ikarot"},
    {24290, "Watclos"},
    {24291, "Silma"},
    {25202, "Tiko"},
    {25224, "Slumba"},
    {25225, "Lugei"},
    {25226, "Minth"},
    {25227, "Likiuli"},
    {25228, "Trimble"},
    {25229, "Suraia"},
    {25230, "Drapp"},
    {25231, "Jobman"},
    {25232, "Shukowa"},
    {25245, "Gyzer"},
    {25246, "Rodullier"},
    {25247, "Minty"},
    {25248, "Nico"},
    {26092, "Palao"},
};
inline const char *orbPersonName(int16_t person)
{
    for (const OrbPersonName &known : kOrbPersonNames)
        if (known.person == person)
            return known.name;
    return nullptr;
}

// A map's name as the file can show it: the minimap keeps its names in Shift-JIS, written
// raw they were unreadable (Dah, 2026-12-14: "on map" and mojibake), so plain ASCII stays as
// it is and every other byte, a double-byte character's two bytes together, is written as two
// hex digits, each run of them in brackets.
inline std::string readableMapName(const std::string &name)
{
    static const char kHex[] = "0123456789ABCDEF";
    std::string out;
    bool inRun = false;
    const auto hex = [&](unsigned char byte) {
        out += inRun ? " " : "[";
        inRun = true;
        out += kHex[byte >> 4];
        out += kHex[byte & 0xFu];
    };
    for (size_t i = 0; i < name.size(); ++i)
    {
        const unsigned char byte = static_cast<unsigned char>(name[i]);
        // A Shift-JIS lead byte takes the byte after it with it, ASCII or not ("U" in 83 55).
        if (((byte >= 0x81u && byte <= 0x9Fu) || (byte >= 0xE0u && byte <= 0xFCu)) && i + 1u < name.size())
        {
            hex(byte);
            hex(static_cast<unsigned char>(name[++i]));
        }
        else if (byte >= 0x20u && byte < 0x7Fu && byte != '[' && byte != ']' && byte != '|')
        {
            if (inRun)
                out += ']';
            inRun = false;
            out += static_cast<char>(byte);
        }
        else
            hex(byte);
    }
    if (inRun)
        out += ']';
    return out;
}

// What the game itself does with an orb person, for their line: the bits its own map pass
// reads (+0x08 kind, +0x48 bit 0, +0x56 bit 0). With all three the game's own map draws
// them itself, with its people letter (the "S" of its shopkeepers), and our orb colour is
// not lent to that mark; whether it puts them in the world is another thing, told by
// `drawnNear`: the world drew their orb over their head lately (only near the party).
constexpr uint32_t kPersonShownAt = 0x56u;
inline bool gameMapsThemItself(const uint8_t *person)
{
    int16_t kind = 0;
    std::memcpy(&kind, person + kPersonKindAt, sizeof(kind));
    return (kind & 6) != 0 && (orbsLeft(person) & 1) != 0 && (person[kPersonShownAt] & 1u) != 0u;
}

// `mapSpot`: the name of the map their mark is drawn on, empty when none was found, and
// `block` the block the game finds for the place their record gives.
inline std::string orbStatusLine(const uint8_t *rdram, const uint8_t *person, int32_t area, bool drawnNear,
                                 const std::string &mapSpot, int32_t block, const std::vector<TakenOrb> &taken)
{
    static const char *const kColours[] = {"orange", "blue", "green", "pink"};
    const int16_t id = personIdOf(person);
    const int32_t onMaps = orbsOnMaps(rdram, person, taken);
    std::string orbs;
    for (int orb = 0; orb < 4; ++orb)
    {
        const OrbState state = orbState(person, orb);
        if (state == OrbState::None)
            continue;
        std::string one = std::string(kColours[orb]) + " orb: " + (state == OrbState::Offered ? "offered now" : "not offered now");
        if (const OrbReward *reward = rewardOf(orbFlag(person, orb)))
            one += std::string(", reward ") + reward->name + (saveFlag(rdram, reward->ownedFlag) ? " had" : " not had yet");
        else
            one += (takenOrbs(rdram, id, taken) & (2 << orb)) != 0 ? ", reward unknown (learned as had)" : ", reward unknown";
        one += (onMaps & (2 << orb)) != 0 ? ", on our maps" : ", not on our maps";
        orbs += (orbs.empty() ? "" : "; ") + one;
    }
    if (orbs.empty())
        return orbs;
    const char *name = orbPersonName(id);
    int16_t kind = 0;
    std::memcpy(&kind, person + kPersonKindAt, sizeof(kind));
    float place[3] = {};
    std::memcpy(place, person + 0x38u, sizeof(place));
    char where[96] = {};
    std::snprintf(where, sizeof(where), "place %.0f %.0f %.0f, kind %d", static_cast<double>(place[0]),
                  static_cast<double>(place[1]), static_cast<double>(place[2]), static_cast<int>(kind));
    std::string text = std::string(name != nullptr ? name : "unknown name") + " (person " + std::to_string(id) + "), area " +
                       std::to_string(area) + ", " + where + ", the game's own map marks them itself: " +
                       (gameMapsThemItself(person) ? "yes" : "no") + ", the game drew them near you lately: " +
                       (drawnNear ? "yes" : "no") + " | " + orbs + " | ";
    if ((onMaps & kOrbBits) == 0)
        text += "map mark: none needed";
    else if (mapSpot.empty())
        text += "map mark: NO MAP FOUND for the place they stand, so no mark";
    else
        text += "map mark: on map " + readableMapName(mapSpot) + " (block " + std::to_string(block) + ")";
    return text;
}

// The person and area a line of orb-status.txt is about (0 and -1 when it is none of ours).
struct OrbStatus
{
    int16_t person = 0;
    int32_t area = -1;
    std::string text;
};
inline bool parseOrbStatus(const std::string &line, OrbStatus &status)
{
    const size_t at = line.find(" (person ");
    const size_t areaAt = line.find("), area ");
    if (at == std::string::npos || areaAt == std::string::npos || areaAt <= at)
        return false;
    long person = 0, area = 0;
    char end = 0;
    if (std::sscanf(line.c_str() + at, " (person %ld%c", &person, &end) != 2 || end != ')' || person <= 0 || person > 32767 ||
        std::sscanf(line.c_str() + areaAt, "), area %ld", &area) != 1 || area < 0)
        return false;
    status.person = static_cast<int16_t>(person);
    status.area = static_cast<int32_t>(area);
    status.text = line;
    return true;
}

// A person's new line in the list: replaces their old one, false when it is the same.
inline bool putOrbStatus(std::vector<OrbStatus> &list, const OrbStatus &status)
{
    for (OrbStatus &old : list)
        if (old.person == status.person)
        {
            if (old.text == status.text && old.area == status.area)
                return false;
            old = status;
            return true;
        }
    list.push_back(status);
    return true;
}

inline void readOrbStatus(std::istream &in, std::vector<OrbStatus> &list)
{
    std::string line;
    while (std::getline(in, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        OrbStatus status;
        if (parseOrbStatus(line, status))
            putOrbStatus(list, status);
    }
}

// The file: a short header, then the lines by area and person.
inline void writeOrbStatus(std::ostream &out, std::vector<OrbStatus> list)
{
    std::sort(list.begin(), list.end(), [](const OrbStatus &a, const OrbStatus &b) {
        return a.area != b.area ? a.area < b.area : a.person < b.person;
    });
    out << "Orb people, as the game held them when you were last in their area (Dorgenark).\n"
           "\"offered now\": the game offers the orb. \"had\": its reward is in your save. "
           "\"reward unknown\": we can't tell yet.\n"
           "\"marks them itself\": the game's own map draws them (its letter). \"drew them near you\": the "
           "game put them in the world near you lately. Map names in [hex] are Japanese.\n\n";
    for (const OrbStatus &status : list)
        out << status.text << '\n';
}

} // namespace rg::squareminimap::logic
