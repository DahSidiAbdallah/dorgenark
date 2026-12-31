// The setup window's rules (src/setup/setup_logic.h).

#include "check.h"
#include "setup/setup_logic.h"

using namespace rg::setup;

TEST(setup_newer_version)
{
    CHECK(isNewer("v0.8.2", "0.8.1"));
    CHECK(isNewer("v0.10.0", "0.9.9"));
    CHECK(isNewer("v0.8.1.1", "0.8.1"));
    CHECK(!isNewer("v0.8.1", "0.8.1"));
    CHECK(!isNewer("v0.8.0", "0.8.1"));
    CHECK(!isNewer("v0.8.1", "0.8.1-g1a2b3c4"));
    CHECK(!isNewer("v0.8.2", "91b2fe1")); // a commit's name says nothing
    CHECK(!isNewer("nightly", "0.8.1"));
    CHECK(versionName("v0.8.2-g1a2b3c4") == "0.8.2");
}

TEST(setup_newest_release_with_a_zip)
{
    const std::string json = R"([
        {"tag_name":"v0.9.1","draft":true,"assets":[{"name":"Dorgenark-0.9.1.zip","size":1}]},
        {"tag_name":"v0.9.0","draft":false,"assets":[]},
        {"id":7,"tag_name":"v0.8.2","draft":false,"author":{"login":"a","x":[1,{"y":null}]},"body":"One \"two\" \u00e9\r\nThree",
         "assets":[{"name":"notes.txt","size":3},{"size":5242880,"uploader":{"id":1},"name":"Dorgenark-0.8.2.zip"}]},
        {"tag_name":"v0.8.1","assets":[{"name":"Dorgenark-0.8.1.zip","size":9}]}])";
    Release found;
    CHECK(Json(json).newest(found));
    CHECK(found.tag == "v0.8.2");
    CHECK(found.size == 5242880u);
    CHECK(found.notes == "One \"two\" \xC3\xA9\r\nThree");
}

TEST(setup_broken_answers_are_no_release)
{
    Release found;
    const std::string whole = R"([{"tag_name":"v0.8.2","assets":[{"name":"Dorgenark-0.8.2.zip","size":5}]}])";
    CHECK(Json(whole).newest(found));
    // Cut short anywhere, it neither hangs nor invents one: the zip is known only at its end.
    for (size_t length = 0; length < whole.size() - 2u; ++length)
    {
        const std::string part = whole.substr(0, length);
        CHECK(!Json(part).newest(found));
    }
    const std::string limit = R"({"message":"API rate limit exceeded"})", deep(5000u, '[');
    CHECK(!Json(limit).newest(found));
    const std::string buried = "[{\"x\":" + deep;
    CHECK(!Json(buried).newest(found));
}

TEST(setup_notes_are_plain)
{
    const auto lines = plainNotes("<p align=\"center\"><img src=\"x\"></p>\r\n\r\n## New\r\n- **Faster** maps, see [the list](https://x.y/z)\r\n"
                                  "  that goes on\r\n- `F1` opens it\r\n\r\n## Install\r\nDownload the zip");
    CHECK_EQ(lines.size(), size_t(3));
    CHECK(lines[0] == "\x01New");
    CHECK(lines[1] == "\xE2\x80\xA2 Faster maps, see the list that goes on");
    CHECK(lines[2] == "\xE2\x80\xA2 F1 opens it");
    CHECK(plainNotes("").empty());
}

TEST(setup_progress_only_goes_forward)
{
    Progress progress;
    float before = 0.0f;
    for (const char *line : {"== Build tools", "cmake: downloading", "50.0%", "cmake: ready", "ninja: ready", "== verify", "== extract", "40%",
                             "== build ps2_recomp", "[10/20] Building", "== recompile", "== configure build/game", "== build the game",
                             "[1/2900] Building CXX object", "[2900/2900] Linking", "== build the game", "[1/3] Building", "== Done"})
    {
        progress.line(line);
        CHECK(progress.done() >= before);
        CHECK(progress.done() <= 1.0f);
        before = progress.done();
    }
    CHECK(progress.done() == 1.0f);
    CHECK(progress.label() == "Done");
}

TEST(setup_progress_keeps_the_first_reason)
{
    Progress progress;
    progress.line("src/a.cpp:3:1: error: no member");
    progress.line("!! The build stopped");
    progress.line("!! Installing failed. Run Install.bat again.");
    CHECK(progress.problem() == "The build stopped\n\nsrc/a.cpp:3:1: error: no member");
    CHECK(forTheWindow("Check it and run Install.bat again.") == "Check it and press Try Again.");
}
