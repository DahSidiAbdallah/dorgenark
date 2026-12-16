// More Combos' edit of a character's actions (src/combo_routes_logic.h).

#include "check.h"
#include "combo_routes_logic.h"

namespace logic = rg::comboroutes::logic;

namespace
{

// A small character: the string, the step-in strike, the down attack and the gun.
std::string character()
{
    const std::string &a = logic::kAttack;
    const std::string gun = logic::kShots[0];
    std::string text;
    const auto line = [&](const std::string &one) { text += one + "\r\n"; };
    line("// " + std::string(2000, '-'));
    line("\tINFO_CMND\t\"" + logic::kStep + "\",\t\"ATTACK_1|LOCKON|MOVE_CHR_F\";");
    line("ACT_DEFINE_START\t\"" + logic::kGeneric + "\";");
    line("\tMTN_DEFINE_START\t\"1" + a + "4\", \"PLAY\";");
    line("\t\tTIME_CNCT\t0.000, 0.700, 0.420,\t\"" + a + "5\";");
    line("ACT_DEFINE_END;");
    for (const char *number : {"1", "2", "3", "4", "5"})
    {
        line("ACT_DEFINE_START\t\"" + a + number + "\", \"ATK_NRM_1\";");
        line("ACT_DEFINE_END;");
    }
    line("ACT_DEFINE_START\t\"" + logic::kDown + "\", \"ATK_DOWN\";");
    line("ACT_DEFINE_END;");
    line("ACT_DEFINE_START\t\"" + logic::kStep + "\", \"ATK_STEP\";");
    line("\t\tTIME_CNCT\t0.750, 1.000, 0.850,\t\"" + a + "1\";");
    line("ACT_DEFINE_END;");
    line("ACT_DEFINE_START\t\"" + gun + "\", \"ATK_NRM_2\";");
    line("\t\tTIME_CNCT\t0.250, 1.000, 0.900,\t\"" + gun + "\";");
    line("ACT_DEFINE_END;");
    return text;
}

size_t linkAt(const std::string &text, const std::string &act, const std::string &target)
{
    const std::string block = logic::actionBlock(text, act);
    size_t at = 0;
    while ((at = block.find("TIME_CNCT", at)) != std::string::npos)
    {
        const size_t end = block.find('\n', at);
        if (logic::lastQuoted(block.substr(at, end - at)) == target)
            return at;
        at = end;
    }
    return std::string::npos;
}

} // namespace

// Links are tried in order: each new one, with its own stick direction, must come before the
// plain one it was copied from, which stays.
TEST(combos_dash_goes_on_or_finishes)
{
    int added = 0;
    std::map<std::string, float> windUp;
    const std::string out = logic::transform(character(), added, windUp);
    const size_t heavy = linkAt(out, logic::kStep, logic::kHeavy);
    const size_t fourth = linkAt(out, logic::kStep, logic::kAttack + "4");
    const size_t first = linkAt(out, logic::kStep, logic::kAttack + "1");
    CHECK(heavy < fourth);
    CHECK(fourth < first);
    CHECK(first != std::string::npos);
    CHECK(!logic::actionBlock(out, logic::kHeavy).empty());
}

TEST(combos_shot_links_into_dash_and_still_repeats)
{
    int added = 0;
    std::map<std::string, float> windUp;
    const std::string out = logic::transform(character(), added, windUp);
    const size_t dash = linkAt(out, logic::kShots[0], logic::kStep);
    const size_t again = linkAt(out, logic::kShots[0], logic::kShots[0]);
    CHECK(dash < again);
    CHECK(again != std::string::npos);
}

// The edited text goes back where the original was.
TEST(combos_edit_fits_where_it_was)
{
    int added = 0;
    std::map<std::string, float> windUp;
    const std::string text = character();
    CHECK(logic::transform(text, added, windUp).size() <= text.size());
    CHECK(added > 0);
}
