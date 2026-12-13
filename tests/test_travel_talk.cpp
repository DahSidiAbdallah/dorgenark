// Why Travel waits, and the companions' lines for it (src/travel_talk.h,
// src/companion_lines.inc).

#include "check.h"
#include "travel_talk.h"

#include <algorithm>
#include <cstring>
#include <set>
#include <string>
#include <vector>

namespace
{
namespace talk = rg::traveltalk;
using talk::Hold;
using talk::Where;

// Every name a line may be said by: the party (the game's own spellings) and nobody.
const std::vector<std::string> kPeople = {"Jaster", "Kisala", "Zegram", "Simon", "Steve",
                                          "Lilika", "Jupis",  "Deego"};
constexpr Hold kHolds[] = {Hold::CourseSet, Hold::StayHere, Hold::SeeHelm};

std::vector<std::string> rows(const char *text)
{
    std::vector<std::string> out(1);
    for (const char *c = text; *c != '\0'; ++c)
    {
        if (*c == '\n')
            out.emplace_back();
        else
            out.back() += *c;
    }
    return out;
}

bool saysGoBack(const char *text)
{
    std::string flat;
    for (const char *c = text; *c != '\0'; ++c)
        flat += *c == '\n' ? ' ' : *c;
    for (const char *words : {"back to the", "Back to the", "return to the", "go back"})
        if (flat.find(words) != std::string::npos)
            return true;
    return false;
}
} // namespace

// The guard's decision is unchanged: Travel goes ahead only when nothing holds it, whatever
// the reason the companions give.
TEST(travel_talk_never_lets_more_through)
{
    for (int bits = 0; bits < 8; ++bits)
    {
        const talk::Facts facts{(bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0};
        const bool before = !facts.courseSet && !facts.storyMoved; // the guard before reasons
        CHECK_EQ(talk::holdFor(facts) == Hold::None, before);
    }
}

TEST(travel_talk_reasons)
{
    CHECK_EQ(talk::holdFor({false, false, false}), Hold::None);
    CHECK_EQ(talk::holdFor({true, false, false}), Hold::CourseSet);
    CHECK_EQ(talk::holdFor({true, true, true}), Hold::CourseSet); // the course first
    CHECK_EQ(talk::holdFor({false, true, false}), Hold::SeeHelm);
    CHECK_EQ(talk::holdFor({false, true, true}), Hold::StayHere);
    // The helm's answer alone, with no story step waiting, holds nothing.
    CHECK_EQ(talk::holdFor({false, false, true}), Hold::None);
    CHECK(talk::tableFor(Hold::None).count == 0u);
    for (const Hold hold : kHolds)
        CHECK(talk::tableFor(hold).count > 0u);
}

// Three rows of at most 30 letters, no empty row, steps in order.
TEST(travel_talk_lines_fit_the_box)
{
    for (const Hold hold : kHolds)
    {
        const talk::Table table = talk::tableFor(hold);
        for (size_t i = 0; i < table.count; ++i)
        {
            const talk::Line &line = table.lines[i];
            const std::vector<std::string> text = rows(line.text);
            CHECK(text.size() >= 1u && text.size() <= 3u);
            for (const std::string &row : text)
            {
                CHECK(!row.empty());
                CHECK(row.size() <= 30u);
                if (row.size() > 30u)
                    std::printf("    too long (%zu): \"%s\"\n", row.size(), row.c_str());
            }
            CHECK(line.first <= line.last);
            CHECK(line.chapter >= 0 && line.chapter <= 13);
            const bool known = std::string(line.who).empty() ||
                               std::find(kPeople.begin(), kPeople.end(), line.who) != kPeople.end();
            CHECK(known);
        }
    }
}

// A line that says to go back to the ship is marked Away, so it is never said aboard; and an
// Anywhere one never says it.
TEST(travel_talk_aboard_lines_say_no_go_back)
{
    for (const Hold hold : kHolds)
    {
        const talk::Table table = talk::tableFor(hold);
        for (size_t i = 0; i < table.count; ++i)
        {
            const talk::Line &line = table.lines[i];
            if (saysGoBack(line.text))
            {
                CHECK_EQ(line.where, Where::Away);
                if (line.where != Where::Away)
                    std::printf("    says go back but is Anywhere: \"%s\"\n", line.text);
            }
        }
    }
}

// Whoever speaks, at any moment, aboard or not, to Jaster or not, has a line, and the line
// fits: never a "back to the ship" aboard, never Jaster's name to someone else.
TEST(travel_talk_everyone_has_a_line)
{
    for (const Hold hold : kHolds)
    {
        const talk::Table table = talk::tableFor(hold);
        for (const std::string &who : kPeople)
            for (int chapter = 0; chapter <= 13; ++chapter)
                for (const int step : {-1, 0, 10, 20, 30, 40, 50, 99})
                    for (const bool toJaster : {false, true})
                        for (const bool aboard : {false, true})
                        {
                            if (who == "Jaster" && toJaster)
                                continue; // he doesn't talk to himself
                            const talk::Line *line = talk::lineFor(table, who, chapter, step, toJaster, aboard);
                            CHECK(line != nullptr);
                            if (line == nullptr)
                                continue;
                            CHECK_EQ(std::string(line->who), who);
                            if (aboard)
                                CHECK(line->where == Where::Anywhere);
                            if (!toJaster)
                                CHECK(!talk::namesJaster(line->text));
                        }
        // Nobody: the words alone, anywhere.
        for (const bool aboard : {false, true})
        {
            const talk::Line *alone = talk::lineFor(table, "", 0, 0, false, aboard);
            CHECK(alone != nullptr);
            if (alone != nullptr)
                CHECK(alone->where == Where::Anywhere && !talk::namesJaster(alone->text));
        }
    }
}

// The moment's own line before the any-time one; away from the ship the one that says where
// to go; out of the step's range, the any-time one.
TEST(travel_talk_picks_the_moment)
{
    const talk::Table helm = talk::tableFor(Hold::SeeHelm);
    const talk::Line *papa = talk::lineFor(helm, "Kisala", 6, 30, true, false);
    CHECK(papa != nullptr && papa->chapter == 6 && std::strstr(papa->text, "Papa") != nullptr);
    const talk::Line *later = talk::lineFor(helm, "Kisala", 6, 31, true, false);
    CHECK(later != nullptr && later->chapter == 0);

    // Zegram in chapter 4, step 30: "Back to the ship" away, an any-time aboard one.
    const talk::Line *away = talk::lineFor(helm, "Zegram", 4, 30, false, false);
    CHECK(away != nullptr && away->chapter == 4 && away->where == Where::Away);
    const talk::Line *aboard = talk::lineFor(helm, "Zegram", 4, 30, false, true);
    CHECK(aboard != nullptr && aboard->chapter == 0 && aboard->where == Where::Anywhere);

    // The any-time line away from the ship says where to go.
    const talk::Line *anyAway = talk::lineFor(helm, "Steve", 1, 0, false, false);
    CHECK(anyAway != nullptr && anyAway->where == Where::Away);

    // Kisala's chapter 4 line names Jaster: to anyone else, the any-time one.
    const talk::Line *visa = talk::lineFor(helm, "Kisala", 4, 30, false, false);
    CHECK(visa != nullptr && visa->chapter == 0 && !talk::namesJaster(visa->text));

    // Stay here in chapter 2 at the Fire Fruit: the ship can't fly.
    const talk::Line *fruit = talk::lineFor(talk::tableFor(Hold::StayHere), "Simon", 2, 35, false, true);
    CHECK(fruit != nullptr && std::strstr(fruit->text, "Fire") != nullptr);
}

// The three reasons sound different: no line is said for two of them.
TEST(travel_talk_reasons_have_their_own_words)
{
    std::set<std::string> seen;
    size_t total = 0u;
    for (const Hold hold : kHolds)
    {
        const talk::Table table = talk::tableFor(hold);
        std::set<std::string> mine;
        for (size_t i = 0; i < table.count; ++i)
            mine.insert(table.lines[i].text);
        total += mine.size();
        seen.insert(mine.begin(), mine.end());
    }
    CHECK_EQ(seen.size(), total);
}

TEST(travel_talk_names_jaster)
{
    CHECK(talk::namesJaster("Wait, Jaster!"));
    CHECK(talk::namesJaster("Not so fast, kid. The helm"));
    CHECK(talk::namesJaster("a heading,\nkid. Take"));
    CHECK(!talk::namesJaster("Not so fast. The helm first."));
}
