#include "check.h"

#include "../thirdparty/dq8-gfx/src/gfx/prepared_store.h"

#include <atomic>
#include <chrono>

using dq8::gfx::prepared::Store;

namespace
{
int g_things[8];
void soon(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
}

TEST(prepared_ahead_is_there_when_asked)
{
    std::atomic<int> ahead{0}, late{0};
    const Store<int, int>::Make make = [&](const int &key, bool early) { ++(early ? ahead : late); return &g_things[key]; };
    Store<int, int> store;
    store.start(make, {1, 2, 1}, 2);
    for (int i = 0; i < 500 && ahead < 2; ++i)
        soon(2);
    CHECK(store.get(1, make) == &g_things[1]);
    CHECK(store.get(2, make) == &g_things[2]);
    CHECK_EQ(ahead.load(), 2); // each once, though listed twice
    CHECK_EQ(late.load(), 0);
}

TEST(prepared_one_being_made_is_waited_for_not_made_twice)
{
    std::atomic<int> made{0};
    std::atomic<bool> begun{false};
    const Store<int, int>::Make make = [&](const int &key, bool) { ++made; begun = true; soon(30); return &g_things[key]; };
    Store<int, int> store;
    store.start(make, {3}, 1);
    while (!begun)
        soon(1);
    CHECK(store.get(3, make) == &g_things[3]);
    CHECK_EQ(made.load(), 1);
}

TEST(prepared_poll_never_waits)
{
    std::atomic<bool> go{false};
    const Store<int, int>::Make make = [&](const int &key, bool) { while (!go) soon(1); return &g_things[key]; };
    Store<int, int> store;
    store.start(make, {}, 1);
    int *out = nullptr;
    CHECK(!store.poll(4, out)); // the map's: not drawn yet, and the game goes on
    CHECK(!store.poll(4, out));
    go = true;
    bool ready = false;
    for (int i = 0; i < 500 && !(ready = store.poll(4, out)); ++i)
        soon(2);
    CHECK(ready && out == &g_things[4]);
}

TEST(prepared_refusals_ahead_are_tried_again_when_wanted)
{
    std::atomic<int> ahead{0};
    const Store<int, int>::Make make = [&](const int &key, bool early) { if (early) { ++ahead; return static_cast<int *>(nullptr); } return &g_things[key]; };
    Store<int, int> store;
    store.start(make, {5}, 1);
    while (ahead == 0)
        soon(1);
    CHECK(store.get(5, make) == &g_things[5]);
    int tries = 0, given = 0;
    const Store<int, int>::Make never = [&](const int &, bool) { ++tries; return static_cast<int *>(nullptr); };
    Store<int, int> keeps(true);
    CHECK(!keeps.get(6, never) && !keeps.get(6, never));
    CHECK_EQ(tries, 1);
    store.clear([&](int *) { ++given; });
    CHECK_EQ(given, 1);
    CHECK_EQ(store.size(), size_t(0));
}
