#pragma once

// Why Travel (R1 on a transporter) waits, and who says so in what words: pure, so the tests
// can check every choice without the game.
//
// The game never stops a transporter's Travel: our guard does (rg::transportersave), so a
// story scene that plays on the way to the ship's helm is not skipped (Dah, 2026-11-21: with
// the three Key Pieces he flew straight to Rosa and the bridge scene where Zegram takes them
// never played). What the guard knows, and so what a companion can say:
//
//   CourseSet  the helm would not open the galaxy map but take the ship where the story
//              sends it (story flags 0xA3 set, 0xA4 not: FieldExploreModeUpdate's case 9
//              warps instead).
//   StayHere   the story wants the party where it is, for one of three reasons:
//              - the game's own transporters may not teleport now (a story script set the
//                party's bit at +0x42D0, bit 1: TransMenuCanWarp greys out Teleport), checked
//                first, and Travel waits for it even when the story has not moved;
//              - the story moved, the helm was asked since, and its own story kept the map
//                closed (its triggers took the ask), with no story step since;
//              - the story moved at a step whose goal is on this planet (kStoryPlaces,
//                from the game's own recaps), away from the ship.
//   SeeHelm    the story moved (a story step, a state flag a story script changed, or a
//              load) and the helm has not been asked since:
//              whatever waits on the way to it has to play first. The lines name the helm
//              only where the story's goal is the ship or another planet; where the game's
//              recaps can't tell, they say to wait and point nowhere (kNotYet).
//
// Off the ship they say it on every planet, before and after the helm, so it also reminds
// the player where the story goes next.
//
// Aboard the ship (its location group) nobody says "back to the ship".

#include <cstddef>
#include <cstring>
#include <string>

namespace rg::traveltalk
{

enum class Hold
{
    None,      // Travel goes ahead
    CourseSet, // the helm takes the ship where the story sends it
    StayHere,  // the story keeps the party here for now
    SeeHelm,   // the helm first: something waits on the way to it
};

// The guard's facts, as transporter_save keeps them.
struct Facts
{
    bool courseSet = false;      // flag 0xA3 set and 0xA4 not
    bool storyMoved = false;     // a story step, story flag or load since the helm last opened the map
    bool helmHeld = false;       // the helm was asked since then and did not open the map
    bool teleportLocked = false; // the game's transporters may not teleport now
    bool storyHere = false;      // this step keeps the party on its planet (staysHere)
    bool goalPlanet = false;     // and the party is on that very planet, read (onGoalPlanet)
    bool otherPlanet = false;    // the goal is on a planet, and the party on another (awayFromGoal)
    bool storyAhead = false;     // off the ship, at a moment the story has a next step for (storyAhead)
};

// The first that applies, in this order. Travel goes ahead only when nothing holds: the
// guard as before, the game's own teleport lock, and the story's goal on this very planet
// (Dah, 2026-12-13: on the planet where the quest takes place, Travel should say so, the
// helm visited or not; the ship still leaves). On any other planet they stop him too, before
// and after the helm, and say where the story goes next (Dah, 2026-12-16: flying straight
// from a transporter could skip the story there as well, and after hours of grinding it
// reminds him of what he was doing). Aboard the ship, the helm visited, Travel goes.
// storyHere alone only says which words, never whether.
constexpr Hold holdFor(const Facts &facts)
{
    if (facts.teleportLocked)
        return Hold::StayHere;
    if (facts.courseSet)
        return Hold::CourseSet;
    if (facts.otherPlanet)
        return Hold::SeeHelm; // the goal's own planet named (kElsewhere), never "stay here"
    if (facts.storyMoved)
        return facts.helmHeld || facts.storyHere ? Hold::StayHere : Hold::SeeHelm;
    if (facts.goalPlanet)
        return Hold::StayHere;
    if (facts.storyAhead)
        return Hold::SeeHelm;
    return Hold::None;
}

// The story's moment: its chapter, and the step in it (the game's progress, as the
// [story] log lines print them).
struct Moment
{
    int chapter = 0, step = 0;
    // Chapter 8's Key Pieces held, as the game's own saves note them (SaveHeaderBuild): bit 0
    // the Cancer King's (Vedan), bit 1 the Leo King's (Juraika), bit 2 the Libra King's (Zerard).
    int pieces = 0;
};

// Where the story sends the party at each of its moments, read from the game's own
// loading recaps (rc\param\purpose\loading_2_en.pac, story_outline_EN.cfg.bin; written out
// by `python setup.py story-texts`). A recap is keyed by the game's chapter and step (the
// same numbers a new game, GameDataApplyStartConfig, gives ProgressSetChapter and
// ProgressValueSet, and so the [story] log's), and tells what has happened by that step and
// what the party sets out to do next: that is the goal here. A step lasts until the next one
// is set, so each span runs to the step before the next recap's.
enum class Goal
{
    Unknown, // the recap doesn't say, or says both: no line points anywhere
    Here,    // on this planet: nobody sends the party to the ship
    Aboard,  // the ship (the helm, the bridge) or another planet, which only the helm reaches
    // A goal on one planet while the party is on another (Dah, 2026-12-13: on Vedan's
    // Rockbelter Mine at chapter 12, whose Drigellum are on Mariglenn): only the helm gets
    // there, so the words say so, and the goal's own "stay here" words are never said.
    Elsewhere,
};
// The game's planet numbers (the party's +0x4, as the disc's rc\param\planet files number
// them: bounty_hints.cpp's kAreas).
namespace planet
{
constexpr int kUnknown = -1, kRosa = 2, kJuraika = 3, kZerard = 4, kVedan = 5, kMariglenn = 6;
}
struct Place
{
    int chapter, first, last;
    Goal goal;
    int planet = planet::kUnknown; // where a Goal::Here goal is
};
constexpr Place kStoryPlaces[] = {
    {1, 0, 99, Goal::Here, planet::kRosa},        // 1,10-40: Rosa, the beast; the ship hidden in its dunes
    {2, 0, 19, Goal::Aboard},   // 2,10: aboard, the first flight
    {2, 20, 99, Goal::Here, planet::kJuraika},    // 2,20-40: landed on Juraika, Fire Fruit for booster oil, the Burkaqua
    {3, 10, 99, Goal::Here, planet::kJuraika},    // 3,10-50: Burkaqua Village, Miri, the Star God's altar
    {4, 10, 19, Goal::Aboard},  // 4,10: fly to Zerard to renew the visa
    {4, 20, 99, Goal::Here, planet::kZerard},     // 4,20-30: Rosencaster Prison, then the Galaxy Corporation
    {5, 10, 29, Goal::Here, planet::kZerard},     // 5,10-20: to the Galaxy Corporation; Jupis in the factory
    {5, 30, 99, Goal::Aboard},  // 5,30: the factory is theirs; the voyage goes on
    {6, 10, 39, Goal::Aboard},  // 6,10-30: aboard; the captain on the bridge; to Vedan's mine
    {6, 40, 49, Goal::Here, planet::kVedan},      // 6,40: Gale in the mining town
    {6, 50, 99, Goal::Aboard},  // 6,50: the tablet flown off; after it
    {7, 10, 99, Goal::Here, planet::kRosa},       // 7,10: across the Sylvazard Desert on foot, not by ship
    {8, -1, 99, Goal::Aboard},  // 8: three Key Pieces on three planets, any order (pieceAt)
    {9, 10, 29, Goal::Aboard},  // 9,10-20: consult the captain; after Zegram to Rosa's ruins
    {9, 30, 39, Goal::Here, planet::kRosa},       // 9,30: the puzzle and the labyrinth
    {9, 40, 49, Goal::Unknown}, // 9,40: the robot's missing part
    {9, 50, 99, Goal::Here, planet::kRosa},       // 9,50: the Kuje Desert
    {10, 10, 19, Goal::Here, planet::kRosa},      // 10,10: Desert Claw explains; into the Kuje Desert
    {10, 20, 29, Goal::Here, planet::kRosa},      // 10,20: the village in the Kuje Desert
    {10, 30, 99, Goal::Aboard}, // 10,30: on to Eden
    {11, 10, 99, Goal::Here, planet::kMariglenn},   // 11,10: Mariglenn and Mother (Dah, 2026-12-13: Eden's forest)
    {12, 10, 99, Goal::Here, planet::kMariglenn},   // 12,10-30: the Drigellums, Gulza Sanctuary
    {13, 10, 19, Goal::Here, planet::kMariglenn},   // 13,10: back to Yuvan at the sanctuary's entrance
    {13, 20, 99, Goal::Here, planet::kMariglenn},   // 13,20: Mother's lair
};
// Every moment the game has a recap for (chapter, step), in its order: the tests check that
// each has its place.
constexpr Moment kRecapMoments[] = {
    {1, 10},  {1, 20},  {1, 30},  {1, 40},  {2, 10},  {2, 20},  {2, 30},  {2, 40},  {3, 10},  {3, 20},
    {3, 30},  {3, 40},  {3, 50},  {4, 10},  {4, 20},  {4, 30},  {5, 10},  {5, 20},  {5, 30},  {6, 10},
    {6, 20},  {6, 30},  {6, 40},  {6, 50},  {7, 10},  {8, 0},   {9, 10},  {9, 20},  {9, 30},  {9, 40},
    {9, 50},  {10, 10}, {10, 20}, {10, 30}, {11, 10}, {12, 10}, {12, 20}, {12, 30}, {13, 10}, {13, 20},
};
constexpr const Place *placeAt(const Moment &moment)
{
    for (const Place &place : kStoryPlaces)
        if (place.chapter == moment.chapter && moment.step >= place.first && moment.step <= place.last)
            return &place;
    return nullptr;
}
constexpr Goal goalAt(const Moment &moment)
{
    const Place *place = placeAt(moment);
    return place != nullptr ? place->goal : Goal::Unknown;
}
// Chapter 8's goals are the planets whose Key Piece is not found yet; with all three, the ship.
constexpr int kPieceChapter = 8, kAllPieces = 7;
constexpr int pieceAt(int on)
{
    return on == planet::kVedan ? 1 : on == planet::kJuraika ? 2 : on == planet::kZerard ? 4 : 0;
}
// The goal as seen from the planet the party is on: a goal on another planet is Elsewhere.
// A planet not read (kUnknown) changes nothing.
constexpr Goal goalFrom(const Moment &moment, int on)
{
    const Place *place = placeAt(moment);
    if (place == nullptr)
        return Goal::Unknown;
    if (moment.chapter == kPieceChapter && on != planet::kUnknown && moment.pieces != kAllPieces)
        return (pieceAt(on) & ~moment.pieces) != 0 ? Goal::Here : Goal::Elsewhere;
    if (place->goal == Goal::Here && on != planet::kUnknown && place->planet != planet::kUnknown &&
        on != place->planet)
        return Goal::Elsewhere;
    return place->goal;
}
// Away from the ship, on the planet of a step whose goal is there.
constexpr bool staysHere(const Moment &moment, bool aboard, int on = planet::kUnknown)
{
    return !aboard && goalFrom(moment, on) == Goal::Here;
}
// The same, known for sure: the party's planet read and the very one of the step's goal.
// Only this holds Travel by itself, so a planet not read never holds more than before.
constexpr bool onGoalPlanet(const Moment &moment, bool aboard, int on)
{
    return staysHere(moment, aboard, on) && on != planet::kUnknown;
}
// Off the ship, at a moment the story has a place for: there is something to be reminded of.
constexpr bool storyAhead(const Moment &moment, bool aboard)
{
    return !aboard && placeAt(moment) != nullptr;
}
// Off the ship, on a planet read, with the goal on another.
constexpr bool awayFromGoal(const Moment &moment, bool aboard, int on)
{
    return !aboard && goalFrom(moment, on) == Goal::Elsewhere;
}

constexpr const char *nameOf(Hold hold)
{
    switch (hold)
    {
    case Hold::CourseSet:
        return "the ship has a course set";
    case Hold::StayHere:
        return "the story keeps us here";
    case Hold::SeeHelm:
        return "something waits on the way to the helm";
    case Hold::None:
        break;
    }
    return "free to travel";
}

enum class Where
{
    Anywhere, // true aboard the ship and away from it
    Away,     // says to go back to the ship: not said aboard
};

struct Line
{
    int chapter, first, last;
    Where where;
    const char *who, *text;
};

#include "companion_lines.inc"

struct Table
{
    const Line *lines;
    size_t count;
};

// The words for a reason at a moment whose goal is known or not: waiting for the helm names
// the helm only when the goal is not unknown.
constexpr Table tableFor(Hold hold, Goal goal = Goal::Aboard)
{
    switch (hold)
    {
    case Hold::CourseSet:
        return {kCourseSet, sizeof(kCourseSet) / sizeof(kCourseSet[0])};
    case Hold::StayHere:
        return {kStayHere, sizeof(kStayHere) / sizeof(kStayHere[0])};
    case Hold::SeeHelm:
        if (goal == Goal::Unknown)
            return {kNotYet, sizeof(kNotYet) / sizeof(kNotYet[0])};
        if (goal == Goal::Elsewhere)
            return {kElsewhere, sizeof(kElsewhere) / sizeof(kElsewhere[0])};
        return {kSeeHelm, sizeof(kSeeHelm) / sizeof(kSeeHelm[0])};
    case Hold::None:
        break;
    }
    return {nullptr, 0u};
}

// A line that calls the leader Jaster ("Jaster", "kid") is only said to him.
// The moment whose words are said: the moment's own, but where the party is away from the
// planet of a goal there, staying says only the any-time words (chapter 0), never that goal's.
constexpr Moment wordsAt(Hold hold, Goal goal, const Moment &moment)
{
    if (hold == Hold::StayHere && goal == Goal::Elsewhere)
        return {0, 0};
    return moment;
}

inline bool namesJaster(const char *text)
{
    return std::strstr(text, "Jaster") != nullptr || std::strstr(text, "kid.") != nullptr ||
           std::strstr(text, "kid,") != nullptr || std::strstr(text, "kid\n") != nullptr ||
           std::strstr(text, "kid!") != nullptr;
}

// The character's line for this moment: one for the chapter and step first, else one for
// any time (chapter 0). Nullptr when they have none (the table's last line, said by
// nobody, "", serves then).
inline const Line *lineFor(const Table &table, const std::string &who, int chapter, int step, bool toJaster,
                           bool aboard)
{
    for (const int wanted : {chapter, 0})
    {
        for (size_t i = 0; i < table.count; ++i)
        {
            const Line &line = table.lines[i];
            if (line.chapter != wanted || who != line.who || (wanted != 0 && (step < line.first || step > line.last)))
                continue;
            if (aboard && line.where == Where::Away)
                continue;
            if (!namesJaster(line.text) || toJaster)
                return &line;
        }
        if (chapter == 0)
            break;
    }
    return nullptr;
}

} // namespace rg::traveltalk
