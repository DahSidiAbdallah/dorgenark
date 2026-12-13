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
//              - the story moved at a step known to keep the party on its planet (kStoryHere,
//                each seen in the game), away from the ship.
//   SeeHelm    the story moved (a story step, a state flag a story script changed, or a
//              load) and the helm has not been asked since:
//              whatever waits on the way to it has to play first.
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
};

// The first that applies, in this order. Travel goes ahead only when nothing holds: the
// guard as before, and now the game's own teleport lock too. A reason never lets Travel
// through; storyHere only says which words, never whether.
constexpr Hold holdFor(const Facts &facts)
{
    if (facts.teleportLocked)
        return Hold::StayHere;
    if (facts.courseSet)
        return Hold::CourseSet;
    if (facts.storyMoved)
        return facts.helmHeld || facts.storyHere ? Hold::StayHere : Hold::SeeHelm;
    return Hold::None;
}

// The story's moment: its chapter, and the step in it (the game's progress, as the
// [story] log lines print them).
struct Moment
{
    int chapter = 0, step = 0;
};

// Steps known to keep the party on its planet, each seen in the game: there the helm is
// not where the story waits, so nobody sends the party back to the ship.
struct Span
{
    int chapter, first, last;
};
constexpr Span kStoryHere[] = {
    // Dah, 2026-12-13: Eden's forest after Kisala's father, gathering the Drigellum.
    {11, 10, 10},
};

constexpr bool staysHere(const Moment &moment, bool aboard)
{
    if (aboard)
        return false;
    for (const Span &span : kStoryHere)
        if (span.chapter == moment.chapter && moment.step >= span.first && moment.step <= span.last)
            return true;
    return false;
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

constexpr Table tableFor(Hold hold)
{
    switch (hold)
    {
    case Hold::CourseSet:
        return {kCourseSet, sizeof(kCourseSet) / sizeof(kCourseSet[0])};
    case Hold::StayHere:
        return {kStayHere, sizeof(kStayHere) / sizeof(kStayHere[0])};
    case Hold::SeeHelm:
        return {kSeeHelm, sizeof(kSeeHelm) / sizeof(kSeeHelm[0])};
    case Hold::None:
        break;
    }
    return {nullptr, 0u};
}

// A line that calls the leader Jaster ("Jaster", "kid") is only said to him.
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
