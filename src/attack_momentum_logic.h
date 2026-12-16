#pragma once

#include <algorithm>
#include <cmath>

// A blow struck on the run carries the run into it, on plain numbers so tests/ runs it.
// Speeds are units a second on the ground (20 units a metre).
namespace rg::momentum::logic
{

constexpr float kCarrySeconds = 0.34f;
constexpr float kFastest = 200.0f; // about the sprint's own pace
constexpr float kLeastRun = 45.0f; // slower than this the blow starts from standing
constexpr float kStepIn = 80.0f;   // the next blows of a string, the stick held
constexpr float kReach = 32.0f;    // this near the target there is nothing to close
constexpr float kQuickest = 0.3f;  // how much faster a blow at full sprint swings

struct Carry
{
    float speed = 0.0f; // as the blow began
    float age = kCarrySeconds;
};

// A blow begins: `running` the speed just before it, `first` the string's first.
inline void begin(Carry &carry, float running, bool first, bool stickHeld)
{
    const float speed = first ? (running >= kLeastRun ? running : 0.0f) : stickHeld ? kStepIn : 0.0f;
    carry.speed = std::min(speed, kFastest);
    carry.age = carry.speed > 0.0f ? 0.0f : kCarrySeconds;
}

// How far this frame moves the fighter: the speed eases to nothing. `gap` is the way to the
// locked target, negative for none: the carry stops short of it, never through.
inline float step(Carry &carry, float seconds, float gap)
{
    if (carry.age >= kCarrySeconds || seconds <= 0.0f)
    {
        return 0.0f;
    }
    const float left = 1.0f - carry.age / kCarrySeconds;
    carry.age += seconds;
    const float way = carry.speed * left * left * seconds;
    return gap < 0.0f ? way : std::clamp(way, 0.0f, std::max(0.0f, gap - kReach));
}

// How much quicker the first blow swings, by the speed it was struck at.
inline float swing(float speed)
{
    return 1.0f + kQuickest * std::clamp((speed - kLeastRun) / (kFastest - kLeastRun), 0.0f, 1.0f);
}

} // namespace rg::momentum::logic
