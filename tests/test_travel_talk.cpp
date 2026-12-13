// Why Travel waits, and the companions' lines for it (src/travel_talk.h,
// src/companion_lines.inc).

#include "check.h"
#include "travel_talk.h"

#include <algorithm>
#include <cstring>
#include <map>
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
// The game's own teleport lock holds it too; a step that stays on its planet only changes the
// words.
TEST(travel_talk_never_lets_more_through)
{
    for (int bits = 0; bits < 32; ++bits)
    {
        const talk::Facts facts{(bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0, (bits & 8) != 0,
                                (bits & 16) != 0};
        const bool before = !facts.courseSet && !facts.storyMoved; // the guard before reasons
        const bool goes = before && !facts.teleportLocked;
        CHECK_EQ(talk::holdFor(facts) == Hold::None, goes);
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
    // The game's transporters may not teleport: stay, before anything else.
    CHECK_EQ(talk::holdFor({false, false, false, true, false}), Hold::StayHere);
    CHECK_EQ(talk::holdFor({true, true, false, true, false}), Hold::StayHere);
    // A step that stays on its planet: stay, not the helm.
    CHECK_EQ(talk::holdFor({false, true, false, false, true}), Hold::StayHere);
    // ...but it never holds Travel by itself.
    CHECK_EQ(talk::holdFor({false, false, false, false, true}), Hold::None);
    // ...and the course set still comes first.
    CHECK_EQ(talk::holdFor({true, true, false, false, true}), Hold::CourseSet);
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

// Staying here is said away from the ship too: never "back to the ship", never "the helm".
TEST(travel_talk_stay_lines_keep_us_here)
{
    const talk::Table stay = talk::tableFor(Hold::StayHere);
    for (size_t i = 0; i < stay.count; ++i)
    {
        const talk::Line &line = stay.lines[i];
        CHECK(line.where == Where::Anywhere);
        CHECK(!saysGoBack(line.text));
        CHECK(std::strstr(line.text, "helm") == nullptr);
        if (std::strstr(line.text, "helm") != nullptr || saysGoBack(line.text))
            std::printf("    a stay line sends us away: \"%s\"\n", line.text);
    }
}

// Dah, 2026-12-13: in Eden's forest after Kisala's father, gathering the Drigellum, the log
// said chapter 11 step 10, and the line sent him back to the ship. Now: stay, and the words
// name what is left to do.
TEST(travel_talk_eden_drigellum_stays)
{
    const talk::Moment eden{11, 10};
    CHECK(talk::staysHere(eden, false));
    CHECK(!talk::staysHere(eden, true));          // aboard, the helm is where it waits
    CHECK(!talk::staysHere({11, 20}, false));     // not a step seen yet
    CHECK(!talk::staysHere({12, 10}, false));
    talk::Facts facts;
    facts.storyMoved = true; // the fight's scenes set the step
    facts.storyHere = talk::staysHere(eden, false);
    CHECK_EQ(talk::holdFor(facts), Hold::StayHere);
    facts.storyHere = talk::staysHere(eden, true);
    CHECK_EQ(talk::holdFor(facts), Hold::SeeHelm);

    const talk::Table stay = talk::tableFor(Hold::StayHere);
    for (const char *who : {"Kisala", "Zegram", "Lilika", "Simon", "Steve", "Jupis", "Deego"})
        for (const bool toJaster : {false, true})
        {
            const talk::Line *line = talk::lineFor(stay, who, eden.chapter, eden.step, toJaster, false);
            CHECK(line != nullptr && line->chapter == 11 && std::strstr(line->text, "Drigellum") != nullptr);
        }
    // The two who spoke in Dah's log, to him.
    const talk::Line *kisala = talk::lineFor(stay, "Kisala", 11, 10, true, false);
    CHECK(kisala != nullptr && std::strstr(kisala->text, "leave Eden") != nullptr);
    const talk::Line *zegram = talk::lineFor(stay, "Zegram", 11, 10, true, false);
    CHECK(zegram != nullptr && talk::namesJaster(zegram->text));
    // Every step known to stay has a line of its own for someone.
    for (const talk::Span &span : talk::kStoryHere)
    {
        bool any = false;
        for (size_t i = 0; i < stay.count; ++i)
            any = any || (stay.lines[i].chapter == span.chapter && stay.lines[i].first <= span.first &&
                          stay.lines[i].last >= span.last);
        CHECK(any);
    }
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

// Dah, 2026-12-13: each character's lines are their own. No words are said by two people,
// in any table, and everyone has their own any-time line for every reason.
TEST(travel_talk_each_voice_is_their_own)
{
    std::map<std::string, std::string> owner;
    for (const Hold hold : kHolds)
    {
        const talk::Table table = talk::tableFor(hold);
        for (size_t i = 0; i < table.count; ++i)
        {
            const talk::Line &line = table.lines[i];
            const auto [it, added] = owner.emplace(line.text, line.who);
            CHECK(added || it->second == line.who);
            if (!added && it->second != line.who)
                std::printf("    said by %s and %s: \"%s\"\n", it->second.c_str(), line.who, line.text);
        }
        for (const std::string &who : kPeople)
        {
            bool own = false;
            for (size_t i = 0; i < table.count; ++i)
                own = own || (table.lines[i].chapter == 0 && who == table.lines[i].who &&
                              table.lines[i].where == Where::Anywhere);
            CHECK(own);
        }
    }
}

TEST(travel_talk_names_jaster)
{
    CHECK(talk::namesJaster("Wait, Jaster!"));
    CHECK(talk::namesJaster("Not so fast, kid. The helm"));
    CHECK(talk::namesJaster("a heading,\nkid. Take"));
    CHECK(!talk::namesJaster("Not so fast. The helm first."));
}
