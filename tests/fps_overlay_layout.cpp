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
                    // The community's badge on the main menu, for the picture
                    // filling the surface, pillarboxed (4:3 in a wider one)
                    // and letterboxed: in the top-right corner, where BACK is
                    // on the other side and at the bottom, round and whole,
                    // inside the surface, below the performance numbers it
                    // would meet, and clear of a status card in the corner.
                    const bool above = corner == OverlayCorner::TopRight;
                    const float wide = std::min(float(size[0]), size[1] * 4.0f / 3.0f);
                    const float tall = std::min(float(size[1]), size[0] * 9.0f / 16.0f);
                    const float pictures[][4] = {{0, 0, float(size[0]), float(size[1])},
                                                 {std::round((size[0] - wide) * 0.5f), 0, wide, float(size[1])},
                                                 {0, std::round((size[1] - tall) * 0.5f), float(size[0]), tall}};
                    for (const auto& picture : pictures) {
                        const auto badge = LayoutOverlayBadge(size[0], size[1], picture[0], picture[1], picture[2],
                                                              picture[3], above ? &layout : nullptr);
                        const float unit = picture[3] / 448.0f;
                        Check(badge.radius >= 16 && badge.radius == std::round(badge.radius)
                            && badge.right - badge.left == 2 * badge.radius
                            && badge.bottom - badge.top == 2 * badge.radius
                            && badge.centre_x == badge.left + badge.radius
                            && badge.centre_y == badge.top + badge.radius, "The badge is round and whole");
                        Check(badge.left >= 0 && badge.top >= margin && badge.right <= size[0] - margin
                            && badge.bottom <= size[1], "The badge stays inside the surface's margin");
                        if (picture[0] + picture[2] - 34 * unit <= size[0] - margin && picture[2] > 4 * badge.radius)
                            Check(std::abs(picture[0] + picture[2] - badge.right - 34 * unit) <= 1,
                                  "The badge is as far in from the picture's side as BACK");
                        if (!above && picture[1] + 37 * unit - badge.radius >= margin)
                            Check(std::abs(badge.centre_y - picture[1] - 37 * unit) <= 1,
                                  "The badge is as far down from the picture's top as BACK is up from its bottom");
                        if (above && badge.right > layout.left)
                            Check(badge.top > layout.bottom, "The badge stands below the performance numbers");
                        if (size[1] >= 540)
                            Check(badge.bottom < withButton.top || badge.left >= withButton.right
                                || badge.right <= withButton.left, "The badge and a status card never meet");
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
