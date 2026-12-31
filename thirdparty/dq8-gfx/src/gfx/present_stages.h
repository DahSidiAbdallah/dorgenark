#pragma once
// Where the presenting thread's time goes between two presents, and which
// background work ran meanwhile (Rogue Galaxy: added, issue 53: a player's
// log showed one long frame in every 60 and nothing told what held it).
//
// Each stage counts only its own time: one inside another stops the outer
// one's clock. What no stage names is Game: the presenter's loop with nothing
// to show yet.

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <string>
#include <thread>

namespace dq8::gfx::stages {

enum class Stage : uint8_t { Game, Events, Ours, Achievements, Reads, Lock, Card, Report, Draw, Screen, Overlay, HandOver, Count };
constexpr size_t kStages = static_cast<size_t>(Stage::Count);

// Work on other threads that touches the disk.
enum class Job : uint8_t { LogWrite, LogCheck, Badges, Count };
constexpr size_t kJobs = static_cast<size_t>(Job::Count);

using Steady = std::chrono::steady_clock;

struct Clock {
    Stage now = Stage::Game;
    Steady::time_point since = Steady::now();
    std::array<int64_t, kStages> nanos{};
    // The longest the loop went without coming round while in no stage.
    int64_t longestAway = 0;
    Steady::time_point pass = Steady::now();
    int64_t namedAtPass = 0;
};

inline Clock &clock() {
    static thread_local Clock clock;
    return clock;
}

inline void enter(Stage stage) {
    Clock &c = clock();
    const Steady::time_point now = Steady::now();
    c.nanos[static_cast<size_t>(c.now)] += std::chrono::duration_cast<std::chrono::nanoseconds>(now - c.since).count();
    c.since = now;
    c.now = stage;
}

// RG_TEST_STALL=screen:45 (or card, events, ours, handover, away): holds that stage for 45 ms
// every two seconds, to see that the [stutter] lines name it.
inline void testStall(const char *name) {
    static const std::string wanted = [] {
        const char *value = std::getenv("RG_TEST_STALL");
        return std::string(value ? value : "");
    }();
    if (wanted.empty())
        return;
    const size_t cut = wanted.find(':');
    if (cut == std::string::npos || wanted.compare(0, cut, name) != 0)
        return;
    static Steady::time_point last = Steady::now();
    const Steady::time_point now = Steady::now();
    if (now - last < std::chrono::seconds(2))
        return;
    last = now;
    std::this_thread::sleep_for(std::chrono::milliseconds(std::atoi(wanted.c_str() + cut + 1)));
}

class Scope {
public:
    explicit Scope(Stage stage) : m_before(clock().now) { enter(stage); }
    ~Scope() { enter(m_before); }
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

private:
    Stage m_before;
};

// Once a pass of the presenter's loop.
inline void pass() {
    Clock &c = clock();
    enter(c.now);
    const Steady::time_point now = c.since;
    int64_t named = 0;
    for (size_t i = 1; i < kStages; ++i)
        named += c.nanos[i];
    const int64_t all = std::chrono::duration_cast<std::chrono::nanoseconds>(now - c.pass).count();
    c.longestAway = std::max(c.longestAway, all - std::max<int64_t>(0, named - c.namedAtPass));
    c.pass = now;
    c.namedAtPass = named;
}

struct Taken {
    std::array<double, kStages> ms{};
    double awayMs = 0.0;
};

// The time since the last call, by stage.
inline Taken take() {
    pass(); // the pass this present came in counts too
    Clock &c = clock();
    Taken taken;
    int64_t named = 0;
    for (size_t i = 0; i < kStages; ++i) {
        taken.ms[i] = static_cast<double>(c.nanos[i]) / 1e6;
        if (i != 0)
            named += c.nanos[i];
    }
    taken.awayMs = static_cast<double>(c.longestAway) / 1e6;
    c.nanos.fill(0);
    c.longestAway = 0;
    c.namedAtPass -= named;
    return taken;
}

struct JobTime {
    std::atomic<int64_t> began{0}, ended{0};
};

inline std::array<JobTime, kJobs> &jobs() {
    static std::array<JobTime, kJobs> all;
    return all;
}

inline int64_t nowNanos() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Steady::now().time_since_epoch()).count();
}

class JobScope {
public:
    explicit JobScope(Job job) : m_time(jobs()[static_cast<size_t>(job)]) {
        m_time.began.store(nowNanos(), std::memory_order_relaxed);
    }
    ~JobScope() { m_time.ended.store(nowNanos(), std::memory_order_relaxed); }
    JobScope(const JobScope &) = delete;
    JobScope &operator=(const JobScope &) = delete;

private:
    JobTime &m_time;
};

// How long the job ran within the last `nanos`, in ms; 0 when it did not.
inline double jobMs(Job job, int64_t nanos) {
    const JobTime &time = jobs()[static_cast<size_t>(job)];
    const int64_t now = nowNanos(), from = now - nanos;
    const int64_t began = time.began.load(std::memory_order_relaxed);
    const int64_t ended = time.ended.load(std::memory_order_relaxed);
    if (began == 0)
        return 0.0;
    const int64_t until = ended < began ? now : ended;
    return until <= from ? 0.0 : static_cast<double>(until - std::max(began, from)) / 1e6;
}

} // namespace dq8::gfx::stages
