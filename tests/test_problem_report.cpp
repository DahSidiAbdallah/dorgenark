// The file System > Report a Problem writes (src/problem_report_logic.h).

#include "check.h"
#include "problem_report_logic.h"

namespace logic = rg::problemreport::logic;

TEST(problem_report_keeps_both_ends_of_a_long_log)
{
    CHECK(logic::clipped("one\ntwo\n", 10, 10) == "one\ntwo\n");
    const std::string cut = logic::clipped("first\n" + std::string(100, 'x') + "\nlast\n", 8, 8);
    CHECK(cut.rfind("first\n[... ", 0) == 0u);
    CHECK(cut.find("last\n") != std::string::npos && cut.find('x') == std::string::npos);
}

TEST(problem_report_does_not_name_the_player)
{
    const std::string home = "C:\\Users\\Someone";
    CHECK(logic::withoutHome("at C:\\Users\\Someone\\game and c:/users/someone/x", home) == "at ~\\game and ~/x");
    CHECK(logic::withoutHome("C:\\Users\\Other", home) == "C:\\Users\\Other");
    CHECK(logic::withoutHome("text", "") == "text");
}
