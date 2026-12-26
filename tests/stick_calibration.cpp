// Calibrated gamepad sticks (#284): what a raw position means with a centre
// and an edge, and measuring both.
#include "platform/stick_calibration.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

using namespace mscharged;
using namespace mscharged::platform;

namespace {
constexpr float kTurn = 6.283185307f;
int checks = 0;
void Require(bool condition, const std::string& message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}
bool Near(float a, float b, float allowed = 0.002f) { return std::abs(a - b) <= allowed; }
std::string Text(StickTilt at) { return std::to_string(at.x) + "/" + std::to_string(at.y); }
float Length(StickTilt at) { return std::hypot(at.x, at.y); }

// A worn stick: where it rests and how far its edge is from the controller's
// own zero towards `angle`.
struct WornStick {
    float x, y;
    std::function<float(float)> edge;
    StickTilt At(float angle, float part) const {
        const float ex = edge(angle) * std::cos(angle), ey = edge(angle) * std::sin(angle);
        return {x + (ex - x) * part, y + (ey - y) * part};
    }
};
// Rolled round once or more, `steps` positions a turn.
StickCalibration Rolled(const StickCalibration& from, const WornStick& stick, int steps, float turns = 1.1f) {
    StickRangeTrace trace(from);
    for (int n = 0; n <= int(float(steps) * turns); ++n) trace.Add(stick.At(kTurn * float(n) / float(steps), 1));
    const auto result = trace.Result();
    Require(result.has_value(), "A whole roll gives a range, known " + std::to_string(trace.Percent()) + " %");
    return *result;
}

void Uncalibrated() {
    const StickCalibration none;
    for (const StickTilt at : {StickTilt{0, 0}, {0.1f, -0.2f}, {1, 0}, {0.9f, 0.9f}, {-1, -1}}) {
        const auto same = CalibratedStick(none, at.x, at.y);
        Require(same.x == at.x && same.y == at.y, "Without a calibration nothing changes: " + Text(same));
    }
    Require(StickCalibrationText(none) == "the controller's own", "Its text");
}

void CenterOnly() {
    StickCalibration off;
    off.center = {100, -50};
    Require(Length(CalibratedStick(off, 0.1f, -0.05f)) < 0.001f, "The new centre is 0");
    for (int n = 0; n < 64; ++n) {
        const float angle = kTurn * float(n) / 64;
        const auto edge = CalibratedStick(off, std::cos(angle), std::sin(angle));
        Require(Near(Length(edge), 1), "The controller's own edge stays full tilt: " + Text(edge));
        const auto half = CalibratedStick(off, 0.1f + (std::cos(angle) - 0.1f) / 2, -0.05f + (std::sin(angle) + 0.05f) / 2);
        Require(Near(Length(half), 0.5f), "Half way from the centre is half: " + Text(half));
    }
    // The corners of the axes' square lie past the circle.
    Require(Near(Length(CalibratedStick(off, 1, 1)), 1), "Never more than full tilt");
}

void Range() {
    // Off centre, an edge that is short to the right and past the circle at
    // the top, as worn or square-gated sticks have it.
    const WornStick worn{0.08f, 0.05f, [](float angle) { return 0.85f + 0.12f * std::sin(3 * angle); }};
    StickCalibration centered;
    centered.center = {80, 50};
    const auto calibration = Rolled(centered, worn, 90);
    Require(calibration.center == centered.center && calibration.HasRange(), "The range keeps the centre");
    for (int n = 0; n < 128; ++n) {
        const float angle = kTurn * float(n) / 128;
        const auto at = worn.At(angle, 1), edge = CalibratedStick(calibration, at.x, at.y);
        Require(Near(Length(edge), 1, 0.012f), "Its edge is full tilt everywhere: " + std::to_string(Length(edge)));
        const auto to = worn.At(angle, 0.5f), half = CalibratedStick(calibration, to.x, to.y);
        // 2 % over: the edge is taken a little closer in than measured.
        Require(Near(Length(half), 0.51f, 0.012f), "Half way is half: " + std::to_string(Length(half)));
        // The direction seen from where the stick rests.
        const float turned = std::remainder(std::atan2(half.y, half.x) - std::atan2(to.y - 0.05f, to.x - 0.08f), kTurn);
        Require(std::abs(turned) < 0.002f, "The direction stays");
    }
    Require(Length(CalibratedStick(calibration, 0.08f, 0.05f)) < 0.001f, "It rests at 0");
    Require(StickCalibrationText(calibration).find("center +8.0/+5.0 %, range ") == 0,
            "Its text: " + StickCalibrationText(calibration));
    // A drifting stick again, in a square gate: 1 along the axes, up to 1.41 between.
    const WornStick square{0, 0, [](float angle) { return 1 / std::max(std::abs(std::cos(angle)), std::abs(std::sin(angle))); }};
    const auto gate = Rolled({}, square, 128);
    Require(Near(Length(CalibratedStick(gate, 0.7f, 0.7f)), 0.71f, 0.02f), "The square's corner counts as its edge");
    Require(Near(Length(CalibratedStick(gate, 1, 0)), 1), "And its sides");
}

void Trace() {
    StickRangeTrace none;
    Require(none.Percent() == 0 && !none.Result(), "Nothing rolled, no range");
    const WornStick round{0, 0, [](float) { return 0.9f; }};
    StickRangeTrace half;
    for (int n = 0; n <= 40; ++n) half.Add(round.At(kTurn / 2 * float(n) / 40, 1));
    Require(half.Percent() > 45 && half.Percent() < 60 && !half.Result(), "Half a roll is half a range");
    // Fast: 12 positions a turn is the longest step that is joined.
    Rolled({}, round, 13);
    // Both ways round, and across the first direction.
    StickRangeTrace back;
    for (int n = 0; n <= 100; ++n) back.Add(round.At(0.3f - kTurn * float(n) / 90, 1));
    Require(back.Result().has_value() && back.Known() == 0xFFFFFFFFu, "Rolled the other way too");
    // Straight across is no roll, and a stick at rest measures nothing.
    StickRangeTrace across;
    for (int n = 0; n < 50; ++n) {
        across.Add({n % 2 ? 0.9f : -0.9f, 0});
        across.Add({0, 0.02f});
    }
    Require(across.Percent() == 0, "Flicking from side to side measures nothing");
    // Only the furthest counts, so a second, sloppier roll changes nothing.
    StickRangeTrace twice;
    for (int n = 0; n <= 100; ++n) twice.Add(round.At(kTurn * float(n) / 90, 1));
    const auto once = twice.Result();
    for (int n = 0; n <= 100; ++n) twice.Add(round.At(kTurn * float(n) / 90, 0.7f));
    Require(once && once == twice.Result(), "The furthest counts");
    Require(once->reach[0] == int(std::lround(0.9f * 0.98f * 1000)), "Taken 2 % closer in");
    // A stick that goes nowhere near far enough one way.
    const WornStick broken{0, 0, [](float angle) { return std::cos(angle) > 0.9f ? 0.3f : 0.9f; }};
    StickRangeTrace short_side;
    for (int n = 0; n <= 200; ++n) short_side.Add(broken.At(kTurn * float(n) / 90, 1));
    Require(!short_side.Result() && short_side.Percent() < 100, "A stick short of 40 % one way has no range");
}

void Moved() {
    const WornStick worn{0, 0, [](float angle) { return 0.9f + 0.05f * std::cos(2 * angle); }};
    const auto before = Rolled({}, worn, 120);
    const auto after = MovedStickCenter(before, 0.12f, -0.07f);
    Require(after.center == std::array<int, 2>{120, -70} && after.HasRange(), "The centre moved, the edge stayed");
    for (int n = 0; n < 96; ++n) {
        const auto at = worn.At(kTurn * float(n) / 96, 1);
        Require(Near(Length(CalibratedStick(after, at.x, at.y)), 1, 0.012f), "The same edge from the new centre");
    }
    const auto same = MovedStickCenter(before, 0, 0);
    for (std::size_t n = 0; n < kStickDirections; ++n)
        Require(std::abs(same.reach[n] - before.reach[n]) <= 1, "The same centre keeps the edge");
    // Too close to the edge for a stick: the range has to be done again.
    StickCalibration small;
    small.reach.fill(500);
    Require(!MovedStickCenter(small, 0.2f, 0).HasRange(), "A centre too close to the edge drops it");
    Require(MovedStickCenter({}, 0.2f, 0).center[0] == 200 && !MovedStickCenter({}, 0.2f, 0).HasRange(), "No edge to keep");
}

void Measure() {
    using namespace std::chrono_literals;
    const StickCenterMeasure::Clock::time_point start{1000s};
    // The left one lies at 0.1/-0.04 with a little noise, the right one is
    // still swinging back at first.
    StickCenterMeasure measure(start);
    int done_at = -1;
    for (int ms = 0; ms <= 5000 && done_at < 0; ms += 5) {
        const float noise = ms % 10 ? 0.01f : -0.01f, swing = ms < 900 ? float(900 - ms) / 900 : 0;
        if (measure.Add({StickTilt{0.1f + noise, -0.04f - noise}, StickTilt{swing, 0.02f}}, start + std::chrono::milliseconds(ms)))
            done_at = ms;
    }
    Require(done_at >= 1400 && done_at < 1700, "Over once both kept still, at " + std::to_string(done_at) + " ms");
    const auto left = measure.Center(0), right = measure.Center(1);
    Require(left && Near(left->x, 0.1f) && Near(left->y, -0.04f), "The left one's average");
    Require(right && Near(right->x, 0, 0.02f) && Near(right->y, 0.02f), "The right one after it came back");
    // Held at the edge, and never still.
    StickCenterMeasure held(start);
    done_at = -1;
    for (int ms = 0; ms <= 6000 && done_at < 0; ms += 5)
        if (held.Add({StickTilt{0.9f, 0}, StickTilt{std::sin(float(ms) / 100), 0}}, start + std::chrono::milliseconds(ms)))
            done_at = ms;
    Require(done_at == 4000, "It ends after 4 seconds, at " + std::to_string(done_at));
    Require(!held.Center(0) && !held.Center(1), "Neither gives a centre");
}

void Kept() {
    std::vector<ControllerCalibration> all;
    ControllerCalibration one{"057e:0337:port1", "Pad", {}};
    SetStickCalibrations(all, one);
    Require(all.empty(), "Nothing calibrated is not kept");
    one.sticks[1].center = {10, 20};
    SetStickCalibrations(all, one);
    for (int n = 0; n < 20; ++n) {
        ControllerCalibration more{"045e:028e:" + std::to_string(n), "More", {}};
        more.sticks[0].center = {n + 1, 0};
        SetStickCalibrations(all, more);
        if (n == 5) SetStickCalibrations(all, one); // used again: the newest
    }
    Require(all.size() == kMaxControllerCalibrations, "At most 16");
    Require(FindStickCalibrations(all, one.controller) == one.sticks, "The one set again stays longer");
    Require(FindStickCalibrations(all, "045e:028e:0") == StickCalibrations{}, "The oldest went");
    Require(FindStickCalibrations(all, "") == StickCalibrations{}, "No controller, no calibration");
    one.sticks = {};
    SetStickCalibrations(all, one);
    Require(all.size() == kMaxControllerCalibrations - 1 && FindStickCalibrations(all, one.controller) == StickCalibrations{},
            "Reset takes it out");
}
} // namespace

int main() {
    try {
        Uncalibrated();
        CenterOnly();
        Range();
        Trace();
        Moved();
        Measure();
        Kept();
        std::printf("Stick calibration: %d checks passed\n", checks);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
