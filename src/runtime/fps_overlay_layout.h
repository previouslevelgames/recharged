#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace mscharged::runtime {

enum class OverlayCorner { TopLeft, TopRight, BottomLeft, BottomRight };

inline std::optional<OverlayCorner> ParseOverlayCorner(std::string_view text)
{
    if (text == "top-left") return OverlayCorner::TopLeft;
    if (text == "top-right") return OverlayCorner::TopRight;
    if (text == "bottom-left") return OverlayCorner::BottomLeft;
    if (text == "bottom-right") return OverlayCorner::BottomRight;
    return std::nullopt;
}

// FPS, GPU and CPU always; LAT in network sessions; DLY (input delay) and RB
// (rollback frames) in network matches with rollback.
inline constexpr std::array<const char*, 6> kPerformanceLabels = {"FPS", "GPU", "CPU", "LAT", "DLY", "RB"};
inline constexpr std::size_t kMaxPerformanceMetrics = kPerformanceLabels.size();

inline std::optional<int> OverlayNumber(std::optional<double> value, int maximum)
{
    if (!value || !std::isfinite(*value) || *value < 0) return std::nullopt;
    return static_cast<int>(std::lround(std::min(*value, double(maximum))));
}

inline float FpsOverlayShortSide(std::uint32_t width, std::uint32_t height)
{
    return static_cast<float>(std::min(width, height));
}

// Same size for labels and values; the values use a heavier font weight.
// Work in physical pixels so both normal and high-DPI windows stay sharp.
inline float FpsOverlayFontSize(std::uint32_t width, std::uint32_t height)
{
    return std::max(12.0f, std::round(FpsOverlayShortSide(width, height) * 0.014f));
}

struct FpsOverlayText {
    float label_width;
    float value_width;
    float value_slot; // Reserve the widest value, keeping the columns still.
};

struct FpsOverlayLayout {
    float left, top, right, bottom;
    float text_y;
    // The first `count` entries: the metrics shown (indices into
    // kPerformanceLabels), left to right, and the dividers between them.
    std::size_t count;
    std::array<std::size_t, kMaxPerformanceMetrics> metric;
    std::array<float, kMaxPerformanceMetrics> label_x, value_x;
    std::array<float, kMaxPerformanceMetrics - 1> separator_x;
};

// What else is on the screen: Recharged's HUD across the picture's top.
struct OverlayArea {
    float left, top, right, bottom;
};

// `text`: the first `count` metrics of kPerformanceLabels (1 to
// kMaxPerformanceMetrics). All of them when they fit the window; else GPU goes,
// then CPU (a network match's own numbers matter more there), then the last
// ones. Which ones fit depends on the labels and the value slots only, so the
// choice stays as the values change. In a top corner they make way for
// `taken`: right under it where they would touch it, else in their corner.
inline FpsOverlayLayout LayoutFpsOverlay(std::uint32_t surface_width, std::uint32_t surface_height,
    OverlayCorner corner, float font_size, const FpsOverlayText* text, std::size_t count,
    const OverlayArea* taken = nullptr)
{
    const float gap = std::round(font_size * 0.4f);
    const float separator_gap = std::round(font_size * 0.9f);
    const float height = std::round(font_size * 1.4f);
    const float margin = std::max(8.0f, std::round(FpsOverlayShortSide(surface_width, surface_height) * 0.015f));
    FpsOverlayLayout layout{};
    layout.count = std::clamp<std::size_t>(count, 1, kMaxPerformanceMetrics);
    for (std::size_t n = 0; n < layout.metric.size(); ++n) layout.metric[n] = n;
    const auto columnWidth = [&](std::size_t metric) {
        return std::ceil(text[metric].label_width) + gap + std::ceil(text[metric].value_slot);
    };
    const auto shownWidth = [&] {
        float width = 2 * float(layout.count - 1) * separator_gap;
        for (std::size_t n = 0; n < layout.count; ++n) width += columnWidth(layout.metric[n]);
        return width;
    };
    const auto fits = [&] { return shownWidth() <= float(surface_width) - 2 * margin; };
    const auto drop = [&](std::size_t metric) {
        const auto shown = layout.metric.begin() + layout.count;
        const auto kept = std::remove(layout.metric.begin(), shown, metric);
        if (kept != shown) {
            std::fill(kept, shown, metric);
            layout.count = std::size_t(kept - layout.metric.begin());
        }
    };
    if (!fits()) drop(1); // GPU
    if (!fits()) drop(2); // CPU
    while (!fits() && layout.count > 1) --layout.count;
    const float width = shownWidth();
    const bool right = corner == OverlayCorner::TopRight || corner == OverlayCorner::BottomRight;
    const bool bottom = corner == OverlayCorner::BottomLeft || corner == OverlayCorner::BottomRight;
    layout.left = right ? std::max(0.0f, surface_width - margin - width) : margin;
    layout.top = bottom ? std::max(0.0f, surface_height - margin - height) : margin;
    layout.right = layout.left + width;
    if (taken && !bottom) {
        const float clear = std::round(font_size * 0.5f);
        const bool beside = layout.right + clear <= taken->left || layout.left - clear >= taken->right;
        const bool above = layout.top + height + clear <= taken->top;
        if (!beside && !above) layout.top = std::max(layout.top, std::ceil(taken->bottom) + clear);
    }
    layout.bottom = layout.top + height;
    layout.text_y = std::round(layout.top + (height - font_size) * 0.5f);
    float x = layout.left;
    for (std::size_t n = 0; n < layout.count; ++n) {
        const std::size_t metric = layout.metric[n];
        layout.label_x[n] = x;
        x += columnWidth(metric);
        layout.value_x[n] = x - std::ceil(text[metric].value_width);
        if (n + 1 < layout.count) {
            layout.separator_x[n] = x + separator_gap;
            x += 2 * separator_gap;
        }
    }
    return layout;
}

// Messages read a little larger than the performance overlay's numbers.
inline float MessageFontSize(float overlay_font_size)
{
    return std::round(overlay_font_size * 1.25f);
}

// A short message (what a hotkey changed) on a dark panel in the top-left
// corner, below the performance overlay when that has the same corner.
struct OverlayMessageLayout {
    float left, top, right, bottom;
    float text_x, text_y;
};

inline OverlayMessageLayout LayoutOverlayMessage(std::uint32_t surface_width, std::uint32_t surface_height,
    float font_size, float text_width, const FpsOverlayLayout* top_left_performance)
{
    const float margin = std::max(8.0f, std::round(FpsOverlayShortSide(surface_width, surface_height) * 0.015f));
    const float padding = std::round(font_size * 0.7f);
    const float height = std::round(font_size * 1.8f);
    OverlayMessageLayout layout{};
    layout.left = margin;
    layout.top = top_left_performance ? top_left_performance->bottom + std::round(font_size * 0.5f) : margin;
    layout.right = layout.left + std::ceil(text_width) + 2 * padding;
    layout.bottom = layout.top + height;
    layout.text_x = layout.left + padding;
    layout.text_y = std::round(layout.top + (height - font_size) * 0.5f);
    return layout;
}

// The buttons at the left edge of the game's main menu, over its BACK: WATCH
// LIVE, REPLAYS and COMMUNITY, as the launcher's sidebar has its own. In
// pixels of a 720-row picture: the upper one 430 down, 52 high, 64 from one
// to the next, starting at the picture's left edge and leaning at their right
// end by 0.3 of their height. In a 4:3 picture, which has no room for their
// names beside the menu, they are their icons until lit. A lit one reaches
// out further (`reach`, 0 to 1). `text_width`: the longest name's (they are
// all as long), in pixels of the surface.
struct SideButtonLayout {
    float left, top, right, bottom; // `right`: at the top edge
    float lean;
    float icon_x, middle, text_x;
    float unit;      // a 720-row picture's pixel
    bool named;      // its name shows
};

inline SideButtonLayout LayoutSideButton(int index, float picture_x, float picture_y, float picture_width,
    float picture_height, float text_width, float reach)
{
    const float unit = picture_height / 720.0f;
    const bool narrow = picture_width < picture_height * 1.5f;
    SideButtonLayout layout{};
    layout.unit = unit;
    layout.left = std::round(picture_x);
    layout.top = std::round(picture_y + (430.0f + 64.0f * float(index)) * unit);
    layout.bottom = layout.top + std::round(52.0f * unit);
    layout.middle = (layout.top + layout.bottom) * 0.5f;
    layout.lean = (layout.bottom - layout.top) * 0.3f;
    layout.icon_x = layout.left + 38.0f * unit;
    layout.text_x = layout.left + 72.0f * unit;
    const float named = 72.0f * unit + text_width + 34.0f * unit, icon = 78.0f * unit;
    const float rest = narrow ? icon : named, lit = named + 24.0f * unit;
    layout.right = std::min(std::round(layout.left + rest + (lit - rest) * std::clamp(reach, 0.0f, 1.0f)),
                            picture_x + picture_width);
    layout.named = !narrow || layout.right >= layout.text_x + text_width + layout.lean;
    return layout;
}

// A status card in the bottom-right corner (a request that waits for its
// answer, the player's RANKED search, news) on a dark panel: a small title
// line above its text, and with `action_height` a row under them for its
// button (action_y its top). The cards stack up from the corner: `raise`
// lifts one above those under it (each one's OverlayStatusHeight and an
// OverlayStatusGap). The corner is above the performance overlay when that
// has it too.
struct OverlayStatusLayout {
    float left, top, right, bottom;
    float text_x, title_y, text_y, action_y;
};

inline float OverlayStatusHeight(float font_size, float title_size, float action_height = 0.0f)
{
    const float vertical = std::round(font_size * 0.55f);
    const float gap = std::round(font_size * 0.25f);
    const float row = action_height > 0.0f ? std::round(font_size * 0.45f) + std::round(action_height) : 0.0f;
    return 2 * vertical + std::round(title_size) + gap + std::round(font_size * 1.1f) + row;
}

inline float OverlayStatusGap(float font_size) { return std::round(font_size * 0.5f); }

inline OverlayStatusLayout LayoutOverlayStatus(std::uint32_t surface_width, std::uint32_t surface_height,
    float font_size, float title_size, float text_width, const FpsOverlayLayout* bottom_right_performance,
    float action_height = 0.0f, float raise = 0.0f)
{
    const float margin = std::max(8.0f, std::round(FpsOverlayShortSide(surface_width, surface_height) * 0.015f));
    const float padding = std::round(font_size * 0.7f);
    const float vertical = std::round(font_size * 0.55f);
    const float gap = std::round(font_size * 0.25f);
    const float height = OverlayStatusHeight(font_size, title_size, action_height);
    OverlayStatusLayout layout{};
    layout.right = float(surface_width) - margin;
    layout.left = std::max(0.0f, layout.right - std::ceil(text_width) - 2 * padding);
    layout.bottom = (bottom_right_performance ? bottom_right_performance->top - std::round(font_size * 0.5f)
                                              : float(surface_height) - margin)
                  - std::round(raise);
    layout.top = std::max(0.0f, layout.bottom - height);
    layout.bottom = layout.top + height;
    layout.text_x = layout.left + padding;
    layout.title_y = std::round(layout.top + vertical);
    layout.text_y = std::round(layout.title_y + std::round(title_size) + gap);
    layout.action_y = std::round(layout.text_y + std::round(font_size * 1.1f) + std::round(font_size * 0.45f));
    return layout;
}

// The corner's status cards read larger than the messages, and their buttons
// are tall: they are clicked with the game's large pointer. A card's words
// for the messages' size, and its button's height for the size of its label.
inline float StatusCardFontSize(float message_font_size) { return std::round(message_font_size * 1.35f); }
inline float StatusButtonHeight(float action_size) { return std::round(action_size * 2.1f); }

// A tip on the game's main menu: in the row of its BACK (whose middle is 411
// down in the front end's units, the picture 448 high), in the picture's
// middle, between BACK (up to 135 in) and as far in on the other side, and
// left of the corner's cards in that row (`cards_left`; none: the surface's
// width). Its words are `text_width` wide at `font_size`; where they don't
// fit they are smaller, not under `min_size`. `left` and `top` are where the
// words start, `size` and `width` what they are then.
struct OverlayTipLayout {
    float left, top, size, width;
};

inline OverlayTipLayout LayoutOverlayTip(float picture_x, float picture_y, float picture_width, float picture_height,
    float font_size, float text_width, float cards_left, float min_size)
{
    const float unit = picture_height / 448.0f;
    const float from = std::round(picture_x + 135.0f * unit);
    const float to = std::min(std::round(picture_x + picture_width - 135.0f * unit), std::round(cards_left - 12.0f * unit));
    OverlayTipLayout layout{};
    layout.size = font_size;
    layout.width = text_width;
    const float room = std::max(0.0f, to - from);
    if (text_width > room && text_width > 0.0f) {
        layout.size = std::max(min_size, std::floor(font_size * room / text_width));
        layout.width = text_width * layout.size / font_size;
    }
    const float middle = picture_x + picture_width * 0.5f;
    layout.left = std::round(std::clamp(middle - layout.width * 0.5f, from, std::max(from, to - layout.width)));
    layout.top = std::round(picture_y + 411.0f * unit - layout.size * 0.5f);
    return layout;
}

} // namespace mscharged::runtime
