#pragma once

// A very small test framework, so the tests need nothing downloaded.
//
//   TEST(name) { CHECK(x == 1); CHECK_EQ(a, b); }
//
// Every TEST runs; a failed CHECK prints its file, line and values, and the test goes on.
// rg_tests' exit code is 0 only when every check passed.

#include <cstdint>
#include <cstdio>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

namespace rgtest
{

struct Case
{
    const char *name;
    void (*run)();
};

inline std::vector<Case> &cases()
{
    static std::vector<Case> all;
    return all;
}

struct Register
{
    Register(const char *name, void (*run)())
    {
        cases().push_back({name, run});
    }
};

inline int &failures()
{
    static int count = 0;
    return count;
}

inline void fail(const char *file, int line, const std::string &what)
{
    ++failures();
    std::printf("    FAIL %s:%d: %s\n", file, line, what.c_str());
}

template <typename T>
std::string show(const T &value)
{
    std::ostringstream out;
    if constexpr (std::is_same_v<T, bool>)
        out << (value ? "true" : "false");
    else if constexpr (std::is_enum_v<T>)
        out << static_cast<long long>(value);
    else if constexpr (std::is_same_v<T, uint8_t> || std::is_same_v<T, int8_t>)
        out << static_cast<int>(value);
    else
        out << value;
    return out.str();
}

} // namespace rgtest

#define TEST(name)                                                                                                    \
    static void name();                                                                                               \
    static const rgtest::Register name##_registered(#name, &name);                                                   \
    static void name()

#define CHECK(condition)                                                                                              \
    do                                                                                                                \
    {                                                                                                                 \
        if (!(condition))                                                                                             \
            rgtest::fail(__FILE__, __LINE__, "CHECK(" #condition ")");                                                \
    } while (0)

#define CHECK_EQ(actual, expected)                                                                                    \
    do                                                                                                                \
    {                                                                                                                 \
        const auto &rg_actual = (actual);                                                                             \
        const auto &rg_expected = (expected);                                                                         \
        if (!(rg_actual == rg_expected))                                                                              \
            rgtest::fail(__FILE__, __LINE__,                                                                          \
                         #actual " is " + rgtest::show(rg_actual) + ", expected " + rgtest::show(rg_expected));       \
    } while (0)
