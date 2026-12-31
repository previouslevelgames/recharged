#include "runtime/fps_overlay_layout.h"

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace mscharged::runtime;
unsigned checks;
void Check(bool value, const char* message)
{
    ++checks;
    if (!value) throw std::runtime_error(message);
}

int main()
{
    try {
        Check(ParseOverlayCorner("top-left") == OverlayCorner::TopLeft, "top-left");
        Check(ParseOverlayCorner("top-right") == OverlayCorner::TopRight, "top-right");
        Check(ParseOverlayCorner("bottom-left") == OverlayCorner::BottomLeft, "bottom-left");
        Check(ParseOverlayCorner("bottom-right") == OverlayCorner::BottomRight, "bottom-right");
        Check(!ParseOverlayCorner("center") && !ParseOverlayCorner("Top-Right") && !ParseOverlayCorner(""),
              "Other corners rejected");
        Check(OverlayNumber(59.6, 999) == 60 && OverlayNumber(0, 100) == 0, "Measured values round; zero is valid");
        Check(OverlayNumber(123, 100) == 100 && OverlayNumber(1e100, 999) == 999, "Clamp before integer conversion");
        Check(!OverlayNumber(std::nullopt, 100) && !OverlayNumber(-1, 100)
            && !OverlayNumber(std::numeric_limits<double>::infinity(), 999)
            && !OverlayNumber(std::numeric_limits<double>::quiet_NaN(), 999), "Unknown/invalid measurements stay N/A");
        Check(FpsOverlayFontSize(1920, 1080) == 15 && FpsOverlayFontSize(3840, 2160) == 30,
              "Physical font size follows display resolution");
        Check(FpsOverlayFontSize(320, 200) == 12, "Small windows retain readable text");

        const std::uint32_t sizes[][2] = {
            {320, 200}, {960, 540}, {1280, 720}, {1920, 1080}, {3840, 2160}, {600, 900}, {1440, 1080}};
        const OverlayCorner corners[] = {OverlayCorner::TopLeft, OverlayCorner::TopRight,
                                         OverlayCorner::BottomLeft, OverlayCorner::BottomRight};
        for (const auto& size : sizes)
            for (const auto corner : corners) {
                const float font = FpsOverlayFontSize(size[0], size[1]), scale = font / 15.0f;
                // FPS, GPU, CPU; LAT in a network session; DLY and RB with rollback.
                for (const std::size_t count : {std::size_t{3}, std::size_t{4}, kMaxPerformanceMetrics}) {
                    std::array<FpsOverlayText, kMaxPerformanceMetrics> text = {{{25 * scale, 17 * scale, 26 * scale},
                        {28 * scale, 25 * scale, 36 * scale}, {28 * scale, 17 * scale, 36 * scale},
                        {25 * scale, 26 * scale, 26 * scale}, {27 * scale, 17 * scale, 26 * scale},
                        {20 * scale, 8 * scale, 26 * scale}}};
                    const auto layout = LayoutFpsOverlay(size[0], size[1], corner, font, text.data(), count);
                    Check(layout.count >= 1 && layout.count <= count, "The metrics that fit are laid out");
                    if (size[0] >= 960) Check(layout.count == count, "A wide window shows every metric");
                    // FPS stays first and LAT, DLY and RB outlast GPU and CPU.
                    Check(layout.metric[0] == 0, "FPS first");
                    for (std::size_t n = 0; n + 1 < layout.count; ++n)
                        Check(layout.metric[n] < layout.metric[n + 1], "The metrics keep their order");
                    if (count == kMaxPerformanceMetrics && size[0] == 320)
                        Check(layout.count == 4 && layout.metric[1] == 3 && layout.metric[2] == 4
                            && layout.metric[3] == 5, "A small window keeps FPS and the network's numbers");
                    const float margin = std::max(8.0f, std::round(std::min(size[0], size[1]) * 0.015f));
                    const bool right = corner == OverlayCorner::TopRight || corner == OverlayCorner::BottomRight;
                    const bool bottom = corner == OverlayCorner::BottomLeft || corner == OverlayCorner::BottomRight;
                    Check(right ? layout.right == size[0] - margin : layout.left == margin, "Horizontal corner margin");
                    Check(bottom ? layout.bottom == size[1] - margin : layout.top == margin, "Vertical corner margin");
                    Check(layout.left >= 0 && layout.top >= 0 && layout.right <= size[0] && layout.bottom <= size[1],
                          "All metrics stay in the window");
                    for (std::size_t n = 0; n < layout.count; ++n) {
                        const auto& metric = text[layout.metric[n]];
                        Check(layout.label_x[n] == std::round(layout.label_x[n])
                            && layout.value_x[n] == std::round(layout.value_x[n])
                            && layout.text_y == std::round(layout.text_y), "Whole pixel glyph positions");
                        Check(layout.value_x[n] >= layout.label_x[n] + metric.label_width, "Labels precede their values");
                        if (n + 1 < layout.count)
                            Check(layout.separator_x[n] > layout.value_x[n] + metric.value_width
                                && layout.separator_x[n] < layout.label_x[n + 1], "Dividers separate metric groups");
                    }
                    for (auto& metric : text) metric.value_width = metric.value_slot;
                    const auto widest = LayoutFpsOverlay(size[0], size[1], corner, font, text.data(), count);
                    Check(layout.count == widest.count && layout.metric == widest.metric
                        && layout.left == widest.left && layout.right == widest.right
                        && layout.label_x == widest.label_x && layout.separator_x == widest.separator_x,
                        "Changing digit counts or N/A never shifts columns");
                    // Recharged's HUD, a bar across the picture's top (a
                    // picture filling the window, and one letterboxed far
                    // down it), at every step of its way in from above: the
                    // numbers of a top corner stay clear of it, right under
                    // it where they would touch it, else in their corner. The
                    // bottom corners' never move, and nothing else changes.
                    for (const float picture_top : {0.0f, std::round(size[1] * 0.25f)}) {
                        float last = layout.top;
                        for (int step = 1; step <= 10; ++step) {
                            const float unit = std::min(size[1] / 1080.0f, size[0] / 1488.0f), middle = size[0] * 0.5f;
                            const OverlayArea bar{middle - 728 * unit, picture_top + 8 * unit, middle + 728 * unit,
                                                  picture_top + (73 - 72 * (1 - step / 10.0f)) * unit};
                            const auto moved = LayoutFpsOverlay(size[0], size[1], corner, font, text.data(), count, &bar);
                            const bool apart = moved.right <= bar.left || moved.left >= bar.right;
                            const bool touched = !(layout.right <= bar.left || layout.left >= bar.right)
                                && layout.top < bar.bottom && layout.bottom > bar.top;
                            Check(apart || moved.top >= bar.bottom || moved.bottom <= bar.top,
                                  "The numbers stay clear of the HUD");
                            Check(moved.top >= last && moved.top == std::round(moved.top)
                                && moved.top <= std::max(layout.top, bar.bottom + font), "The HUD pushes them down as it comes");
                            if (bottom || picture_top > 0) Check(moved.top == layout.top, "Away from the HUD they stay");
                            else if (touched) Check(moved.top > layout.top, "Under the HUD where they would touch it");
                            Check(moved.left == layout.left && moved.right == layout.right && moved.count == layout.count
                                && moved.bottom - moved.top == layout.bottom - layout.top
                                && moved.text_y - moved.top == layout.text_y - layout.top, "Only their height changes");
                            last = moved.top;
                        }
                    }
                    // A hotkey's message: top-left, below the performance overlay
                    // when that takes the same corner.
                    const bool shared = corner == OverlayCorner::TopLeft;
                    const float words = 180 * scale;
                    const auto message
                        = LayoutOverlayMessage(size[0], size[1], font, words, shared ? &layout : nullptr);
                    Check(message.left == margin && (shared ? message.top > layout.bottom : message.top == margin),
                          "Message corner");
                    Check(message.text_x > message.left && message.right >= message.text_x + words
                        && message.text_y > message.top && message.text_y + font < message.bottom
                        && message.text_y == std::round(message.text_y), "Message text inside its panel");
                    // A lasting status (a rematch's wait): bottom-right, above
                    // the performance overlay when that takes the same corner.
                    const bool below = corner == OverlayCorner::BottomRight;
                    const float title = std::round(font * 0.78f);
                    const auto status
                        = LayoutOverlayStatus(size[0], size[1], font, title, words, below ? &layout : nullptr);
                    Check(status.right == size[0] - margin
                        && (below ? status.bottom < layout.top : status.bottom == size[1] - margin),
                          "Status corner");
                    Check(status.left >= 0 && status.top >= 0 && status.text_x > status.left
                        && (status.left == 0 || status.right >= status.text_x + words)
                        && status.title_y > status.top && status.text_y >= status.title_y + title
                        && status.text_y + font < status.bottom && status.title_y == std::round(status.title_y)
                        && status.text_y == std::round(status.text_y), "Status title and text inside its panel");
                    // With a button row (CANCEL): the same corner, taller, the
                    // button under the text and inside the panel.
                    const float button = std::round(title * 1.9f);
                    const auto withButton = LayoutOverlayStatus(size[0], size[1], font, title, words,
                                                                below ? &layout : nullptr, button);
                    Check(withButton.right == status.right && withButton.bottom == status.bottom
                        && (withButton.top == 0 || withButton.top < status.top)
                        && withButton.action_y >= withButton.text_y + font
                        && (withButton.top == 0 || withButton.action_y + button < withButton.bottom)
                        && withButton.action_y == std::round(withButton.action_y), "Status button row inside its panel");
                    // Cards stacked on it: each one's raise lifts it over those
                    // under it, a gap between; the corner and the width stay.
                    const float gap = OverlayStatusGap(font);
                    Check(OverlayStatusHeight(font, title, button) == withButton.bottom - withButton.top
                        && OverlayStatusHeight(font, title) == status.bottom - status.top, "A card's height");
                    const auto second = LayoutOverlayStatus(size[0], size[1], font, title, words,
                                                            below ? &layout : nullptr, button,
                                                            OverlayStatusHeight(font, title, button) + gap);
                    Check(second.right == withButton.right && second.left == withButton.left
                        && (second.top == 0 || second.bottom == withButton.top - gap), "A card stacked on another");
                    // The main menu's buttons at its left edge, for the
                    // picture filling the surface, pillarboxed (4:3 in a
                    // wider one) and letterboxed: from the picture's edge,
                    // inside it, one under the other over the menu's BACK (at
                    // 411 of 448 rows); lit they reach further with their
                    // name, which a 4:3 picture shows only then.
                    const float wide = std::min(float(size[0]), size[1] * 4.0f / 3.0f);
                    const float tall = std::min(float(size[1]), size[0] * 9.0f / 16.0f);
                    const float pictures[][4] = {{0, 0, float(size[0]), float(size[1])},
                                                 {std::round((size[0] - wide) * 0.5f), 0, wide, float(size[1])},
                                                 {0, std::round((size[1] - tall) * 0.5f), float(size[0]), tall}};
                    for (const auto& picture : pictures) {
                        const float name = 130.0f * picture[3] / 720.0f;
                        const auto button = [&](int index, float reach) {
                            return LayoutSideButton(index, picture[0], picture[1], picture[2], picture[3], name,
                                                    reach);
                        };
                        const auto watch = button(0, 0), replays = button(1, 0), community = button(2, 0), lit = button(0, 1);
                        Check(watch.left == std::round(picture[0]) && community.left == watch.left,
                              "The buttons start at the picture's left edge");
                        Check(watch.right == replays.right && replays.right == community.right,
                              "The buttons are equally long");
                        Check(watch.bottom < replays.top && replays.bottom < community.top && community.bottom < picture[1] + picture[3] * 0.87f,
                              "One under the other, over BACK");
                        Check(lit.right >= watch.right && lit.right <= picture[0] + picture[2]
                            && lit.top == watch.top, "A lit button reaches further, inside the picture");
                        if (picture[2] < picture[3] * 1.5f) Check(!watch.named, "Only icons in a narrow picture");
                        else Check(watch.named && watch.right > watch.text_x + name, "The name fits its button");
                        if (picture[2] >= picture[3]) Check(lit.named, "A lit button shows its name");
                        const float unit = picture[3] / 448.0f;
                        // A tip on the main menu, short or long, with or
                        // without a card in its row: in BACK's row, between
                        // BACK and as far in on the other side and left of
                        // the card, in the picture's middle where it fits
                        // there, else smaller (not under the least size).
                        const float tipFont = std::round(font * 1.15f), least = 10.0f;
                        for (const float tipWords : {0.25f * picture[2], 0.9f * picture[2]})
                            for (const float cards : {float(size[0]), withButton.left}) {
                                const auto tip = LayoutOverlayTip(picture[0], picture[1], picture[2], picture[3],
                                                                  tipFont, tipWords, cards, least);
                                const float from = std::round(picture[0] + 135 * unit);
                                const float to = std::min(std::round(picture[0] + picture[2] - 135 * unit),
                                                          std::round(cards - 12 * unit));
                                const float middle = picture[0] + picture[2] * 0.5f;
                                Check(tip.size <= tipFont && tip.size >= least && tip.size == std::round(tip.size)
                                    && tip.left == std::round(tip.left) && tip.top == std::round(tip.top),
                                      "A tip's size and place are whole, not over its size nor under the least");
                                Check(std::abs(tip.top + tip.size * 0.5f - picture[1] - 411 * unit) <= 1,
                                      "A tip is in BACK's row");
                                if (tip.size > least)
                                    Check(tip.left >= from && tip.left + tip.width <= to + 1,
                                          "A tip is between BACK and the other side, left of a card in its row");
                                if (middle - tipWords * 0.5f >= from && middle + tipWords * 0.5f <= to)
                                    Check(tip.size == tipFont && std::abs(tip.left + tip.width * 0.5f - middle) <= 1,
                                          "A tip that fits is in the picture's middle at its size");
                            }
                    }
                }
            }
        // In a 1920 x 1080 window even the three numbers reach into the bar;
        // in an ultrawide one all six fit beside a 16:9 picture's.
        {
            const std::array<FpsOverlayText, kMaxPerformanceMetrics> text = {{{25, 17, 26}, {28, 25, 36}, {28, 17, 36},
                {25, 26, 26}, {27, 17, 26}, {20, 8, 26}}};
            const OverlayArea bar{232, 8, 1688, 73}, wide{552, 8, 2008, 73};
            for (const auto corner : {OverlayCorner::TopLeft, OverlayCorner::TopRight})
                for (const std::size_t count : {std::size_t{3}, kMaxPerformanceMetrics}) {
                    Check(LayoutFpsOverlay(1920, 1080, corner, 15, text.data(), count, &bar).top == 81, "Under the HUD");
                    Check(LayoutFpsOverlay(2560, 1080, corner, 15, text.data(), count, &wide).top == 16, "Beside the HUD");
                }
        }
        // The corner's cards read larger than the messages, their buttons tall.
        Check(StatusCardFontSize(15) == 20 && StatusCardFontSize(19) == 26 && StatusButtonHeight(16) == 34,
              "The cards' size and their buttons' height");
        std::cout << checks << " host overlay layout checks passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
