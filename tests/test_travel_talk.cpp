// Why Travel waits, and the companions' lines for it (src/travel_talk.h,
// src/companion_lines.inc).

#include "check.h"
#include "travel_talk.h"

#include <algorithm>
#include <cctype>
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
using talk::Goal;
// Every table of words: the three reasons, and waiting for the helm where the goal is not
// known.
std::vector<talk::Table> allTables()
{
    std::vector<talk::Table> out;
    for (const Hold hold : kHolds)
        out.push_back(talk::tableFor(hold));
    out.push_back(talk::tableFor(Hold::SeeHelm, Goal::Unknown));
    out.push_back(talk::tableFor(Hold::SeeHelm, Goal::Elsewhere));
    return out;
}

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
    for (int bits = 0; bits < 64; ++bits)
    {
        const talk::Facts facts{(bits & 1) != 0,  (bits & 2) != 0,  (bits & 4) != 0,
                                (bits & 8) != 0,  (bits & 16) != 0, (bits & 32) != 0};
        const bool before = !facts.courseSet && !facts.storyMoved; // the guard before reasons
        const bool goes = before && !facts.teleportLocked && !facts.goalPlanet;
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
    // ...but it never holds Travel by itself (the planet not known for sure)...
    CHECK_EQ(talk::holdFor({false, false, false, false, true}), Hold::None);
    // ...only on the very planet of the goal, the helm visited or not.
    CHECK_EQ(talk::holdFor({false, false, false, false, true, true}), Hold::StayHere);
    CHECK_EQ(talk::holdFor({true, false, false, false, true, true}), Hold::CourseSet);
    // ...and the course set still comes first.
    CHECK_EQ(talk::holdFor({true, true, false, false, true}), Hold::CourseSet);
    CHECK(talk::tableFor(Hold::None).count == 0u);
    for (const Hold hold : kHolds)
        CHECK(talk::tableFor(hold).count > 0u);
}

// Three rows of at most 30 letters, no empty row, steps in order.
TEST(travel_talk_lines_fit_the_box)
{
    for (const talk::Table &table : allTables())
    {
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
    for (const talk::Table &table : allTables())
    {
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
    for (const talk::Table &table : allTables())
    {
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
    // 6,20: the captain is awake; from 6,30 on, Vedan.
    const talk::Line *papa = talk::lineFor(helm, "Kisala", 6, 25, true, false);
    CHECK(papa != nullptr && papa->chapter == 6 && std::strstr(papa->text, "awake") != nullptr);
    const talk::Line *vedan = talk::lineFor(helm, "Kisala", 6, 30, true, false);
    CHECK(vedan != nullptr && vedan->chapter == 6 && std::strstr(vedan->text, "Vedan") != nullptr);
    const talk::Line *later = talk::lineFor(helm, "Kisala", 6, 40, true, false);
    CHECK(later != nullptr && later->chapter == 0); // Gale's town: no helm line of its own

    // Zegram at 4,10 (to Zerard for the visa): "Back to the ship" away, his own aboard.
    const talk::Line *away = talk::lineFor(helm, "Zegram", 4, 10, false, false);
    CHECK(away != nullptr && away->chapter == 4 && away->where == Where::Away && !talk::namesJaster(away->text));
    const talk::Line *aboard = talk::lineFor(helm, "Zegram", 4, 10, false, true);
    CHECK(aboard != nullptr && aboard->chapter == 4 && aboard->where == Where::Anywhere);

    // The any-time line away from the ship says where to go.
    const talk::Line *anyAway = talk::lineFor(helm, "Steve", 1, 0, false, false);
    CHECK(anyAway != nullptr && anyAway->where == Where::Away);

    // Kisala's 4,10 line names Jaster: to anyone else, her other one.
    const talk::Line *visa = talk::lineFor(helm, "Kisala", 4, 10, false, false);
    CHECK(visa != nullptr && visa->chapter == 4 && !talk::namesJaster(visa->text) &&
          std::strstr(visa->text, "visa") != nullptr);

    // Stay here at 2,20 for the Fire Fruit; at 2,30 the Burkaqua.
    const talk::Table stay = talk::tableFor(Hold::StayHere);
    const talk::Line *fruit = talk::lineFor(stay, "Simon", 2, 25, false, true);
    CHECK(fruit != nullptr && std::strstr(fruit->text, "Fire") != nullptr);
    const talk::Line *burkaqua = talk::lineFor(stay, "Simon", 2, 30, false, true);
    CHECK(burkaqua != nullptr && std::strstr(burkaqua->text, "Burkaqua") != nullptr);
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
// name what is left to do there; the Drigellum from 12,10's recap on.
TEST(travel_talk_eden_drigellum_stays)
{
    const talk::Moment eden{11, 10};
    CHECK(talk::staysHere(eden, false));
    CHECK(!talk::staysHere(eden, true)); // aboard, the helm is where it waits
    CHECK(talk::staysHere({11, 20}, false));
    CHECK(talk::staysHere({12, 10}, false));
    CHECK(!talk::staysHere({10, 30}, false)); // on to Eden: the ship
    talk::Facts facts;
    facts.storyMoved = true; // the fight's scenes set the step
    facts.storyHere = talk::staysHere(eden, false);
    CHECK_EQ(talk::holdFor(facts), Hold::StayHere);
    facts.storyHere = talk::staysHere(eden, true);
    CHECK_EQ(talk::holdFor(facts), Hold::SeeHelm);
    // Dah's spot in that log: the story moved at 12,10, off the ship. Stay, not the helm,
    // with or without the helm asked since.
    const talk::Moment drigellum{12, 10};
    for (const bool helmHeld : {false, true})
    {
        talk::Facts there;
        there.storyMoved = true;
        there.helmHeld = helmHeld;
        there.storyHere = talk::staysHere(drigellum, false);
        CHECK_EQ(talk::holdFor(there), Hold::StayHere);
    }

    const talk::Table stay = talk::tableFor(Hold::StayHere);
    for (const char *who : {"Kisala", "Zegram", "Lilika", "Simon", "Steve", "Jupis", "Deego"})
        for (const bool toJaster : {false, true})
        {
            const talk::Line *line = talk::lineFor(stay, who, eden.chapter, eden.step, toJaster, false);
            // Dah's own spot (11,10, after the fight, gathering): words true there and before
            // the fight alike, about the goal that holds both times.
            CHECK(line != nullptr && line->chapter == 11 && std::strstr(line->text, "Drigellum") == nullptr);
            CHECK(line != nullptr && (std::strstr(line->text, "Mother") != nullptr ||
                                      std::strstr(line->text, "Mariglenn") != nullptr ||
                                      std::strstr(line->text, "Eden") != nullptr));
            CHECK(line != nullptr && std::strstr(line->text, "helm") == nullptr && !saysGoBack(line->text));
            // Dah, 2026-12-13 (PR 25's log): chapter 12 step 10 in Eden's forest, gathering the
            // Drigellum; Kisala and Deego said to check in at the helm. Now everyone says to
            // stay and gather them, never the helm, aboard the words or not.
            const talk::Line *gather = talk::lineFor(stay, who, 12, 10, toJaster, false);
            CHECK(gather != nullptr && gather->chapter == 12 && std::strstr(gather->text, "Drigellum") != nullptr);
            CHECK(gather != nullptr && std::strstr(gather->text, "helm") == nullptr && !saysGoBack(gather->text));
        }
    // The two who spoke in Dah's log, to him.
    const talk::Line *kisala = talk::lineFor(stay, "Kisala", 11, 10, true, false);
    CHECK(kisala != nullptr && std::strstr(kisala->text, "leave Eden") != nullptr);
    const talk::Line *zegram = talk::lineFor(stay, "Zegram", 11, 10, true, false);
    CHECK(zegram != nullptr && talk::namesJaster(zegram->text));
}

// The three reasons sound different: no line is said for two of them.
TEST(travel_talk_reasons_have_their_own_words)
{
    std::set<std::string> seen;
    size_t total = 0u;
    for (const talk::Table &table : allTables())
    {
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
    for (const talk::Table &table : allTables())
    {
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

namespace
{
std::string lower(const char *text)
{
    std::string out;
    for (const char *c = text; *c != '\0'; ++c)
        out += *c == '\n' ? ' ' : static_cast<char>(std::tolower(static_cast<unsigned char>(*c)));
    return out;
}
// Steps from -1 to 99 of a chapter, every one a line can be keyed to.
std::vector<int> allSteps()
{
    std::vector<int> out;
    for (int step = -1; step <= 99; ++step)
        out.push_back(step);
    return out;
}
// How many of the party (not nobody) have a line of the table's own for the moment; Anywhere
// only, so it is said aboard too.
size_t speakersAt(const talk::Table &table, const talk::Moment &moment, bool anywhereOnly)
{
    std::set<std::string> who;
    for (size_t i = 0; i < table.count; ++i)
    {
        const talk::Line &line = table.lines[i];
        if (line.chapter == moment.chapter && moment.step >= line.first && moment.step <= line.last &&
            !std::string(line.who).empty() && (!anywhereOnly || line.where == Where::Anywhere))
            who.insert(line.who);
    }
    return who.size();
}
} // namespace

// Every moment the game has a recap for has its place, the places don't overlap, and a recap
// moment never falls through to "unknown" by a gap.
TEST(travel_talk_every_moment_has_a_place)
{
    for (int chapter = 0; chapter <= 14; ++chapter)
        for (const int step : allSteps())
        {
            int places = 0;
            for (const talk::Place &place : talk::kStoryPlaces)
                places += place.chapter == chapter && step >= place.first && step <= place.last ? 1 : 0;
            CHECK(places <= 1);
            if (chapter >= 1 && chapter <= 13 && step >= 10)
                CHECK(places == 1); // from the first recap step on, no gaps
        }
    for (const talk::Place &place : talk::kStoryPlaces)
        CHECK(place.first <= place.last);
    size_t moments = 0u;
    for (const talk::Moment &moment : talk::kRecapMoments)
    {
        ++moments;
        bool placed = false;
        for (const talk::Place &place : talk::kStoryPlaces)
            placed = placed || (place.chapter == moment.chapter && moment.step >= place.first &&
                                moment.step <= place.last);
        CHECK(placed);
        if (!placed)
            std::printf("    no place for chapter %d step %d\n", moment.chapter, moment.step);
    }
    CHECK_EQ(moments, 40u); // story_outline_EN's 40 recaps
    // A known goal only where the recap says it: a few the game's recaps make plain.
    CHECK_EQ(talk::goalAt({2, 20}), Goal::Here);   // landed on Juraika, no booster oil
    CHECK_EQ(talk::goalAt({4, 10}), Goal::Aboard); // to Zerard for the visa
    CHECK_EQ(talk::goalAt({6, 20}), Goal::Aboard); // the captain calls to the bridge
    CHECK_EQ(talk::goalAt({7, 10}), Goal::Here);   // the desert on foot
    CHECK_EQ(talk::goalAt({8, 0}), Goal::Aboard);  // three planets, any order
    CHECK_EQ(talk::goalAt({11, 10}), Goal::Here);  // Dah's Eden forest
    CHECK_EQ(talk::goalAt({13, 20}), Goal::Here);
    CHECK_EQ(talk::goalAt({9, 40}), Goal::Unknown);
    CHECK_EQ(talk::goalAt({0, 0}), Goal::Unknown);
}

// The words follow the goal: the helm is named only where the story's goal is the ship or
// another planet; staying only where it is this planet; and where the goal isn't known, no
// line points to the ship at all, for anyone, aboard or not.
TEST(travel_talk_never_points_to_the_ship_unless_aboard_is_next)
{
    struct Rule
    {
        talk::Table table;
        Goal goal;
    };
    const Rule rules[] = {{talk::tableFor(Hold::SeeHelm, Goal::Aboard), Goal::Aboard},
                          {talk::tableFor(Hold::SeeHelm, Goal::Unknown), Goal::Unknown},
                          {talk::tableFor(Hold::StayHere), Goal::Here},
                          // the goal on another planet: lines for goals on a planet only
                          {talk::tableFor(Hold::SeeHelm, Goal::Elsewhere), Goal::Here}};
    for (const Rule &rule : rules)
        for (size_t i = 0; i < rule.table.count; ++i)
        {
            const talk::Line &line = rule.table.lines[i];
            if (line.chapter == 0)
                continue;
            for (int step = line.first; step <= line.last; ++step)
            {
                const bool fits = talk::goalAt({line.chapter, step}) == rule.goal ||
                                  (line.chapter == talk::kPieceChapter && rule.goal == Goal::Here);
                CHECK(fits);
                if (!fits)
                    std::printf("    chapter %d step %d is not this line's goal: \"%s\"\n", line.chapter, step,
                                line.text);
            }
        }
    // Waiting for the helm where the goal is unknown, every line anyone could be given.
    const talk::Table notYet = talk::tableFor(Hold::SeeHelm, Goal::Unknown);
    CHECK(notYet.lines != talk::tableFor(Hold::SeeHelm).lines);
    for (size_t i = 0; i < notYet.count; ++i)
    {
        const std::string text = lower(notYet.lines[i].text);
        for (const char *word : {"helm", "ship", "dorgenark", "bridge", "aboard", "captain"})
        {
            CHECK(text.find(word) == std::string::npos);
            if (text.find(word) != std::string::npos)
                std::printf("    points to the ship (%s): \"%s\"\n", word, notYet.lines[i].text);
        }
    }
    // The goal picks the words.
    CHECK(talk::tableFor(Hold::SeeHelm, Goal::Here).lines == talk::tableFor(Hold::SeeHelm).lines);
    CHECK(talk::tableFor(Hold::StayHere, Goal::Unknown).lines == talk::tableFor(Hold::StayHere).lines);
    CHECK(talk::tableFor(Hold::CourseSet, Goal::Unknown).lines == talk::tableFor(Hold::CourseSet).lines);
}

// Every recap moment, and the last step each covers: at least two of the party have words of
// their own for it, said aboard too where the goal is the ship.
TEST(travel_talk_every_moment_has_its_words)
{
    for (const talk::Place &place : talk::kStoryPlaces)
        for (const int step : {place.first, place.last})
        {
            const talk::Moment moment{place.chapter, step};
            if (step < 10 && place.chapter != 8)
                continue; // before a recap's step: the start of a chapter, its any-time words
            switch (place.goal)
            {
            case Goal::Here:
                CHECK(speakersAt(talk::tableFor(Hold::StayHere), moment, false) >= 2u);
                break;
            case Goal::Aboard:
                CHECK(speakersAt(talk::tableFor(Hold::SeeHelm), moment, true) >= 2u);
                break;
            case Goal::Unknown:
                break; // the any-time words say to wait; some moments have their own
            case Goal::Elsewhere:
                CHECK(false); // only ever worked out from the party's planet, never a place's
                break;
            }
        }
    for (const talk::Moment &moment : talk::kRecapMoments)
    {
        const Goal goal = talk::goalAt(moment);
        const size_t here = speakersAt(talk::tableFor(Hold::StayHere), moment, false);
        const size_t helm = speakersAt(talk::tableFor(Hold::SeeHelm), moment, true);
        const bool covered = goal == Goal::Unknown || (goal == Goal::Here ? here >= 2u : helm >= 2u);
        CHECK(covered);
        if (!covered)
            std::printf("    chapter %d step %d has too few words of its own\n", moment.chapter, moment.step);
        // Everyone who speaks, aboard or not, gets words that fit the goal.
        for (const std::string &who : kPeople)
            for (const bool aboard : {false, true})
            {
                const talk::Table table = talk::tableFor(Hold::SeeHelm, goal);
                const talk::Line *line = talk::lineFor(table, who, moment.chapter, moment.step, true, aboard);
                CHECK(line != nullptr);
                if (line != nullptr && goal == Goal::Unknown)
                    CHECK(lower(line->text).find("helm") == std::string::npos);
            }
    }
}

// NO SPOILERS (Dah, 2026-12-12): no line names what only a later recap tells. Each word is
// keyed to the first recap that tells it (story_outline_EN); any-time lines name none.
TEST(travel_talk_no_spoilers)
{
    struct Word
    {
        const char *word;
        int chapter, step;
    };
    const Word words[] = {
        {"fire fruit", 2, 20}, {"booster", 2, 20},    {"juraika", 2, 20},   {"burkaqua", 2, 30},
        {"miri", 2, 40},       {"lilika", 2, 40},     {"dark fruit", 3, 10}, {"shrine", 3, 20},
        {"sacrific", 3, 20},   {"altar", 3, 30},      {"star god", 3, 30},  {"freeze shot", 3, 40},
        {"waterfall", 3, 50},  {"visa", 4, 10},       {"zerard", 4, 10},    {"galaxy corp", 4, 10},
        {"prison", 4, 20},     {"bomber", 4, 20},     {"rosencaster", 4, 20}, {"inmate", 4, 30},
        {"banarge", 5, 10},    {"factory", 5, 20},    {"jupis", 5, 20},     {"daytron", 5, 20},
        {"awake", 6, 20},      {"eden", 6, 30},       {"tablet", 6, 30},    {"vedan", 6, 30},
        {"gale", 6, 40},       {"morarty", 6, 40},    {"angela", 6, 50},    {"helicopter", 6, 50},
        {"sylvazard", 7, 10},  {"ruins", 7, 10},      {"key piece", 8, -1}, {"valkog", 8, -1},
        {"betray", 9, 20},     {"labyrinth", 9, 30},  {"puzzle", 9, 30},    {"seed", 9, 30},
        {"kuje", 9, 50},       {"raul", 9, 50},       {"grief", 9, 50},     {"johanna", 10, 30},
        {"parents", 10, 30},   {"mariglenn", 11, 10}, {"mother", 11, 10},   {"queen", 11, 10},
        {"princess", 11, 10},  {"irieth", 11, 10},    {"drigellum", 12, 10}, {"albioth", 12, 10},
        {"gulza", 12, 10},     {"sanctuary", 12, 10}, {"sword", 12, 10},    {"father", 12, 10},
        {"ragnar", 12, 30},    {"burton", 12, 30},    {"rescuer", 12, 30},  {"yuvan", 13, 10},
        {"zeo sychros", 13, 20},
    };
    for (const talk::Table &table : allTables())
        for (size_t i = 0; i < table.count; ++i)
        {
            const talk::Line &line = table.lines[i];
            const std::string text = lower(line.text);
            for (const Word &word : words)
            {
                if (text.find(word.word) == std::string::npos)
                    continue;
                const bool told = line.chapter > word.chapter ||
                                  (line.chapter == word.chapter && line.first >= word.step);
                CHECK(told);
                if (!told)
                    std::printf("    \"%s\" at chapter %d step %d, before its recap: \"%s\"\n", word.word,
                                line.chapter, line.first, line.text);
            }
        }
}

// Nobody speaks where they are away from the party: Zegram after he leaves at the
// waterfall and after he takes the Key Pieces; Jupis and Deego before they join.
TEST(travel_talk_only_who_is_there)
{
    struct Away
    {
        const char *who;
        int fromChapter, fromStep, toChapter, toStep;
    };
    const Away away[] = {{"Zegram", 3, 50, 3, 99}, {"Zegram", 9, 20, 10, 99}, {"Jupis", 1, -1, 6, 9},
                         {"Deego", 1, -1, 6, 49}};
    for (const talk::Table &table : allTables())
        for (size_t i = 0; i < table.count; ++i)
        {
            const talk::Line &line = table.lines[i];
            if (line.chapter == 0)
                continue;
            for (const Away &gone : away)
            {
                if (std::string(line.who) != gone.who)
                    continue;
                const int start = line.chapter * 1000 + line.first, end = line.chapter * 1000 + line.last;
                const int from = gone.fromChapter * 1000 + gone.fromStep, to = gone.toChapter * 1000 + gone.toStep;
                const bool clear = end < from || start > to;
                CHECK(clear);
                if (!clear)
                    std::printf("    %s isn't with the party at chapter %d: \"%s\"\n", line.who, line.chapter,
                                line.text);
            }
        }
}

// Dah, 2026-12-13: at chapter 12 step 20 (the Drigellum, in Gulza Sanctuary on Mariglenn),
// in Vedan's Rockbelter Mine, Deego said "Deeper we go, partner. Those Drigellum are down
// there." The step's "stay" words are for its own planet; elsewhere, the helm.
TEST(travel_talk_stay_lines_only_on_their_planet)
{
    namespace planet = talk::planet;
    const talk::Moment drigellum{12, 20};
    CHECK_EQ(talk::goalFrom(drigellum, planet::kMariglenn), Goal::Here);
    CHECK_EQ(talk::goalFrom(drigellum, planet::kVedan), Goal::Elsewhere);
    CHECK_EQ(talk::goalFrom(drigellum, planet::kUnknown), Goal::Here); // not read: as before
    CHECK_EQ(talk::goalFrom({6, 30}, planet::kVedan), Goal::Aboard);   // other goals don't change
    CHECK_EQ(talk::goalFrom({9, 40}, planet::kVedan), Goal::Unknown);
    CHECK_EQ(talk::goalFrom({6, 40}, planet::kVedan), Goal::Here);     // Gale's town is on Vedan
    CHECK_EQ(talk::goalFrom({6, 40}, planet::kRosa), Goal::Elsewhere);
    CHECK(talk::staysHere(drigellum, false, planet::kMariglenn));
    CHECK(!talk::staysHere(drigellum, false, planet::kVedan));
    CHECK(!talk::staysHere(drigellum, true, planet::kMariglenn));

    // Dah's log on Vedan: never "stay"; told for a party whose planet's goal is not weighed.
    talk::Facts facts;
    facts.storyMoved = true;
    facts.storyHere = talk::staysHere(drigellum, false, planet::kVedan);
    CHECK_EQ(talk::holdFor(facts), Hold::SeeHelm);
    const talk::Table helm = talk::tableFor(Hold::SeeHelm, Goal::Elsewhere);
    for (const std::string &who : kPeople)
        for (const bool aboard : {false, true})
        {
            const talk::Line *line = talk::lineFor(helm, who, drigellum.chapter, drigellum.step, true, aboard);
            CHECK(line != nullptr && std::strstr(line->text, "Deeper") == nullptr);
            CHECK(line != nullptr && (std::strstr(line->text, "elm") != nullptr || // helm, Helm
                                      std::strstr(line->text, "ship") != nullptr));
        }
    for (const bool aboard : {false, true})
    {
        const talk::Line *deego = talk::lineFor(helm, "Deego", drigellum.chapter, drigellum.step, false, aboard);
        CHECK(deego != nullptr && deego->chapter == 12 && std::strstr(deego->text, "Mariglenn") != nullptr);
    }

    // Still held there for another reason (the game's teleport lock): stay, in any-time
    // words, never the Drigellum's.
    const talk::Moment said = talk::wordsAt(Hold::StayHere, Goal::Elsewhere, drigellum);
    CHECK_EQ(said.chapter, 0);
    const talk::Table stay = talk::tableFor(Hold::StayHere);
    for (const std::string &who : kPeople)
    {
        const talk::Line *line = talk::lineFor(stay, who, said.chapter, said.step, true, false);
        CHECK(line != nullptr && line->chapter == 0);
    }
    // On its own planet, the step's own words still.
    const talk::Moment own = talk::wordsAt(Hold::StayHere, Goal::Here, drigellum);
    CHECK_EQ(own.chapter, 12);
    const talk::Line *there = talk::lineFor(stay, "Deego", own.chapter, own.step, false, false);
    CHECK(there != nullptr && std::strstr(there->text, "Drigellum") != nullptr);
}

// Every goal on a planet says which one, so "stay" is never said on another.
TEST(travel_talk_every_planet_goal_has_its_planet)
{
    for (const talk::Place &place : talk::kStoryPlaces)
    {
        if (place.goal == Goal::Here)
            CHECK(place.planet >= talk::planet::kRosa && place.planet <= talk::planet::kMariglenn);
        else
            CHECK_EQ(place.planet, talk::planet::kUnknown);
    }
}

// Dah, 2026-12-13: after the helm, he went to the planet where the quest takes place and
// Travel let him go without a word. On the goal's very planet Travel now stays, helm
// visited or not, with the step's own words.
TEST(travel_talk_goal_planet_holds_after_the_helm)
{
    namespace planet = talk::planet;
    const talk::Moment drigellum{12, 20};
    talk::Facts afterHelm; // nothing moved since the helm
    afterHelm.storyHere = talk::staysHere(drigellum, false, planet::kMariglenn);
    afterHelm.goalPlanet = talk::onGoalPlanet(drigellum, false, planet::kMariglenn);
    CHECK(afterHelm.goalPlanet);
    CHECK_EQ(talk::holdFor(afterHelm), Hold::StayHere);
    const talk::Moment said = talk::wordsAt(Hold::StayHere, talk::goalFrom(drigellum, planet::kMariglenn), drigellum);
    const talk::Line *deego = talk::lineFor(talk::tableFor(Hold::StayHere), "Deego", said.chapter, said.step, false, false);
    CHECK(deego != nullptr && deego->chapter == 12 && std::strstr(deego->text, "Drigellum") != nullptr);

    // Another planet, after the helm: not held as the goal's.
    for (const int on : {planet::kRosa, planet::kVedan, planet::kJuraika})
    {
        talk::Facts elsewhere;
        elsewhere.storyHere = talk::staysHere(drigellum, false, on);
        elsewhere.goalPlanet = talk::onGoalPlanet(drigellum, false, on);
        elsewhere.otherPlanet = talk::awayFromGoal(drigellum, false, on);
        CHECK(!elsewhere.goalPlanet);
        CHECK_EQ(talk::holdFor(elsewhere), Hold::SeeHelm); // and says where (2026-12-16)
    }
    // Aboard, a planet not read, or a goal not on a planet: never held by this alone.
    CHECK(!talk::onGoalPlanet(drigellum, true, planet::kMariglenn));
    CHECK(!talk::onGoalPlanet(drigellum, false, planet::kUnknown));
    CHECK(talk::staysHere(drigellum, false, planet::kUnknown)); // its words, as before
    CHECK(!talk::onGoalPlanet({6, 30}, false, planet::kVedan)); // the ship next
    CHECK(!talk::onGoalPlanet({8, 0}, false, planet::kRosa));   // no Key Piece there
    CHECK(!talk::onGoalPlanet({9, 40}, false, planet::kRosa));  // not known
    // Every planet goal holds only on its own planet.
    for (const talk::Place &place : talk::kStoryPlaces)
        for (int on = planet::kRosa; on <= planet::kMariglenn; ++on)
        {
            const talk::Moment at{place.chapter, place.first};
            const bool piece = at.chapter == talk::kPieceChapter && talk::pieceAt(on) != 0;
            CHECK_EQ(talk::onGoalPlanet(at, false, on), piece || (place.goal == Goal::Here && place.planet == on));
        }
}

// Dah, 2026-12-16: off the ship they stop him on every planet, before and after the helm:
// on the mission's to stay, on any other with the words of where to go. The same for every
// moment of the game.
TEST(travel_talk_reminds_on_every_planet)
{
    namespace planet = talk::planet;
    const auto held = [](const talk::Moment &at, int on, bool moved, bool aboard = false, bool helmHeld = false) {
        talk::Facts facts;
        facts.storyMoved = moved;
        facts.helmHeld = helmHeld;
        facts.storyHere = talk::staysHere(at, aboard, on);
        facts.goalPlanet = talk::onGoalPlanet(at, aboard, on);
        facts.otherPlanet = talk::awayFromGoal(at, aboard, on);
        facts.storyAhead = talk::storyAhead(at, aboard);
        return talk::holdFor(facts);
    };
    for (const talk::Moment &at : talk::kRecapMoments)
    {
        const talk::Place *place = talk::placeAt(at);
        CHECK(place != nullptr);
        for (int on = planet::kRosa; on <= planet::kMariglenn; ++on)
            for (const bool moved : {false, true})
            {
                const Goal goal = talk::goalFrom(at, on);
                CHECK_EQ(held(at, on, moved), goal == Goal::Here ? Hold::StayHere : Hold::SeeHelm);
                if (goal == Goal::Elsewhere) // never "stay" there, whatever the helm answered
                    CHECK_EQ(held(at, on, moved, false, true), Hold::SeeHelm);
                CHECK_EQ(held(at, on, moved, true), moved ? Hold::SeeHelm : Hold::None); // aboard
            }
        // On another planet at least two of the party say where to go (before chapter 4 the
        // ship can't fly, and from its prison nobody leaves).
        if (place != nullptr && place->goal == Goal::Here && at.chapter >= 4 && !(at.chapter == 4 && at.step == 20))
            CHECK(speakersAt(talk::tableFor(Hold::SeeHelm, Goal::Elsewhere), at, false) >= 2u);
    }
    CHECK(speakersAt(talk::tableFor(Hold::SeeHelm, Goal::Elsewhere), {8, 0}, false) >= 2u);
    // Chapter 8: the planets whose Key Piece is still to find say to stay, the others to go on.
    for (int pieces = 0; pieces < 7; ++pieces)
        for (int on = planet::kRosa; on <= planet::kMariglenn; ++on)
        {
            const bool here = (on == planet::kVedan && !(pieces & 1)) || (on == planet::kJuraika && !(pieces & 2)) ||
                              (on == planet::kZerard && !(pieces & 4));
            CHECK_EQ(talk::goalFrom({8, 0, pieces}, on), here ? Goal::Here : Goal::Elsewhere);
            CHECK_EQ(held({8, 0, pieces}, on, false), here ? Hold::StayHere : Hold::SeeHelm);
        }
    CHECK_EQ(talk::goalFrom({8, 0, 7}, planet::kVedan), Goal::Aboard); // all three: the ship
    // The game's own locks still come first.
    talk::Facts facts;
    facts.otherPlanet = true;
    facts.courseSet = true;
    CHECK_EQ(talk::holdFor(facts), Hold::CourseSet);
    facts.teleportLocked = true;
    CHECK_EQ(talk::holdFor(facts), Hold::StayHere);
}
