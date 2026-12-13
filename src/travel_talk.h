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
//   StayHere   the story moved, the helm was asked since, and its own story kept the map
//              closed (its triggers took the ask), with no story step since: the game wants
//              the party to stay for now.
//   SeeHelm    the story moved (or a save was loaded) and the helm has not been asked since:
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
    StayHere,  // the helm's own story keeps the party here for now
    SeeHelm,   // the helm first: something waits on the way to it
};

// The guard's facts, as transporter_save keeps them.
struct Facts
{
    bool courseSet = false;  // flag 0xA3 set and 0xA4 not
    bool storyMoved = false; // a story step (or a load) since the helm last opened the map
    bool helmHeld = false;   // the helm was asked since then and did not open the map
};

// The first that applies, in this order. Travel goes ahead only when nothing holds, exactly
// as the guard did before reasons were told apart: a reason never lets Travel through.
constexpr Hold holdFor(const Facts &facts)
{
    if (facts.courseSet)
        return Hold::CourseSet;
    if (facts.storyMoved)
        return facts.helmHeld ? Hold::StayHere : Hold::SeeHelm;
    return Hold::None;
}

constexpr const char *nameOf(Hold hold)
{
    switch (hold)
    {
    case Hold::CourseSet:
        return "the ship has a course set";
    case Hold::StayHere:
        return "the helm's story keeps us here";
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
