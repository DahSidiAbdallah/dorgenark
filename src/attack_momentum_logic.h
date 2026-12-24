#pragma once

#include <algorithm>
#include <cmath>

// A blow struck on the run carries the run into it, on plain numbers so tests/ runs it.
// Speeds are units a second on the ground (20 units a metre).
namespace rg::momentum::logic
{

constexpr float kCarrySeconds = 0.30f;
constexpr float kFastest = 200.0f; // about the sprint's own pace
constexpr float kLeastRun = 45.0f; // slower than this the blow starts from standing
constexpr float kStepIn = 55.0f;   // the next blows of a string, the stick held: at its quickest
constexpr float kReach = 32.0f;    // this near the target there is nothing to close
constexpr float kEaseIn = 14.0f;   // how softly it settles there: of the way left, a second
constexpr float kQuickest = 0.3f;  // how much faster a blow at full sprint swings

struct Carry
{
    float speed = 0.0f; // as the blow began
    float age = kCarrySeconds;
    bool stepping = false; // a step in from standing, not a run going on
};

// A blow begins: `running` the speed just before it, `first` the string's first.
inline void begin(Carry &carry, float running, bool first, bool stickHeld)
{
    const float speed = first ? (running >= kLeastRun ? running : 0.0f) : stickHeld ? kStepIn : 0.0f;
    carry.speed = std::min(speed, kFastest);
    carry.age = carry.speed > 0.0f ? 0.0f : kCarrySeconds;
    carry.stepping = !first;
}

// The speed's part left at `part` (0 to 1) of the carry. A run starts at its own pace and both
// lets go and stops softly (it used to brake at once: Dah, "could be smoother"); a step in
// from standing swells first.
constexpr float pace(float part, bool stepping)
{
    const float left = 1.0f - part;
    return stepping ? 6.75f * part * left * left : left * left * (1.0f + 2.0f * part);
}

// Which way the carry goes: as the run went, turning to the blow's own way as it eases out.
// A blow struck back the way they came goes its own way at once.
struct Way
{
    float x = 0.0f, z = 0.0f;
};
inline Way turned(Way run, Way blow, float part)
{
    if (run.x * blow.x + run.z * blow.z <= 0.0f)
    {
        return blow;
    }
    const float by = std::clamp(part * 2.0f, 0.0f, 1.0f);
    const Way mixed{run.x + (blow.x - run.x) * by, run.z + (blow.z - run.z) * by};
    const float length = std::hypot(mixed.x, mixed.z);
    return length > 0.001f ? Way{mixed.x / length, mixed.z / length} : blow;
}

// How far this frame moves the fighter: the speed eases to nothing. `gap` is the way to the
// locked target, negative for none: the carry stops short of it, never through.
inline float step(Carry &carry, float seconds, float gap)
{
    if (carry.age >= kCarrySeconds || seconds <= 0.0f)
    {
        return 0.0f;
    }
    // At the frame's middle, so 30 and 60 frames a second go as far.
    const float part = std::min(1.0f, (carry.age + seconds * 0.5f) / kCarrySeconds);
    carry.age += seconds;
    const float way = carry.speed * pace(part, carry.stepping) * seconds;
    return gap < 0.0f ? way : std::clamp(way, 0.0f, std::max(0.0f, gap - kReach) * (1.0f - std::exp(-kEaseIn * seconds)));
}

// How much quicker the first blow swings, by the speed it was struck at.
inline float swing(float speed)
{
    return 1.0f + kQuickest * std::clamp((speed - kLeastRun) / (kFastest - kLeastRun), 0.0f, 1.0f);
}

} // namespace rg::momentum::logic
