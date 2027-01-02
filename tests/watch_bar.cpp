#include "runtime/watch_bar.h"

#include <iostream>
#include <stdexcept>

using namespace mscharged::runtime;
using namespace std::chrono_literals;
unsigned checks;
void Check(bool value, const char* message)
{
    ++checks;
    if (!value) throw std::runtime_error(message);
}

// The buttons and the mouse's pointer: a second at a time in frames of 10 ms.
void Fade()
{
    using Bar = WatchBarFade;
    Bar bar;
    auto now = Bar::Clock::time_point{} + 100s;
    std::optional<std::array<float, 2>> mouse;
    bool pressed = false, hold = false;
    const auto run = [&](std::chrono::milliseconds time) {
        for (const auto end = now + time; now < end;) {
            now += 10ms;
            bar.MouseAt(mouse, pressed, now);
            bar.Update(now, hold);
        }
    };
    run(1s);
    Check(bar.Level() == 0.0f && !bar.Pointer(now), "Nothing shows before the match or the mouse");
    bar.Wake(now);
    Check(bar.Pointer(now), "The pointer comes at once");
    run(200ms);
    Check(bar.Level() == 1.0f, "They fade in");
    run(4700ms);
    Check(bar.Level() == 1.0f && bar.Pointer(now), "They stay five seconds");
    run(400ms);
    Check(bar.Level() > 0.0f && bar.Level() < 1.0f && bar.Pointer(now), "Then they fade out, the pointer with them");
    run(500ms);
    Check(bar.Level() == 0.0f && !bar.Pointer(now), "And are gone");
    // The window comes up under the mouse; it moves, leaves, comes back,
    // rests, trembles, moves.
    mouse = {{420.0f, 300.0f}};
    run(200ms);
    Check(bar.Level() == 0.0f && !bar.Pointer(now), "A mouse the window came up under did not move");
    mouse = {{410.0f, 300.0f}};
    run(200ms);
    Check(bar.Level() == 1.0f, "The mouse moving shows them");
    mouse.reset();
    run(6s);
    Check(bar.Level() == 0.0f, "Gone with the mouse outside");
    mouse = {{400.0f, 300.0f}};
    run(200ms);
    Check(bar.Level() == 1.0f, "The mouse coming into the window shows them");
    run(6s);
    Check(bar.Level() == 0.0f, "A mouse that rests lets them go");
    for (int n = 0; n < 40; ++n) {
        mouse = {{400.0f + float(n % 2), 300.0f}};
        run(50ms);
    }
    Check(bar.Level() == 0.0f, "A trembling mouse is not a move");
    for (int n = 0; n < 5; ++n) {
        (*mouse)[0] += 1.0f;
        run(50ms);
    }
    Check(bar.Level() == 1.0f, "A slow move shows them");
    mouse.reset();
    run(6s);
    Check(bar.Level() == 0.0f, "The mouse outside the window lets them go");
    mouse = {{10.0f, 10.0f}};
    run(6s);
    Check(bar.Level() == 0.0f, "At rest again");
    pressed = true;
    run(200ms);
    pressed = false;
    Check(bar.Level() == 1.0f, "A click shows them");
    // The pointer on a button, or the options open.
    hold = true;
    run(20s);
    Check(bar.Level() == 1.0f && bar.Pointer(now), "Held, they stay");
    hold = false;
    run(4900ms);
    Check(bar.Level() == 1.0f, "And five seconds more");
    run(800ms);
    Check(bar.Level() == 0.0f, "Then they go");
}

// The replay's speed as the page opens and closes, and its buttons.
void Playback()
{
    WatchPlayback playback;
    int speed = 1;
    const auto frame = [&](bool replay, bool options) {
        if (const auto to = playback.Update(speed, replay, options)) speed = *to;
    };
    frame(true, false);
    Check(speed == 1 && playback.Playing() == 1, "It plays as it was");
    frame(true, true);
    Check(speed == -1 && playback.Playing() == 1, "The open page pauses it");
    frame(true, true);
    speed = 0; // a set's next game
    frame(true, true);
    Check(speed == -1 && playback.Playing() == 0, "Its next game waits too");
    frame(true, false);
    Check(speed == 0, "It goes on as the page closes");
    speed = 2;
    frame(true, false);
    frame(true, true);
    frame(true, false);
    Check(speed == 2, "At the speed it had");
    // A button while the page is open: heard as the levels change.
    frame(true, true);
    speed = playback.Press(kWatchPause, speed);
    Check(speed == 2, "Play goes on at that speed");
    frame(true, true);
    Check(speed == 2, "Under the page too");
    speed = playback.Press(kWatchPause, speed);
    frame(true, true);
    frame(true, false);
    Check(speed == -1, "Paused with the button it stays paused");
    frame(true, true);
    frame(true, false);
    Check(speed == -1, "And a page over it changes nothing");
    speed = playback.Press(kWatchNormal, speed);
    Check(speed == 0, "1x");
    speed = playback.Press(kWatchQuadruple, speed);
    Check(speed == 2, "4x");
    speed = playback.Press(kWatchPause, speed);
    speed = playback.Press(kWatchDouble, speed);
    Check(speed == 1 && playback.Playing() == 1, "2x out of a pause");
    // A live match, or none yet.
    speed = 0;
    frame(false, true);
    Check(speed == 0, "A live match goes on under the page");
    frame(true, true);
    Check(speed == -1, "A replay that begins under it waits");
    frame(false, false);
    Check(speed == 0, "And goes on");
}

void Layout()
{
    const std::uint32_t sizes[][2] = {{320, 240}, {640, 480}, {960, 540}, {1280, 720}, {1920, 1080}, {3840, 2160}, {600, 900}};
    for (const auto& size : sizes) {
        const float font = MessageFontSize(FpsOverlayFontSize(size[0], size[1])), scale = font / 19.0f;
        const float width = float(size[0]), height = float(size[1]);
        const std::array<float, kWatchButtonCount> all{14 * scale, 20 * scale, 20 * scale, 20 * scale, 110 * scale};
        const std::array<float, kWatchButtonCount> live{0, 0, 0, 0, 110 * scale};
        const auto inside = [&](const OverlayArea& area) {
            return area.left >= 0 && area.top >= 0 && area.right <= width && area.bottom <= height
                && area.right > area.left && area.bottom > area.top;
        };
        const auto apart = [](const OverlayArea& a, const OverlayArea& b) {
            return a.right <= b.left || b.right <= a.left || a.bottom <= b.top || b.bottom <= a.top;
        };
        const auto layout = LayoutWatchBar(size[0], size[1], font, all, nullptr);
        Check(layout.playback && inside(*layout.playback) && inside(layout.options), "All in the window");
        for (int a = 0; a < kWatchButtonCount; ++a) {
            Check(layout.buttons[std::size_t(a)] && inside(*layout.buttons[std::size_t(a)]), "Each button in the window");
            for (int b = 0; b < a; ++b)
                Check(apart(*layout.buttons[std::size_t(a)], *layout.buttons[std::size_t(b)]), "None over another");
        }
        if (size[0] >= 640) Check(layout.playback->bottom == layout.options.bottom, "One row");
        const auto alone = LayoutWatchBar(size[0], size[1], font, live, nullptr);
        Check(!alone.playback && !alone.buttons[kWatchPause] && !alone.buttons[kWatchQuadruple], "A live match has OPTIONS alone");
        Check(alone.options.right == layout.options.right && alone.options.bottom == layout.options.bottom,
              "OPTIONS in the same corner");
        // The performance numbers in the corner, and the players' bar.
        FpsOverlayLayout numbers{};
        numbers.left = width - 100, numbers.top = height - 40, numbers.right = width - 8, numbers.bottom = height - 8;
        const auto above = LayoutWatchBar(size[0], size[1], font, all, &numbers);
        Check(above.options.bottom < numbers.top && inside(*above.playback), "Above the performance numbers");
        const OverlayArea wide{0, height - 60, width, height - 10};
        const auto over = LayoutWatchBar(size[0], size[1], font, all, nullptr, &wide);
        Check(over.options.bottom < wide.top && over.playback->bottom < wide.top, "Above a bar it would touch");
        const OverlayArea narrow{0, height - 60, 10, height - 10};
        const auto beside = LayoutWatchBar(size[0], size[1], font, live, nullptr, &narrow);
        Check(beside.options.bottom == alone.options.bottom, "Beside one it does not");
    }
}

int main()
{
    try {
        Fade();
        Playback();
        Layout();
    } catch (const std::exception& error) {
        std::cerr << "FAILED: " << error.what() << "\n";
        return 1;
    }
    std::cout << checks << " watch bar checks passed\n";
}
