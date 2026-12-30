#pragma once

#include "bootstrap/stick_calibration.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

// Calibrated gamepad sticks (issue #284): what a stick's raw position means
// with its controller's calibration, and measuring one on the game's STICK
// CALIBRATION page. Positions are SDL's: -1..1 on each axis, y down.
namespace mscharged::platform {
struct StickTilt {
    float x = 0, y = 0;
};
// How far the stick goes from where it rests towards (x, y), as a length in
// the controller's own range. The calibrated edge is the outline through its
// kStickDirections points; without one it is the circle of the controller's
// own range, seen from the calibrated centre.
float StickReach(const StickCalibration& calibration, float x, float y);
// A raw position with the calibration: 0 where the stick rests, length 1 at
// its edge in every direction. Unchanged without a calibration.
StickTilt CalibratedStick(const StickCalibration& calibration, float x, float y);
// The calibration with its centre at raw (x, y). The edge stays where it is
// on the controller; it goes when the new centre is too close to it.
StickCalibration MovedStickCenter(const StickCalibration& calibration, float x, float y);
// For the log: "center +10.2/-0.4 %, range 78-100 %".
std::string StickCalibrationText(const StickCalibration& calibration);

// Set center: both sticks are let go and measured. A stick counts once it has
// kept still for kStickCenterStill; the wait ends when both have, or after
// kStickCenterWait.
inline constexpr std::chrono::milliseconds kStickCenterSettle{400}, kStickCenterStill{600}, kStickCenterWait{4000};
// A resting stick's noise, in the controller's own range.
inline constexpr float kStickCenterNoise = 0.04f;
class StickCenterMeasure {
public:
    using Clock = std::chrono::steady_clock;
    explicit StickCenterMeasure(Clock::time_point now) : start_(now) {}
    // Both sticks' raw positions now; true once the measuring is over.
    bool Add(const std::array<StickTilt, 2>& raw, Clock::time_point now);
    // Where a stick rests; none when it moved or rests implausibly far out.
    std::optional<StickTilt> Center(int stick) const;
private:
    struct Stick {
        Clock::time_point since{};
        float low[2]{}, high[2]{};
        double sum[2]{};
        int count = 0;
        std::optional<StickTilt> center;
    };
    Clock::time_point start_;
    std::array<Stick, 2> sticks_{};
};

// Calibrate range: a stick is rolled round its edge; the furthest it went in
// each direction counts. Between two positions the straight line does, so a
// quick roll leaves no gaps.
class StickRangeTrace {
public:
    StickRangeTrace() = default;
    // Measured from the calibration's centre.
    explicit StickRangeTrace(const StickCalibration& calibration);
    void Add(StickTilt raw);
    // The directions the edge is known in (bit n: direction n), and how many
    // of them there are, in percent.
    std::uint32_t Known() const;
    int Percent() const;
    // From the centre to the furthest position in each direction (0: none).
    const std::array<float, kStickDirections>& Reach() const { return reach_; }
    // The calibration with this edge; none until every direction is known.
    // The edge is taken a little closer in than measured, so that the stick
    // reaches it every time.
    std::optional<StickCalibration> Result() const;
private:
    StickCalibration calibration_{};
    std::array<float, kStickDirections> reach_{};
    StickTilt last_{};
    bool has_last_ = false;
};
} // namespace mscharged::platform
