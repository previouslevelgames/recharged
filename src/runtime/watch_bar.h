#pragma once

#include "runtime/fps_overlay_layout.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace mscharged::runtime {

// A watched match's buttons in the bottom-right corner, for the mouse: OPTIONS
// (F1), and before it for a replay (not a live match) pause, 1x, 2x and 4x.
enum WatchButton { kWatchPause, kWatchNormal, kWatchDouble, kWatchQuadruple, kWatchOptions, kWatchButtonCount };

// When they and the mouse's pointer show: the mouse moved (or pressed) in the
// window in the last kStay, or something holds them (the pointer is on one,
// the options are open). Else they fade out, so the picture is the match alone.
class WatchBarFade {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr auto kStay = std::chrono::seconds(5);
    static constexpr auto kFadeIn = std::chrono::milliseconds(150);
    static constexpr auto kFadeOut = std::chrono::milliseconds(600);
    // The mouse moved once it is this far (in the window's coordinates) from
    // where it last woke them: a desk that shakes is no hand.
    static constexpr float kMoved = 3.0f;

    void Wake(Clock::time_point now) { until_ = now + kStay; }
    void Hide() { until_ = {}; }
    // Where the mouse is in the window, each frame (none: elsewhere). One that
    // rests where the window comes up under it did not move.
    void MouseAt(std::optional<std::array<float, 2>> at, bool pressed, Clock::time_point now)
    {
        if (!at) {
            anchor_.reset();
            return;
        }
        if (!std::exchange(seen_, true) && !pressed) {
            anchor_ = at;
            return;
        }
        const bool moved = !anchor_ || std::hypot((*at)[0] - (*anchor_)[0], (*at)[1] - (*anchor_)[1]) >= kMoved;
        if (!moved && !pressed) return;
        anchor_ = at;
        Wake(now);
    }
    void Update(Clock::time_point now, bool hold)
    {
        if (hold) Wake(now);
        const auto passed = last_ == Clock::time_point{} ? Clock::duration::zero() : now - last_;
        last_ = now;
        const auto step = [&](auto time) {
            return std::chrono::duration<float>(passed).count() / std::chrono::duration<float>(time).count();
        };
        if (now < until_) level_ = std::min(1.0f, level_ + step(kFadeIn));
        else level_ = std::max(0.0f, level_ - step(kFadeOut));
    }
    // How much they show, 0 to 1.
    float Level() const { return level_; }
    // The mouse's pointer goes when they are gone, and comes with them.
    bool Pointer(Clock::time_point now) const { return level_ > 0.0f || now < until_; }

private:
    Clock::time_point until_{}, last_{};
    std::optional<std::array<float, 2>> anchor_;
    float level_ = 0.0f;
    bool seen_ = false;
};

// A replay's pause button and its options page, which pauses it while it is
// open. Speeds as the module takes them: -1 paused, 0 normal, 1 twice, 2 four
// times as fast.
class WatchPlayback {
public:
    // Each frame: the speed the replay has (its keys change it too), whether
    // one plays, and whether the page is open. The speed to give it instead,
    // when it is to have another.
    std::optional<int> Update(int speed, bool replay, bool options)
    {
        if (!options) {
            // Closed: on from where it was, unless a button paused it.
            held_ = false;
            if (std::exchange(paused_, false) && speed < 0) return playing_;
            if (speed >= 0) playing_ = speed;
            return std::nullopt;
        }
        if (!replay) return std::nullopt;
        if (!std::exchange(held_, true)) paused_ = speed >= 0;
        if (speed >= 0) playing_ = speed;
        // (A set's next game begins at normal speed: it waits as well.)
        return paused_ && speed >= 0 ? std::optional(-1) : std::nullopt;
    }
    // A button was pressed at `speed`: the speed it asks for.
    int Press(WatchButton button, int speed)
    {
        paused_ = false;
        if (button == kWatchPause) return speed < 0 ? playing_ : -1;
        playing_ = button == kWatchDouble ? 1 : button == kWatchQuadruple ? 2 : 0;
        return playing_;
    }
    // The speed it plays at, or goes on with after a pause.
    int Playing() const { return playing_; }

private:
    int playing_ = 0;
    bool held_ = false;   // the page is open over it
    bool paused_ = false; // and paused it
};

// The buttons in the corner: `font_size` their words', `widths` those words'
// (0: not there). Above the performance numbers when they have the corner too,
// and above what else is at the bottom (`taken`: the players' bar) where they
// would touch it. In a window too narrow for one row the replay's are above
// OPTIONS. Each button's area, and the plates they are on.
struct WatchBarLayout {
    std::array<std::optional<OverlayArea>, kWatchButtonCount> buttons;
    std::optional<OverlayArea> playback; // the replay's buttons' plate
    OverlayArea options{};
};

inline WatchBarLayout LayoutWatchBar(std::uint32_t surface_width, std::uint32_t surface_height, float font_size,
    const std::array<float, kWatchButtonCount>& widths, const FpsOverlayLayout* bottom_right_performance,
    const OverlayArea* taken = nullptr)
{
    const float margin = std::max(8.0f, std::round(FpsOverlayShortSide(surface_width, surface_height) * 0.015f));
    const float height = std::round(font_size * 2.2f), padding = std::round(font_size * 0.8f);
    const float gap = std::round(font_size * 0.5f), clear = std::round(font_size * 0.5f);
    const auto width = [&](int button) {
        return widths[std::size_t(button)] <= 0.0f ? 0.0f
            : std::max(height, std::ceil(widths[std::size_t(button)]) + 2 * padding);
    };
    float playback = 0.0f;
    for (int button = kWatchPause; button < kWatchOptions; ++button) playback += width(button);
    const float options = width(kWatchOptions);
    const float right = float(surface_width) - margin;
    const bool one_row = playback + gap + options <= float(surface_width) - 2 * margin;
    const float rows = playback > 0.0f && !one_row ? 2 * height + gap : height;
    float bottom = bottom_right_performance ? bottom_right_performance->top - clear : float(surface_height) - margin;
    const float left = right - (playback > 0.0f && one_row ? playback + gap + options : std::max(playback, options));
    if (taken && left - clear < taken->right && right + clear > taken->left && bottom > taken->top - clear
        && bottom - rows < taken->bottom + clear)
        bottom = taken->top - clear;
    bottom = std::max(bottom, rows);

    WatchBarLayout layout;
    layout.options = {right - options, bottom - height, right, bottom};
    layout.buttons[kWatchOptions] = layout.options;
    if (playback > 0.0f) {
        const float end = one_row ? right - options - gap : right;
        const float foot = one_row ? bottom : bottom - height - gap;
        layout.playback = OverlayArea{end - playback, foot - height, end, foot};
        float x = end - playback;
        for (int button = kWatchPause; button < kWatchOptions; ++button) {
            if (width(button) <= 0.0f) continue;
            layout.buttons[std::size_t(button)] = OverlayArea{x, foot - height, x + width(button), foot};
            x += width(button);
        }
    }
    return layout;
}

} // namespace mscharged::runtime
