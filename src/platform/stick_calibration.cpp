#include "platform/stick_calibration.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mscharged::platform {
namespace {
constexpr float kTurn = 6.283185307f;
constexpr float kStep = kTurn / float(kStickDirections);
// Two positions of a rolled stick further apart than this are not joined: the
// line between them would cut far inside the edge.
constexpr float kLongestStep = kTurn / 12;
// The calibrated edge, of the one measured.
constexpr float kEdgeMargin = 0.98f;

float Angle(float x, float y) {
    const float angle = std::atan2(y, x);
    return angle < 0 ? angle + kTurn : angle;
}
// Where the ray at `angle` meets the line from (r1, a1) to (r2, a2), all from
// the centre, a1 <= angle <= a2 less than half a turn apart.
float OnLine(float r1, float a1, float r2, float a2, float angle) {
    const float across = r1 * std::sin(angle - a1) + r2 * std::sin(a2 - angle);
    return across > 1e-6f ? r1 * r2 * std::sin(a2 - a1) / across : std::min(r1, r2);
}
std::array<float, 2> Center(const StickCalibration& calibration) {
    return {calibration.center[0] / 1000.0f, calibration.center[1] / 1000.0f};
}
} // namespace

float StickReach(const StickCalibration& calibration, float x, float y) {
    const float length = std::hypot(x, y);
    if (!(length > 0)) return 1;
    if (calibration.HasRange()) {
        const float angle = Angle(x, y);
        const auto from = std::min(std::size_t(angle / kStep), kStickDirections - 1);
        return OnLine(calibration.reach[from] / 1000.0f, float(from) * kStep,
                      calibration.reach[(from + 1) % kStickDirections] / 1000.0f, float(from + 1) * kStep, angle);
    }
    // From the centre c to the circle of radius 1: |c + t d| = 1.
    const auto center = Center(calibration);
    const float along = (center[0] * x + center[1] * y) / length;
    return -along + std::sqrt(std::max(0.0f, along * along + 1 - center[0] * center[0] - center[1] * center[1]));
}

StickTilt CalibratedStick(const StickCalibration& calibration, float x, float y) {
    if (!calibration.Any()) return {x, y};
    const auto center = Center(calibration);
    x -= center[0];
    y -= center[1];
    const float length = std::hypot(x, y);
    if (!(length > 0)) return {};
    const float scale = std::min(1.0f, length / std::max(StickReach(calibration, x, y), 0.01f)) / length;
    return {x * scale, y * scale};
}

StickCalibration MovedStickCenter(const StickCalibration& calibration, float x, float y) {
    StickCalibration moved;
    moved.center = {int(std::lround(std::clamp(x, -1.0f, 1.0f) * 1000)), int(std::lround(std::clamp(y, -1.0f, 1.0f) * 1000))};
    if (!calibration.HasRange()) return moved;
    // The old edge's points seen from the new centre.
    const auto from = Center(calibration), to = Center(moved);
    std::array<StickTilt, kStickDirections> edge;
    for (std::size_t n = 0; n < edge.size(); ++n) {
        const float reach = calibration.reach[n] / 1000.0f, angle = float(n) * kStep;
        edge[n] = {from[0] - to[0] + reach * std::cos(angle), from[1] - to[1] + reach * std::sin(angle)};
    }
    for (std::size_t n = 0; n < edge.size(); ++n) {
        const float dx = std::cos(float(n) * kStep), dy = std::sin(float(n) * kStep);
        // The furthest crossing of the ray with the outline.
        float reach = 0;
        for (std::size_t k = 0; k < edge.size(); ++k) {
            const auto a = edge[k], b = edge[(k + 1) % edge.size()];
            const float side_a = dx * a.y - dy * a.x, side_b = dx * b.y - dy * b.x;
            if ((side_a > 0) == (side_b > 0)) continue;
            const float t = side_a / (side_a - side_b);
            reach = std::max(reach, dx * (a.x + t * (b.x - a.x)) + dy * (a.y + t * (b.y - a.y)));
        }
        const int kept = int(std::lround(reach * 1000));
        if (kept < kMinStickReach || kept > kMaxStickReach) {
            moved.reach = {};
            return moved;
        }
        moved.reach[n] = kept;
    }
    return moved;
}

std::string StickCalibrationText(const StickCalibration& calibration) {
    if (!calibration.Any()) return "the controller's own";
    char text[96];
    std::snprintf(text, sizeof text, "center %+.1f/%+.1f %%", calibration.center[0] / 10.0, calibration.center[1] / 10.0);
    std::string result = text;
    if (calibration.HasRange()) {
        const auto [low, high] = std::minmax_element(calibration.reach.begin(), calibration.reach.end());
        std::snprintf(text, sizeof text, ", range %.0f-%.0f %%", *low / 10.0, *high / 10.0);
        result += text;
    }
    return result;
}

bool StickCenterMeasure::Add(const std::array<StickTilt, 2>& raw, Clock::time_point now) {
    if (now - start_ < kStickCenterSettle) return false;
    bool all = true;
    for (std::size_t n = 0; n < sticks_.size(); ++n) {
        auto& stick = sticks_[n];
        if (stick.center) continue;
        const float at[2]{raw[n].x, raw[n].y};
        for (int axis = 0; axis < 2; ++axis) {
            stick.low[axis] = stick.count ? std::min(stick.low[axis], at[axis]) : at[axis];
            stick.high[axis] = stick.count ? std::max(stick.high[axis], at[axis]) : at[axis];
        }
        if (stick.high[0] - stick.low[0] > kStickCenterNoise || stick.high[1] - stick.low[1] > kStickCenterNoise)
            stick = {}; // it moved: from here again
        if (!stick.count) {
            stick.since = now;
            for (int axis = 0; axis < 2; ++axis) stick.low[axis] = stick.high[axis] = at[axis];
        }
        for (int axis = 0; axis < 2; ++axis) stick.sum[axis] += at[axis];
        ++stick.count;
        if (now - stick.since >= kStickCenterStill)
            stick.center = StickTilt{float(stick.sum[0] / stick.count), float(stick.sum[1] / stick.count)};
        all = all && stick.center;
    }
    return all || now - start_ >= kStickCenterWait;
}

std::optional<StickTilt> StickCenterMeasure::Center(int stick) const {
    const auto& center = sticks_[std::size_t(stick)].center;
    if (!center || std::abs(center->x) * 1000 > kMaxStickCenter || std::abs(center->y) * 1000 > kMaxStickCenter)
        return std::nullopt;
    return center;
}

StickRangeTrace::StickRangeTrace(const StickCalibration& calibration) { calibration_.center = calibration.center; }

void StickRangeTrace::Add(StickTilt raw) {
    const auto center = Center(calibration_);
    const StickTilt at{raw.x - center[0], raw.y - center[1]};
    const auto last = last_;
    const bool joined = has_last_;
    last_ = at;
    const float length = std::hypot(at.x, at.y);
    has_last_ = length * 1000 * kEdgeMargin >= kMinStickReach;
    if (!joined || !has_last_) return;
    const float last_length = std::hypot(last.x, last.y);
    // The smaller turn from `last` to `at`, always taken the positive way.
    float from = Angle(last.x, last.y), turn = Angle(at.x, at.y) - from, r1 = last_length, r2 = length;
    if (turn > kTurn / 2) turn -= kTurn;
    if (turn < -kTurn / 2) turn += kTurn;
    if (turn < 0) {
        from += turn;
        turn = -turn;
        std::swap(r1, r2);
    }
    if (turn > kLongestStep || turn <= 0) return;
    if (from < 0) from += kTurn;
    for (auto n = std::size_t(std::ceil(from / kStep)); float(n) * kStep <= from + turn; ++n) {
        auto& reach = reach_[n % kStickDirections];
        reach = std::max(reach, OnLine(r1, from, r2, from + turn, float(n) * kStep));
    }
}

std::uint32_t StickRangeTrace::Known() const {
    static_assert(kStickDirections <= 32);
    std::uint32_t known = 0;
    for (std::size_t n = 0; n < reach_.size(); ++n)
        if (std::lround(reach_[n] * kEdgeMargin * 1000) >= kMinStickReach) known |= std::uint32_t(1) << n;
    return known;
}

int StickRangeTrace::Percent() const {
    int count = 0;
    for (auto known = Known(); known; known &= known - 1) ++count;
    return count * 100 / int(kStickDirections);
}

std::optional<StickCalibration> StickRangeTrace::Result() const {
    if (Percent() < 100) return std::nullopt;
    auto result = calibration_;
    for (std::size_t n = 0; n < reach_.size(); ++n)
        result.reach[n] = std::min(int(std::lround(reach_[n] * kEdgeMargin * 1000)), kMaxStickReach);
    return result;
}
} // namespace mscharged::platform
