#pragma once

// The rollback's time sync: one machine's steps and the other's keep together.
// Plain numbers in and out, so that tests/rollback_time_sync.cpp can play two
// machines with it.
#include <algorithm>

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
