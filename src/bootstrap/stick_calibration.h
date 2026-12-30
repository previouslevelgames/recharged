#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>

// A gamepad's sticks as the player calibrated them (issue #284): where each
// rests and how far it goes each way. It belongs to the controller, not to a
// profile, and comes before the profile's dead zones. C++17 and no SDL: the
// settings and the game share it.
namespace mscharged
{
// The directions a stick's range is kept in: evenly around, the first to the
// right, then clockwise (y down, as SDL reports sticks).
inline constexpr std::size_t kStickDirections = 32;
// Thousandths of the controller's own range (its axes go from -1000 to 1000).
// A stick that rests further out than kMaxStickCenter, or goes less far than
// kMinStickReach one way, is taken for a mistake.
inline constexpr int kMaxStickCenter = 400;
inline constexpr int kMinStickReach = 400, kMaxStickReach = 2000;

struct StickCalibration
{
    std::array<int, 2> center{};                // where it rests: x, y
    std::array<int, kStickDirections> reach{};  // from there to its edge; all 0: not calibrated
    bool HasCenter() const { return center[0] != 0 || center[1] != 0; }
    bool HasRange() const { return reach[0] != 0; }
    bool Any() const { return HasCenter() || HasRange(); }
    bool operator==(const StickCalibration& other) const { return center == other.center && reach == other.reach; }
    bool operator!=(const StickCalibration& other) const { return !(*this == other); }
};
// The left stick, then the right one.
using StickCalibrations = std::array<StickCalibration, 2>;

// One controller's ([stick_calibrationN] in recharged.ini). `controller` tells
// it from others (platform::GamepadCalibrationId); `name` is for the reader.
struct ControllerCalibration
{
    std::string controller, name;
    StickCalibrations sticks{};
    bool operator==(const ControllerCalibration& other) const
    {
        return controller == other.controller && name == other.name && sticks == other.sticks;
    }
    bool operator!=(const ControllerCalibration& other) const { return !(*this == other); }
};
// The oldest goes for one more.
inline constexpr std::size_t kMaxControllerCalibrations = 16;

// The sticks of `controller` in `all` (none calibrated when it is not there).
template <class List>
StickCalibrations FindStickCalibrations(const List& all, const std::string& controller)
{
    const auto it = std::find_if(all.begin(), all.end(), [&](const auto& one) { return one.controller == controller; });
    return it == all.end() || controller.empty() ? StickCalibrations{} : it->sticks;
}

// `changed` takes its controller's place in `all`, as the newest; one without
// a calibrated stick only leaves.
template <class List>
void SetStickCalibrations(List& all, const ControllerCalibration& changed)
{
    all.erase(std::remove_if(all.begin(), all.end(),
                             [&](const auto& one) { return one.controller == changed.controller; }),
              all.end());
    if (changed.controller.empty() || (!changed.sticks[0].Any() && !changed.sticks[1].Any())) return;
    if (all.size() >= kMaxControllerCalibrations)
        all.erase(all.begin(), all.end() - std::ptrdiff_t(kMaxControllerCalibrations - 1));
    all.push_back(changed);
}
} // namespace mscharged
