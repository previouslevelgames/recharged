#include "platform/nunchuk_pointer.h"

#include "platform/gamepad_bindings.h"

#include <algorithm>
#include <cmath>

namespace mscharged::platform {
namespace {
using Vector = std::array<float, 3>;
using Rotation = std::array<float, 4>; // a unit quaternion, w first
// Pushed all the way, the stick crosses the picture's width in 0.8 s at 100 %,
// as a gamepad's does (GamepadPointer in desktop_wpad.cpp).
constexpr float kPicturesPerSecond = 1.25f;
// A real stick rests and ends where the game itself says: 15 and 71 counts.
constexpr int kStickStart = kNunchukStickDeadCounts;
constexpr int kStickFull = kNunchukStickDeadCounts + kNunchukStickReachCounts;
constexpr float kLongestStep = 0.1f; // between two reports; longer is a pause
constexpr float kGravitySeconds = 0.1f;
// Radians a second. Over the 80 ms the game's shake detection looks back, the
// faster one changes the reading by 0.5 g; a shake needs 1.33.
constexpr float kToLevel = 6.2831853f, kToReal = 1.5707963f;

Vector Unit(const Vector& v) {
    const float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    return {v[0] / length, v[1] / length, v[2] / length};
}
// First `a`, then `b`.
Rotation Then(const Rotation& a, const Rotation& b) {
    return {b[0] * a[0] - b[1] * a[1] - b[2] * a[2] - b[3] * a[3], b[0] * a[1] + b[1] * a[0] + b[2] * a[3] - b[3] * a[2],
            b[0] * a[2] - b[1] * a[3] + b[2] * a[0] + b[3] * a[1], b[0] * a[3] + b[1] * a[2] - b[2] * a[1] + b[3] * a[0]};
}
Rotation Back(const Rotation& r) { return {r[0], -r[1], -r[2], -r[3]}; }
Vector Turn(const Vector& v, const Rotation& r) {
    const auto turned = Then(Then(Back(r), {0, v[0], v[1], v[2]}), r);
    return {turned[1], turned[2], turned[3]};
}
// The part of `whole` that turns by at most `angle`; true: all of it.
bool Limit(Rotation& whole, float angle) {
    if (whole[0] < 0) for (float& part : whole) part = -part; // the short way
    const float sine = std::sqrt(whole[1] * whole[1] + whole[2] * whole[2] + whole[3] * whole[3]);
    const float full = 2 * std::atan2(sine, whole[0]);
    if (full <= angle) return true;
    const float scale = std::sin(angle / 2) / sine;
    whole = {std::cos(angle / 2), whole[1] * scale, whole[2] * scale, whole[3] * scale};
    return false;
}
// Turns a Remote with `up` level, the short way; one held upside down rolls
// over first, which KPAD can follow (tipped over its end, it cannot).
Rotation Levels(Vector up, bool over) {
    Rotation roll{1, 0, 0, 0};
    if (over) {
        roll = {0, 0, 1, 0};
        up = {-up[0], up[1], -up[2]};
    }
    // Half way between `up` and level: (1 + cos, axis * sin), of length 1.
    const float length = std::sqrt(2 + 2 * up[2]);
    return Then(roll, {(1 + up[2]) / length, up[1] / length, -up[0] / length, 0});
}
} // namespace

void MoveNunchukPointer(NunchukPointer& pointer, int stick_x, int stick_y, bool wanted, bool held, int speed,
                        float seconds) {
    if (!wanted || !pointer.wanted) pointer.x = pointer.y = 0.5f;
    else if (!held) {
        const StickTilt tilt = ApplyStickDeadzones(stick_x / 100.0f, -stick_y / 100.0f, kStickStart, kStickFull);
        const float step = kPicturesPerSecond * float(speed) / 100.0f * std::clamp(seconds, 0.0f, kLongestStep);
        pointer.x = std::clamp(pointer.x + tilt.x * step, 0.0f, 1.0f);
        pointer.y = std::clamp(pointer.y + tilt.y * step, 0.0f, 1.0f);
    }
    pointer.wanted = wanted;
}

std::array<float, 3> RemoteLevel::Update(const std::array<float, 3>& sample, bool level, float seconds) {
    seconds = std::clamp(seconds, 0.0f, kLongestStep);
    // Only a Remote that is not being swung shows where up is.
    const float length = std::sqrt(sample[0] * sample[0] + sample[1] * sample[1] + sample[2] * sample[2]);
    if (length > 0.5f && length < 1.5f) {
        const Vector up = Unit(sample);
        if (!gravity_) gravity_ = up;
        const float part = 1 - std::exp(-seconds / kGravitySeconds);
        Vector mixed;
        for (int n = 0; n < 3; ++n) mixed[n] = (*gravity_)[n] + (up[n] - (*gravity_)[n]) * part;
        if (std::abs(mixed[0]) + std::abs(mixed[1]) + std::abs(mixed[2]) > 0.01f) gravity_ = Unit(mixed);
        if (std::abs((*gravity_)[2]) > 0.2f) over_ = (*gravity_)[2] < 0;
    }
    if (level && gravity_) {
        const Rotation target = Levels(*gravity_, over_);
        Rotation left = Then(Back(turn_), target);
        level_ = level_ || Limit(left, kToLevel * seconds);
        turn_ = level_ ? target : Then(turn_, left);
    } else {
        level_ = false;
        Rotation gone = turn_;
        turn_ = Limit(gone, kToReal * seconds) ? Rotation{1, 0, 0, 0} : Then(turn_, Back(gone));
        if (turn_ == Rotation{1, 0, 0, 0}) return sample;
    }
    return Turn(sample, turn_);
}
} // namespace mscharged::platform
