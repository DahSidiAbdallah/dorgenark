// Whether RecompLauncher started the game (src/recomplauncher.h): its update
// check stays off only when the launcher set RECOMPLAUNCHER=1.

#include "check.h"
#include "recomplauncher.h"

TEST(recomplauncher_one_means_started)
{
    CHECK(rg::recomplauncher::isSet("1"));
}

TEST(recomplauncher_unset_means_not_started)
{
    CHECK(!rg::recomplauncher::isSet(nullptr));
    CHECK(!rg::recomplauncher::isSet(""));
}

TEST(recomplauncher_other_values_mean_not_started)
{
    CHECK(!rg::recomplauncher::isSet("0"));
    CHECK(!rg::recomplauncher::isSet("true"));
    CHECK(!rg::recomplauncher::isSet("11"));
    CHECK(!rg::recomplauncher::isSet(" 1"));
}
