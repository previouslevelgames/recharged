#pragma once

// The rollback's time sync: one machine's steps and the other's keep together.
// Plain numbers in and out, so that tests/rollback_time_sync.cpp can play two
// machines with it.
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace mscharged::rollback
{
// A network's and the frames' jitter move a frame's measure by a step or two
// either way on both machines, with neither ahead of the other. Measures
// average over this long, and an average within kInStep needs nothing: acting
// on single measures had both machines slow down in turn, 2 to 5 % of a match.
constexpr float kLeadSeconds = 0.5f;
constexpr float kInStep = 0.4f;       // steps
constexpr float kPacePerStep = 0.015f; // of the time, for each step beyond that
constexpr float kMostPace = 0.1f;

// The input delay, in steps of how far ahead of need the others get this
// machine's inputs, as they report it.
constexpr float kLengthenBelow = -2.5f; // predicted for longer than two steps and a half: a step more
constexpr float kShortenAbove = 1.0f;   // early by more than a step: a step less

inline int DelayChange(float worst, int delay, int shortest, int longest)
{
    if (worst < kLengthenBelow && delay < longest) return 1;
    return worst > kShortenAbove && delay > shortest ? -1 : 0;
}

// What a machine tells another: how far ahead of need the other's inputs come
// to it, and its own input delay, in steps. In the input messages' frame word:
// the delay in the top byte, the measure in 256ths below it.
struct SyncReport
{
    float ahead;
    int delay;
};

inline std::uint32_t PackReport(const SyncReport& report)
{
    const auto measure = static_cast<std::int32_t>(std::lround(report.ahead * 256.0f));
    return (static_cast<std::uint32_t>(report.delay) << 24) | (static_cast<std::uint32_t>(measure) & 0xFFFFFFu);
}

inline SyncReport UnpackReport(std::uint32_t word)
{
    return {static_cast<float>(static_cast<std::int32_t>(word << 8) >> 8) / 256.0f, static_cast<int>(word >> 24)};
}

// A machine that cannot predict waits for each of the others' inputs, and the
// measure, which counts the steps predicted, never falls so low that they
// lengthen their delay: inputs that come just as their step is due are there
// as its frame starts, and a frame runs `steps` of them on average (0.8 at 60
// FPS, 1.7 at 30). So it says that they come some steps later than they do:
// the others' delay then grows until the inputs are here a step or so before
// they are due, which covers a connection's jitter. The same steps on top of
// the delay it tells take them out of the time sync again (StepsAheadOf).
constexpr float kMostStepsAFrame = 3.0f; // slower than 17 FPS, it is not the delay that holds the match up

inline SyncReport AskedEarlier(const SyncReport& report, float steps)
{
    const int earlier = 3 + static_cast<int>(std::ceil(std::clamp(steps, 0.0f, kMostStepsAFrame)));
    return {report.ahead - static_cast<float>(earlier), report.delay + earlier};
}

// How many steps this machine runs ahead of another one: half the difference
// between how far ahead of need its inputs come there (`there`) and the
// other's here (`ahead`), the two delays taken out.
inline float StepsAheadOf(const SyncReport& there, float ahead, int delay)
{
    return (there.ahead - ahead - static_cast<float>(delay - there.delay)) / 2;
}

// One frame of `dt` seconds. `measured`: how many steps this machine now runs
// ahead of the other (negative: behind), `average` its average, kept by the
// caller. Returns the seconds this frame's steps get on top: less than none
// for the machine ahead, some for the one behind, so that the match keeps its
// own pace while the two meet.
inline float KeepTogether(float& average, float measured, float dt)
{
    dt = std::max(dt, 0.0f);
    average += (measured - average) * std::min(dt / kLeadSeconds, 1.0f);
    const float beyond = average > kInStep ? average - kInStep : average < -kInStep ? average + kInStep : 0.0f;
    return -std::clamp(beyond * kPacePerStep, -kMostPace, kMostPace) * dt;
}
} // namespace mscharged::rollback
