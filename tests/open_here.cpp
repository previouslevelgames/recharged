// A replay or watch ticket opened while Recharged runs (platform/open_here.h):
// it goes to the program that is open, the best taker of several, once; at
// once to a window of its own when none would take it.
#include "platform/open_here.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>

namespace fs = std::filesystem;
using mscharged::platform::HandOver;
using mscharged::platform::OpenHere;
using Clock = std::chrono::steady_clock;

namespace
{
unsigned checks = 0;
void Check(bool yes, const char* message)
{
    ++checks;
    if (!yes) throw std::runtime_error(message);
}
int Since(Clock::time_point start)
{
    return int(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count());
}
} // namespace

int main()
{
    const fs::path root = fs::temp_directory_path()
        / ("charged-open-here-" + std::to_string(Clock::now().time_since_epoch().count()));
    int result = 0;
    try
    {
        const fs::path data = root / "data";
        const fs::path file = root / fs::path(u8"Se\u00f1or \u30ea\u30d7\u30ec\u30a4 1.msc");
        fs::create_directories(data);
        std::ofstream(file) << "x";
        // Nobody is open: at once, and no trace of it.
        auto start = Clock::now();
        Check(!HandOver(data, file, 2000), "a file went to nobody");
        Check(Since(start) < 500, "it waited for nobody");
        // Open, but it takes none now (a game in a match).
        OpenHere watching(data, OpenHere::Order::Watching), launcher(data, OpenHere::Order::Launcher);
        launcher.Accept(true);
        launcher.Accept(false);
        start = Clock::now();
        Check(!HandOver(data, file, 2000), "a file went to a program that takes none");
        Check(Since(start) < 500, "it waited for a program that takes none");
        // One that takes it, with its path as it is.
        const auto run = [&](OpenHere* first, OpenHere* second, int milliseconds) {
            struct
            {
                std::optional<fs::path> first, second;
                int times = 0;
            } got;
            const auto began = Clock::now();
            while (Since(began) < milliseconds)
            {
                if (first)
                    if (auto path = first->Take()) got.first = path, ++got.times;
                if (second)
                    if (auto path = second->Take()) got.second = path, ++got.times;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            return got;
        };
        launcher.Accept(true);
        bool took = false;
        std::thread sender([&] { took = HandOver(data, file, 3000); });
        auto got = run(&launcher, nullptr, 1200);
        sender.join();
        Check(took && got.times == 1 && got.first == fs::absolute(file), "the open program did not get the file once");
        // Of two the window that shows a match.
        watching.Accept(true);
        std::thread again([&] { took = HandOver(data, file, 3000); });
        got = run(&launcher, &watching, 1200);
        again.join();
        Check(took && got.times == 1 && got.second == fs::absolute(file), "the watching window did not get the file");
        // One that says it would but doesn't look: given up, and not left for it.
        watching.Accept(false);
        start = Clock::now();
        Check(!HandOver(data, file, 400), "a file nobody took counts as taken");
        Check(Since(start) >= 350, "it did not wait");
        got = run(&launcher, nullptr, 700);
        Check(got.times == 0, "a file given up was still opened");
        // One left behind by a program that broke off long ago.
        const fs::path left = data / "open" / "next";
        std::ofstream(left) << "/tmp/old.msc";
        fs::last_write_time(left, fs::file_time_type::clock::now() - std::chrono::hours(2));
        got = run(&launcher, nullptr, 700);
        Check(got.times == 0 && !fs::exists(left), "a request from long ago was still opened");
        // Without waiting: no answer yet, then yes; withdrawn when nobody comes.
        mscharged::platform::Offer offer;
        Check(offer.Make(data, file) && !offer.Answer(5000), "an offer was answered before anyone looked");
        got = run(&launcher, nullptr, 700);
        Check(got.times == 1 && offer.Answer(5000) == true, "an offer that was taken does not say so");
        Check(offer.Make(data, file) && offer.Answer(0) == false, "an offer nobody took does not say so");
        launcher.Accept(false);
        Check(!offer.Make(data, file), "an offer was made to nobody");
        // A watch window's next match, for the program that opened it, once.
        using mscharged::platform::LeaveForOpener;
        using mscharged::platform::TakeFromWindow;
        Check(!TakeFromWindow(data), "a window's match came from nowhere");
        Check(LeaveForOpener(data, file) && TakeFromWindow(data) == fs::absolute(file) && !TakeFromWindow(data),
              "the window's next match did not reach its opener once");
        Check(LeaveForOpener(root / "other", file) && TakeFromWindow(root / "other"), "no folder for a window's match");
        std::cout << "Open here: " << checks << " checks passed\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << "Open here: " << error.what() << '\n';
        result = 1;
    }
    std::error_code ignored;
    fs::remove_all(root, ignored);
    return result;
}
