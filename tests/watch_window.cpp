// The second window a live match is watched in (platform/watch_window.h): this
// test starts itself as that window.
#include "platform/watch_window.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

using namespace mscharged::platform;

namespace
{
int failures = 0;
void Check(bool good, const char* what)
{
    if (good) return;
    std::fprintf(stderr, "FAILED: %s\n", what);
    ++failures;
}

// The opened window: notes what it was told in `file`; asks once to be started
// again when told to choose, ends when told to quit.
int Opened(const std::string& file)
{
    if (!OpenedAsWatchWindow()) return 9;
    StartWatchControls();
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < end)
    {
        const unsigned told = TakeWatchControls();
        if (told)
        {
            std::ofstream(file, std::ios::app) << WatchControlLines(told);
            if (told & kWatchControlQuit) return 3;
            if (told & kWatchControlChoose) return WatchOpenerRuns() ? kWatchAgainExit : 8;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return 7;
}

std::string Text(const std::filesystem::path& file)
{
    std::ifstream input(file);
    return {std::istreambuf_iterator<char>(input), {}};
}

template <class Condition> bool Wait(Condition condition)
{
    for (int n = 0; n < 2000; ++n)
    {
        if (condition()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}
} // namespace

int main(int argc, char** argv)
{
    if (argc == 3 && std::string(argv[1]) == "--opened") return Opened(argv[2]);

    for (unsigned bit = 1; bit <= kWatchControlQuit; bit <<= 1)
    {
        std::string line = WatchControlLines(bit);
        Check(!line.empty() && line.back() == '\n', "a control is a line");
        if (!line.empty()) line.pop_back();
        Check(ParseWatchControl(line) == bit, "a control reads back");
    }
    Check(ParseWatchControl("something") == 0 && WatchControlLines(0).empty(), "nothing else is one");

    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / "recharged watch window test";
    fs::remove_all(folder);
    fs::create_directories(folder);
    const fs::path told = folder / "told.txt", ticket = folder / "ticket.msc";
    std::ofstream(ticket) << "ticket";

    Check(!OpenedAsWatchWindow() && !WatchOpenerRuns(), "this one was not opened");
    WatchWindow window;
    std::string error;
    Check(!window.Open(folder / "missing program", {}, ticket, error) && !error.empty() && !window.Running(),
          "a missing program is told");
    Check(window.Open(ThisProgram(), {"--opened", told.string()}, ticket, error), "the window opens");
    Check(window.Running() && !window.Open(ThisProgram(), {}, {}, error), "one at a time");
    window.Send(kWatchControlLeft);
    Check(Wait([&] { return Text(told) == "left\n"; }), "it hears a control");
    // Its next game: started again, with the ticket still there.
    window.Send(kWatchControlChoose);
    Check(Wait([&] { return Text(told) == "left\nchoose\n"; }), "it hears choose");
    for (int n = 0; n < 100; ++n)
    {
        Check(!window.Ended(), "started again, it has not ended");
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    Check(window.Running() && fs::exists(ticket), "it runs again with its ticket");
    window.Send(kWatchControlHeld);
    Check(Wait([&] { return Text(told) == "left\nchoose\nheld\n"; }), "the new one hears too");
    window.Send(kWatchControlQuit);
    std::optional<int> code;
    Check(Wait([&] { return (code = window.Ended()).has_value(); }) && *code == 3, "its end and its code are told");
    Check(!window.Running() && !window.Ended() && !fs::exists(ticket), "once, and the ticket is gone");
    window.Send(kWatchControlLeft); // nobody there

    Check(window.Open(ThisProgram(), {"--opened", told.string()}, {}, error), "another one opens");
    window.Kill();
    Check(Wait([&] { return window.Ended().has_value(); }), "one ended by force");
    fs::remove_all(folder);
    if (!failures) std::puts("watch window: all checks passed");
    return failures ? 1 : 0;
}
