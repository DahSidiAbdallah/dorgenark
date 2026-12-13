// rg_tests: runs every TEST, or those whose name contains the first argument.
//   rg_tests              all of them
//   rg_tests revelation   only those with "revelation" in their name

#include <cstdio>
#include <cstring>

#include "check.h"

int main(int argc, char **argv)
{
    const char *only = argc > 1 ? argv[1] : nullptr;
    int ran = 0, failed = 0;
    for (const rgtest::Case &test : rgtest::cases())
    {
        if (only != nullptr && std::strstr(test.name, only) == nullptr)
            continue;
        const int before = rgtest::failures();
        test.run();
        ++ran;
        const bool passed = rgtest::failures() == before;
        failed += passed ? 0 : 1;
        std::printf("%s  %s\n", passed ? "ok  " : "FAIL", test.name);
    }
    std::printf("\n%d tests, %d passed, %d failed\n", ran, ran - failed, failed);
    if (ran == 0)
    {
        std::printf("No test matched \"%s\"\n", only ? only : "");
        return 1;
    }
    return failed == 0 ? 0 : 1;
}
